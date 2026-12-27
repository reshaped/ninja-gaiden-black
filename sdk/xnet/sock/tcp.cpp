// sent packets remain in send_packets until acknowledged. tcp_timer manages
// each connection's deadlines

#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <windef.h>
#include <winnt.h>
#include <winsockx.h>
#include <xboxkrnl.h>
#include "xnet/section.h"
#include "xnet/addr.h"
#include "xnet/base.h"
#include "xnet/sock/socket.h"
#include "xnet/stack.h"
#include "xnet/time.h"
#include "xnet/timer.h"
#include "xnet/wire.h"

// TCP_OPT_END and TCP_OPT_NOP occupy one byte. all other TCP options include
// their total size in the second byte
#define TCP_OPT_END 0
#define TCP_OPT_NOP 1
#define TCP_OPT_MSS 2
#define TCP_OPT_HEADER_SIZE 2 // an option's kind and size bytes
#define TCP_OPT_MSS_SIZE 4 // with the segment size, in network order

// force an immediate acknowledgement by raising ack_owed above the threshold of
// twice recv_mss
#define TCP_ACK_IMMEDIATE 0x20000

static inline DWORD tcp_recv_buffer_start(const XnTcpRecvBuffer *buffer)
{
    return buffer->seq_next - buffer->size;
}

static inline void tcp_congestion_window_grow(XnTcpSocket *tcp, UINT increase)
{
    tcp->congestion_window += increase;
    if (tcp->congestion_window > TCP_WINDOW_MAX) {
        tcp->congestion_window = TCP_WINDOW_MAX;
    }
}

BOOL XnStack::tcp_window_trim(XnTcpSocket *tcp, DWORD seq_start, DWORD seq_end,
                              DWORD *trimmed_start, DWORD *trimmed_end)
{
    DWORD window_end = tcp->seq_recv_next + tcp->recv_window;
    *trimmed_start =
        SEQ_LT(seq_start, tcp->seq_recv_next) ? tcp->seq_recv_next : seq_start;
    *trimmed_end = SEQ_GT(seq_end, window_end) ? window_end : seq_end;
    return SEQ_LT(*trimmed_start, *trimmed_end) ||
           (*trimmed_start == *trimmed_end && seq_start == seq_end);
}

#define TCP_MSS_MIN 88 // the least a peer's SYN may ask for

// read the maximum segment size from the SYN options. use TCP_MSS_DEFAULT when
// the option is absent or below TCP_MSS_MIN. malformed options return FALSE
BOOL tcp_options_parse(const BYTE *options, UINT size, DWORD *mss)
{
    const BYTE *option = options;
    UINT left = size;
    *mss = TCP_MSS_DEFAULT;
    while (left != 0) {
        BYTE kind = option[0];
        if (kind == TCP_OPT_END) {
            break;
        }
        if (kind == TCP_OPT_NOP) {
            option++;
            left--;
            continue;
        }
        if (left < TCP_OPT_HEADER_SIZE) {
            return FALSE;
        }
        BYTE option_size = option[1];
        if (option_size < TCP_OPT_HEADER_SIZE || option_size > left) {
            return FALSE;
        }
        switch (kind) {
        case TCP_OPT_MSS:
            if (option_size != TCP_OPT_MSS_SIZE) {
                return FALSE;
            }
            *mss = (option[2] << 8) | option[3];
            if (*mss < TCP_MSS_MIN) {
                *mss = TCP_MSS_DEFAULT;
            }
            break;
        }
        option += option_size;
        left -= option_size;
    }
    return TRUE;
}

void XnTcpSocket::pending_remove(XnTcpSocket *tcp)
{
    RemoveEntryList(&tcp->pending);
    tcp->listener = 0;
    InitializeListHead(&tcp->pending);
    pending_count--;
}

void XnTcpSocket::recv_insert_after(XnTcpRecvBuffer *buffer,
                                    XnTcpRecvBuffer *after)
{
    LIST_ENTRY *entry = &buffer->link;
    if (after == 0) {
        InsertHeadList(&received, entry);
    } else {
        LIST_ENTRY *after_entry = &after->link;
        entry->Flink = after_entry->Flink;
        entry->Blink = after_entry;
        after_entry->Flink->Blink = entry;
        after_entry->Flink = entry;
    }
}

DWORD XnStack::tcp_ack_seq(XnTcpSocket *tcp)
{
    DWORD window_end = tcp->send_window + tcp->window_update_ack;
    return tcp->state >= TCP_STATE_ESTABLISHED &&
                   SEQ_GT(tcp->seq_send_next, window_end)
               ? window_end
               : tcp->seq_send_next;
}

void XnStack::tcp_recv_advance(XnTcpSocket *tcp, UINT size)
{
    UINT free_size = tcp->recv_buffer_size - tcp->recv_size;
    UINT window = tcp->recv_window;
    tcp->seq_recv_next += size;
    if (free_size - window + size >= tcp->window_update_min) {
        tcp->recv_window = free_size;
    } else {
        tcp->recv_window = window - size;
    }
}

void XnStack::tcp_rtt_update(XnTcpSocket *tcp)
{
    LONG rtt = ticks - tcp->rtt_tick;
    tcp->rtt_tick = 0;
    if (tcp->srtt_x8 != 0) {
        LONG delta = rtt - (tcp->srtt_x8 >> 3);
        tcp->srtt_x8 += delta;
        if (tcp->srtt_x8 <= 0) {
            tcp->srtt_x8 = 1;
        }
        if (delta < 0) {
            delta = -delta;
        }
        delta -= tcp->rttvar_x4 >> 2;
        tcp->rttvar_x4 += delta;
        if (tcp->rttvar_x4 <= 0) {
            tcp->rttvar_x4 = 1;
        }
    } else if (rtt == 0) {
        // a srtt_x8 of 0 means that nothing is measured yet
        tcp->srtt_x8 = tcp->rttvar_x4 = 1;
    } else {
        tcp->srtt_x8 = rtt << 3;
        tcp->rttvar_x4 = rtt << 1;
    }
    tcp->rto = (tcp->srtt_x8 >> 3) + tcp->rttvar_x4;
    if (tcp->rto < params.tcp_min_rto_seconds * TICKS_PER_SECOND) {
        tcp->rto = params.tcp_min_rto_seconds * TICKS_PER_SECOND;
    }
}

DWORD XnStack::tcp_recv_insert_in_order(XnTcpSocket *tcp, DWORD seq,
                                        XnTcpRecvBuffer *buffer)
{
    XnTcpRecvBuffer *after = tcp->recv_prev(0);
    // @hack spelling: store the loop condition in more instead of testing it
    // directly in the while clause
    BOOL more;
    do {
        after = tcp->recv_prev(after);
        more = after != 0 && after->seq_next != seq;
    } while (more);
    XnTcpRecvBuffer *next = tcp->recv_next(after);
    if (SEQ_GT(buffer->seq_next, tcp_recv_buffer_start(next))) {
        UINT overlap = buffer->seq_next - tcp_recv_buffer_start(next);
        buffer->size -= overlap;
        buffer->seq_next -= overlap;
    }
    tcp->recv_insert_after(buffer, after);
    UINT size = buffer->size;
    UINT total = size;
    XnTcpRecvBuffer *last = buffer;
    while (next != 0 && last->seq_next == tcp_recv_buffer_start(next)) {
        total += next->size;
        last = next;
        next = tcp->recv_next(next);
    }
    if (total > size) {
        tcp->ack_owed += TCP_ACK_IMMEDIATE;
    }
    return total;
}

void XnStack::tcp_recv_insert_out_of_order(XnTcpSocket *tcp, DWORD seq,
                                           XnTcpRecvBuffer *buffer)
{
    XnTcpRecvBuffer *after = tcp->recv_prev(0);
    if (after != 0 && SEQ_LT(seq, after->seq_next)) {
        // @hack spelling: store the loop condition in more instead of testing
        // it directly in the while clause
        BOOL more;
        do {
            after = tcp->recv_prev(after);
            more = after != 0 && SEQ_LT(seq, after->seq_next);
        } while (more);
        XnTcpRecvBuffer *next = tcp->recv_next(after);
        if (SEQ_GT(buffer->seq_next, tcp_recv_buffer_start(next))) {
            UINT overlap = buffer->seq_next - tcp_recv_buffer_start(next);
            if (overlap >= buffer->size) {
                pool_free(buffer);
                return;
            }
            buffer->size -= overlap;
            buffer->seq_next -= overlap;
        }
        tcp->recv_insert_after(buffer, after);
    } else {
        InsertTailList(&tcp->received, &buffer->link);
    }
}

UINT XnStack::tcp_recv_direct(XnTcpSocket *tcp, BYTE flags, const BYTE *data,
                              UINT size)
{
    XnSocketRecvRequest *request = tcp->recv_request;
    UINT copied = __min(size, request->size);
    memcpy(request->buffer, data, copied);
    request->overlapped->Offset += copied;
    request->buffer += copied;
    request->size -= copied;
    if (request->size == 0 || (flags & (TCP_PSH | TCP_URG))) {
        sock_request_complete(tcp, request, 0);
    }
    tcp_recv_advance(tcp, copied);
    return copied;
}

void XnStack::tcp_pending_trim(XnTcpSocket *tcp, UINT max)
{
    while (tcp->pending_count > max) {
        XnTcpSocket *newest = tcp->pending_last();
        tcp->pending_remove(newest);
        sock_close(newest, TRUE);
    }
}

UINT XnStack::tcp_recv_copy(XnTcpSocket *tcp, XnSocketRecvRequest *request)
{
    UINT total = 0;
    BYTE flags = 0;
    do {
        XnTcpRecvBuffer *buffer = tcp->recv_next(0);
        UINT size = __min(buffer->size, request->size);
        memcpy(request->buffer, (BYTE *)buffer + buffer->data_offset, size);
        tcp->recv_size -= size;
        request->buffer += size;
        request->size -= size;
        flags |= buffer->tcp_flags;
        total += size;
        if (size == buffer->size) {
            RemoveEntryList(&buffer->link);
            pool_free(buffer);
        } else {
            buffer->data_offset += size;
            buffer->size -= size;
        }
    } while (request->size != 0 && tcp->recv_size != 0);
    if (flags & (TCP_PSH | TCP_URG)) {
        request->size = 0;
    }
    return total;
}

XnPacket *XnStack::tcp_packet_alloc(XnTcpSocket *tcp, XnIpAddr dst,
                                    WORD src_port, WORD dst_port, DWORD flags,
                                    UINT data_size, UINT header_space,
                                    XnPacketCompletionRoutine complete)
{
    if (dst.is_secure()) {
        flags |= (xnet_port_mode(src_port, dst_port) << PKTF_PORTS_SHIFT) |
                 PKTF_TYPE_ESP_TCP;
    } else {
        flags |= PKTF_TYPE_TCP;
        if (tcp != 0 && (tcp->flags & SOCKF_INSECURE)) {
            flags |= PKTF_INSECURE;
        }
    }
    XnPacket *packet =
        packet_alloc('mTEN', flags, data_size, 0, header_space, complete);
    if (packet != 0) {
        packet->set_ports(src_port, dst_port);
    }
    return packet;
}

void XnStack::tcp_seg_complete(XnPacket *packet)
{
    if (--((XnTcpSegment *)packet)->refs == 0) {
        packet_free(packet);
    }
}

void XnStack::tcp_seg_xmit(XnTcpSocket *tcp, XnTcpSegment *seg, BOOL rexmit)
{
    // the adapter retains a reference until its last send completes
    if (seg->refs <= 1) {
        tcp->ack_owed = 0;
        // a send encrypts a segment of the security in place, so it must be
        // decrypted to go again
        if (!rexmit || !seg->is_esp() || esp_unwrap_tcp(seg, tcp->dst)) {
            XnTcpHeaderTail *header = (XnTcpHeaderTail *)seg->tcp_header_tail();
            header->header_length = TCP_HEADER_LENGTH(seg->header_size);
            seg->set_ports(tcp->src_port, tcp->dst_port);
            header->seq = HTONL(seg->seq);
            header->ack = HTONL(tcp->seq_recv_next);
            header->flags = seg->tcp_flags;
            header->window = HTONS((WORD)tcp->recv_window);
            seg->refs++;
            ip_send(seg, tcp->dst, IPPROTO_TCP, &tcp->route);
        }
    }
    if (seg == tcp->seg_first()) {
        UINT least =
            ((tcp->flags & SOCKF_PERSIST) ? params.tcp_min_persist_seconds
                                          : params.tcp_min_rto_seconds) *
            TICKS_PER_SECOND;
        tcp->rexmit_tick = tcp->rto << seg->sends;
        if (tcp->rexmit_tick < least) {
            tcp->rexmit_tick = least;
        }
        if (tcp->rexmit_tick > params.tcp_max_rto_seconds * TICKS_PER_SECOND) {
            tcp->rexmit_tick = params.tcp_max_rto_seconds * TICKS_PER_SECOND;
        }
        tcp->rexmit_tick = timer_set_within(&tcp->timer, tcp->rexmit_tick);
    }
    seg->sends++;
}

void XnTcpSocket::pending_insert(XnTcpSocket *tcp)
{
    pending_count++;
    tcp->listener = this;
    InsertTailList(&pending, &tcp->pending);
    tcp->flags_change(~(SOCKF_INHERIT_MASK | SOCKF_BOUND),
                      (flags & SOCKF_INHERIT_MASK) | SOCKF_BOUND);
    tcp->src_port = src_port;
    tcp->send_timeout = send_timeout;
    tcp->recv_timeout = recv_timeout;
    tcp->send_buffer_size = send_buffer_size;
    tcp->recv_buffer_size = recv_buffer_size;
    tcp->linger = linger;
}

XnTcpSocket *XnTcpSocket::pending_first_ready()
{
    XnTcpSocket *tcp;
    for (tcp = pending_first(); tcp != 0; tcp = pending_next(tcp)) {
        if (tcp->flags & SOCKF_CONNECTED) {
            break;
        }
    }
    return tcp;
}

XnTcpSocket *XnStack::tcp_reset(XnTcpSocket *tcp, NTSTATUS status)
{
    if (tcp->listener != 0 || (tcp->flags & SOCKF_CLOSING)) {
        sock_close(tcp, TRUE);
        return 0;
    }
    RemoveEntryList(&tcp->link);
    InsertTailList(&sockets_reset, &tcp->link);
    if (status == XN_E_CONNRESET && tcp->state < TCP_STATE_ESTABLISHED) {
        status = XN_E_CONNREFUSED;
    }
    tcp->status = status;
    BOOL attempt_failed =
        tcp->state < TCP_STATE_ESTABLISHED &&
        !(tcp->flags & (SOCKF_NOMORE_SEND | SOCKF_NOMORE_RECV));
    tcp->flags_change(~0U, SOCKF_NOMORE_SEND | SOCKF_NOMORE_RECV);
    tcp->state = TCP_STATE_CLOSED;
    BYTE *byte = (BYTE *)&tcp->ack_owed;
    for (UINT size = sizeof(XnTcpSocket) - offsetof(XnTcpSocket, ack_owed);
         size > 0; size--) {
        *byte++ = 0;
    }
    timer_set(&tcp->timer, TIMER_INFINITE);
    tcp_init_state(tcp);
    tcp->flags_change(~(SOCKF_PERSIST | SOCKF_FAST_REXMIT), 0);
    tcp->dup_acks = 0;
    if (tcp->flags & SOCK_EVENT_ALL) {
        KeSetEvent(&tcp->event, EVENT_INCREMENT, FALSE);
    }
    sock_drain(tcp);
    if (attempt_failed) {
        tcp->flags_change(~0U, SOCKF_CONNECT_FAILED);
    }
    return tcp;
}

XnTcpSocket *XnStack::tcp_pending_new(XnTcpSocket *listener)
{
    if (listener->pending_count >= listener->pending_max) {
        return 0;
    }
    XnTcpSocket *tcp = (XnTcpSocket *)sock_alloc(TRUE, TRUE);
    if (tcp == 0) {
        return 0;
    }
    listener->pending_insert(tcp);
    if (listener->flags & SOCKF_INSECURE) {
        tcp->flags_change(~0U, SOCKF_INSECURE);
    }
    return tcp;
}

void XnStack::tcp_xmit_rst(XnTcpSocket *tcp, XnIpAddr dst, WORD src_port,
                           WORD dst_port, DWORD seq, DWORD ack, BYTE flags)
{
    XnPacket *packet = tcp_packet_alloc(tcp, dst, src_port, dst_port,
                                        PKTF_POOL_ALLOC, 0, 0, 0);
    if (packet != 0) {
        XnTcpHeaderTail *header = (XnTcpHeaderTail *)packet->tcp_header_tail();
        header->seq = HTONL(seq);
        header->ack = HTONL(ack);
        header->flags = flags | TCP_RST;
        header->header_length = TCP_HEADER_LENGTH(TCP_HEADER_SIZE);
        header->window = 0;
        ip_send(packet, dst, IPPROTO_TCP, 0);
    }
}

void XnStack::tcp_xmit_abort(XnTcpSocket *tcp)
{
    tcp_xmit_rst(tcp, tcp->dst, tcp->src_port, tcp->dst_port, tcp_ack_seq(tcp),
                 tcp->seq_recv_next, TCP_ACK);
}

void XnStack::tcp_xmit_ack(XnTcpSocket *tcp)
{
    XnPacket *packet = tcp_packet_alloc(
        tcp, tcp->dst, tcp->src_port, tcp->dst_port, PKTF_POOL_ALLOC, 0, 0, 0);
    if (packet != 0) {
        DWORD seq = tcp_ack_seq(tcp);
        tcp->ack_owed = 0;
        XnTcpHeaderTail *header = (XnTcpHeaderTail *)packet->tcp_header_tail();
        header->seq = HTONL(seq);
        header->ack = HTONL(tcp->seq_recv_next);
        header->flags = TCP_ACK;
        header->header_length = TCP_HEADER_LENGTH(TCP_HEADER_SIZE);
        header->window = HTONS((WORD)tcp->recv_window);
        ip_send(packet, tcp->dst, IPPROTO_TCP, &tcp->route);
    }
}

BOOL XnStack::tcp_persist_check(XnTcpSocket *tcp)
{
    XnTcpSegment *seg = tcp->seg_first();
    if (seg->data_size <= tcp->send_window) {
        tcp->flags_change(~SOCKF_PERSIST, 0);
        if (seg->sends != 0) {
            seg->sends = 0;
            tcp_seg_xmit(tcp, seg, TRUE);
        } else {
            tcp->rexmit_tick = 0;
        }
        return FALSE;
    }
    return TRUE;
}

void XnStack::tcp_fast_rexmit(XnTcpSocket *tcp)
{
    tcp->slow_start_threshold = (tcp->seq_send_next - tcp->seq_send_una) / 2;
    if (tcp->slow_start_threshold < 2 * tcp->send_mss) {
        tcp->slow_start_threshold = 2 * tcp->send_mss;
    }
    tcp->congestion_window = tcp->slow_start_threshold + 3 * tcp->send_mss;
    tcp->flags_change(~0U, SOCKF_FAST_REXMIT);
    tcp->dup_acks = 0;
    tcp_seg_xmit(tcp, tcp->seg_first(), TRUE);
}

void XnStack::tcp_recv_fin(XnTcpSocket *tcp, DWORD seq)
{
    if (seq != tcp->seq_recv_next) {
        return;
    }
    tcp->ack_owed += TCP_ACK_IMMEDIATE;
    tcp->seq_recv_next = seq + 1;
    if (tcp->flags & SOCK_EVENT_CLOSE) {
        KeSetEvent(&tcp->event, EVENT_INCREMENT, FALSE);
    }
    sock_request_complete(tcp, tcp->recv_request, 0);
    // @hack type: copy the state to a UINT before the switch. switch
    // (tcp->state) needs no local
    UINT state = tcp->state;
    switch (state) {
    case TCP_STATE_SYN_RECEIVED:
    case TCP_STATE_ESTABLISHED:
        if (tcp->flags & SOCK_EVENT_READ) {
            KeSetEvent(&tcp->event, EVENT_INCREMENT, FALSE);
        }
        tcp->state = TCP_STATE_CLOSE_WAIT;
        break;
    case TCP_STATE_FIN_WAIT_1:
        // @bug logic: RFC 793 keeps a simultaneous close in CLOSING until the
        // local FIN is acknowledged. tcp_recv_data has already moved
        // connections with an acknowledged FIN to FIN_WAIT_2, so the reversed
        // test here sends a simultaneous close to TIME_WAIT while the FIN is
        // outstanding
        if (IsListEmpty(&tcp->send_packets)) {
            tcp->state = TCP_STATE_CLOSING;
            break;
        }
        // fall through
    case TCP_STATE_FIN_WAIT_2:
        tcp->state = TCP_STATE_TIME_WAIT;
        // fall through
    case TCP_STATE_TIME_WAIT:
        DWORD close_at = ticks + params.tcp_msl_seconds * TICKS_PER_SECOND * 2;
        if (tcp->close_tick == 0 || close_at < tcp->close_tick) {
            tcp->close_tick = timer_set_within(&tcp->timer, close_at - ticks);
        }
        break;
    }
}

void XnStack::tcp_establish(XnTcpSocket *tcp, const XnTcpHeaderTail *tcp_header)
{
    XnTcpSegment *syn = tcp->seg_first();
    DWORD ack = NTOHL(tcp_header->ack);
    tcp->seq_send_una = ack;
    tcp->send_window = NTOHS(tcp_header->window);
    tcp->window_update_seq = NTOHL(tcp_header->seq);
    tcp->window_update_ack = ack;
    if (tcp->rtt_tick != 0) {
        tcp_rtt_update(tcp);
    }
    RemoveEntryList(&syn->link);
    sock_packet_release(syn);
    tcp->connect_tick = 0;
    tcp->rexmit_tick = 0;
    if (tcp->send_mss > tcp->recv_mss) {
        tcp->send_mss = tcp->recv_mss;
    }
    UINT mss = tcp->send_mss;
    tcp->congestion_window = 2 * mss;
    tcp->slow_start_threshold = __max(tcp->send_window, 2 * mss);
    // @bug logic: window_update_min is held to half the send buffer, where RFC
    // 1122 has half the receive buffer. with a send buffer of less than two
    // segments, the receive window opens by less than one
    if (tcp->send_buffer_size / 2 < mss) {
        mss = tcp->send_buffer_size / 2;
    }
    tcp->window_update_min = mss;
    if (tcp->window_update_min < 1) {
        tcp->window_update_min = 1;
    }
    tcp->state = TCP_STATE_ESTABLISHED;
    tcp->flags_change(~0U, SOCKF_CONNECTED);
    if (tcp->flags & SOCK_EVENT_CONNECT) {
        KeSetEvent(&tcp->event, EVENT_INCREMENT, FALSE);
    }
    XnTcpSocket *listener = tcp->listener;
    if (listener != 0 && (listener->flags & SOCK_EVENT_ACCEPT)) {
        KeSetEvent(&listener->event, EVENT_INCREMENT, FALSE);
    }
}

NTSTATUS XnStack::tcp_recv(XnTcpSocket *tcp, XnSocketRecvRequest *request)
{
    XnDpcScope dpc;
    NTSTATUS status;
    request->set_from(tcp->dst, tcp->dst_port);
    *request->received = 0;
    if (tcp->recv_size != 0) {
        *request->received += tcp_recv_copy(tcp, request);
        status = 0;
        UINT window = tcp->recv_window;
        tcp_recv_advance(tcp, 0);
        if (window < tcp->window_update_min &&
            tcp->recv_window >= tcp->window_update_min) {
            tcp_xmit_ack(tcp);
        }
    } else if (tcp->state >= TCP_STATE_CLOSING) {
        status = 0;
    } else {
        status = tcp->status;
        if (NT_SUCCESS(status)) {
            status = sock_queue_recv(tcp, request);
        }
    }
    return status;
}

BOOL XnStack::tcp_xmit_next(XnTcpSocket *tcp)
{
    XnTcpSegment *seg = tcp->seg_unsent;
    // @hack spelling: name the condition fits instead of testing it
    // directly in the if
    BOOL fits =
        seg->data_size == 0 || seg->data_size <= tcp->send_window_left();
    if (fits) {
        tcp->flags_change(~SOCKF_PERSIST, 0);
        if (tcp->rtt_tick == 0) {
            tcp->rtt_tick = ticks;
            tcp->rtt_seq = seg->seq;
        }
        seg->send_tick = ticks;
        tcp_seg_xmit(tcp, seg, seg->sends != 0);
        tcp->seq_send_next = seg->seq_next;
        tcp->seg_unsent = tcp->seg_next(seg);
        return TRUE;
    }
    // with no data in flight, no acknowledgement can reopen the window.
    // schedule a timer probe
    if (tcp->seq_send_next == tcp->seq_send_una) {
        tcp->flags_change(~0U, SOCKF_PERSIST);
        UINT delay =
            __max(tcp->rto, params.tcp_min_persist_seconds * TICKS_PER_SECOND);
        tcp->rexmit_tick = timer_set_within(&tcp->timer, delay);
    }
    return FALSE;
}

XnTcpSocket *XnStack::tcp_rexmit_timeout(XnTcpSocket *tcp)
{
    if (IsListEmpty(&tcp->send_packets)) {
        return tcp;
    }
    XnTcpSegment *seg =
        CONTAINING_RECORD(tcp->send_packets.Flink, XnTcpSegment, link);
    if (seg->sends >= params.tcp_max_rexmit) {
        return tcp_reset(tcp, XN_E_TIMEDOUT);
    }
    // Karn's algorithm excludes retransmitted packets from round-trip timing
    tcp->rtt_tick = 0;
    if (tcp->flags & SOCKF_PERSIST) {
        // the first probe is seg's first send, past the peer's window
        if (seg->sends == 0) {
            tcp_seg_xmit(tcp, seg, FALSE);
            tcp->seq_send_next = seg->seq_next;
            tcp->seg_unsent = tcp->seg_next(seg);
            return tcp;
        }
    } else {
        tcp->slow_start_threshold =
            (tcp->seq_send_next - tcp->seq_send_una) / 2;
        if (tcp->slow_start_threshold < 2 * tcp->send_mss) {
            tcp->slow_start_threshold = 2 * tcp->send_mss;
        }
        tcp->congestion_window = tcp->send_mss;
        tcp->flags_change(~SOCKF_FAST_REXMIT, 0);
        tcp->dup_acks = 0;
    }
    tcp_seg_xmit(tcp, seg, seg->sends != 0);
    return tcp;
}

void XnStack::tcp_seg_queue(XnTcpSocket *tcp, XnTcpSegment *seg, BYTE flags,
                            UINT data_size)
{
    // @hack spelling: a 0 stored ahead of the test, where the arm of a SYN or a
    // FIN would store it
    seg->data_size = 0;
    seg->sends = 0;
    seg->socket = tcp;
    seg->refs = 1;
    seg->tcp_flags = flags;
    seg->header_size = (flags & TCP_SYN) ? TCP_HEADER_SIZE + TCP_OPT_MSS_SIZE
                                         : TCP_HEADER_SIZE;
    seg->seq = tcp->seq_send_end;
    if (flags & (TCP_SYN | TCP_FIN)) {
        seg->seq_next = seg->seq + 1;
    } else {
        seg->data_size = data_size;
        seg->seq_next = seg->seq + data_size;
    }
    tcp->seq_send_end = seg->seq_next;
    tcp->send_size += seg->data_size;
    InsertTailList(&tcp->send_packets, &seg->link);
    if (tcp->seg_unsent == 0) {
        tcp->seg_unsent = seg;
        tcp_xmit_next(tcp);
    }
}

void XnStack::tcp_timer(XnTimer *timer)
{
    XnTcpSocket *tcp = CONTAINING_RECORD(timer, XnTcpSocket, timer);
    DWORD now = ticks;
    if (tcp->ack_owed != 0) {
        tcp_xmit_ack(tcp);
    }
    if (tcp->connect_tick != 0 && now >= tcp->connect_tick) {
        tcp->connect_tick = 0;
        if (tcp_reset(tcp, XN_E_TIMEDOUT) == 0) {
            return;
        }
    }
    if (tcp->rexmit_tick != 0 && now >= tcp->rexmit_tick) {
        tcp->rexmit_tick = 0;
        if (tcp_rexmit_timeout(tcp) == 0) {
            return;
        }
    }
    if (tcp->close_tick != 0 && now >= tcp->close_tick) {
        tcp->close_tick = 0;
        sock_close(tcp, TRUE);
        return;
    }
    // @bug logic: an acknowledgement still owed found no room in the pool. the
    // timer is set for the tick that is running, so timer_tick runs it again at
    // once, and loops while there is no room
    DWORD next = tcp->ack_owed ? now : TIMER_INFINITE;
    // @hack spelling: connect_tick, rexmit_tick and close_tick use > 0
    // rather than != 0
    if (tcp->connect_tick > 0 && tcp->connect_tick < next) {
        next = tcp->connect_tick;
    }
    if (tcp->rexmit_tick > 0 && tcp->rexmit_tick < next) {
        next = tcp->rexmit_tick;
    }
    if (tcp->close_tick > 0 && tcp->close_tick < next) {
        next = tcp->close_tick;
    }
    timer_set(&tcp->timer, next);
}

NTSTATUS XnStack::tcp_xmit_syn(XnTcpSocket *tcp, BOOL ack)
{
    // when both ends open at once, the SYN|ACK takes the place of the SYN
    if (!IsListEmpty(&tcp->send_packets)) {
        LIST_ENTRY *entry = tcp->send_packets.Flink;
        RemoveEntryList(entry);
        sock_packet_release(CONTAINING_RECORD(entry, XnTcpSegment, link));
    }
    tcp->seq_send_una = tcp->seq_send_next = tcp->seq_send_end = tcp->seq_iss;
    XnTcpSegment *seg = (XnTcpSegment *)tcp_packet_alloc(
        tcp, tcp->dst, tcp->src_port, tcp->dst_port, ack ? PKTF_POOL_ALLOC : 0,
        TCP_OPT_MSS_SIZE, sizeof(XnTcpSegment), &XnStack::tcp_seg_complete);
    if (seg == 0) {
        tcp_reset(tcp, XN_E_NOBUFS);
        return XN_E_NOBUFS;
    }
    BYTE *option = seg->transport_body();
    *option++ = TCP_OPT_MSS;
    *option++ = TCP_OPT_MSS_SIZE;
    *option++ = (BYTE)(tcp->recv_mss >> 8);
    *option++ = (BYTE)tcp->recv_mss;
    tcp->connect_tick = timer_set_within(
        &tcp->timer, params.tcp_connect_seconds * TICKS_PER_SECOND);
    tcp_seg_queue(tcp, seg, ack ? TCP_SYN | TCP_ACK : TCP_SYN, 0);
    return 0;
}

NTSTATUS XnStack::tcp_xmit_fin(XnTcpSocket *tcp)
{
    XnTcpSegment *seg = (XnTcpSegment *)tcp_packet_alloc(
        tcp, tcp->dst, tcp->src_port, tcp->dst_port, 0, 0, sizeof(XnTcpSegment),
        &XnStack::tcp_seg_complete);
    if (seg == 0) {
        return XN_E_NOBUFS;
    }
    tcp_seg_queue(tcp, seg, TCP_FIN | TCP_ACK, 0);
    return 0;
}

BOOL XnStack::tcp_recv_syn_ack(XnTcpSocket *tcp,
                               const XnTcpHeaderTail *tcp_header,
                               const BYTE *options, UINT options_size)
{
    DWORD mss;
    if (!tcp_options_parse(options, options_size, &mss)) {
        return FALSE;
    }
    tcp->seq_irs = NTOHL(tcp_header->seq);
    tcp->seq_recv_next = tcp->seq_irs + 1;
    tcp->send_mss = mss;
    NTSTATUS status;
    if (tcp_header->flags & TCP_ACK) {
        tcp_establish(tcp, tcp_header);
        tcp->ack_owed += TCP_ACK_IMMEDIATE;
        status = 0;
    } else {
        tcp->state = TCP_STATE_SYN_RECEIVED;
        status = tcp_xmit_syn(tcp, TRUE);
    }
    return NT_SUCCESS(status);
}

NTSTATUS XnStack::tcp_shutdown(XnTcpSocket *tcp, DWORD flags, BOOL reset_ok)
{
    NTSTATUS status = 0;
    XnDpcScope dpc;
    if ((flags & SOCKF_NOMORE_RECV) && !(tcp->flags & SOCKF_NOMORE_RECV)) {
        tcp->flags_change(~0U, SOCKF_NOMORE_RECV);
        if (tcp->recv_size != 0) {
            tcp_xmit_abort(tcp);
            status = reset_ok ? 0 : XN_E_CONNRESET;
            tcp = tcp_reset(tcp, XN_E_CONNRESET);
        } else if (tcp->recv_request != 0) {
            sock_request_complete(tcp, tcp->recv_request, XN_E_SHUTDOWN);
        }
    }
    if ((flags & SOCKF_NOMORE_SEND) && !(tcp->flags & SOCKF_NOMORE_SEND)) {
        if (tcp->send_request != 0) {
            sock_request_complete(tcp, tcp->send_request, XN_E_SHUTDOWN);
        }
        // @hack type: UINT state holds tcp->state here. switch (tcp->state)
        // reads the member directly
        UINT state = tcp->state;
        switch (state) {
        case TCP_STATE_SYN_RECEIVED:
        case TCP_STATE_ESTABLISHED:
            status = tcp_xmit_fin(tcp);
            if (!NT_SUCCESS(status)) {
                break;
            }
            tcp->state = TCP_STATE_FIN_WAIT_1;
            tcp->flags_change(~0U, SOCKF_NOMORE_SEND);
            break;
        case TCP_STATE_CLOSE_WAIT:
            status = tcp_xmit_fin(tcp);
            if (!NT_SUCCESS(status)) {
                break;
            }
            tcp->state = TCP_STATE_LAST_ACK;
            tcp->flags_change(~0U, SOCKF_NOMORE_SEND);
            break;
        default:
            status = XN_E_NOTCONN;
            break;
        }
    }
    tcp->flags_change(~SOCKF_CONNECT_FAILED, 0);
    return status;
}

NTSTATUS XnStack::tcp_send(XnTcpSocket *tcp, XnSocketSendRequest *request,
                           DWORD flags)
{
    NTSTATUS status = 0;
    WSABUF *buffer = request->buffers;
    UINT left = request->size;
    UINT mss = tcp->send_mss;
    UINT limit = tcp->send_buffer_size - tcp->send_size;
    if (limit <= mss) {
        limit = mss;
    }
    // @bug logic: a write larger than the available space sends only one
    // segment, even when several would fit
    if (left > limit) {
        left = mss;
        request->size = left;
    }
    BYTE *source = (BYTE *)buffer->buf;
    UINT source_size = buffer->len;
    while (left > 0) {
        UINT seg_size = __min(mss, left);
        XnTcpSegment *seg = (XnTcpSegment *)tcp_packet_alloc(
            tcp, tcp->dst, tcp->src_port, tcp->dst_port, flags, seg_size,
            sizeof(XnTcpSegment), &XnStack::tcp_seg_complete);
        if (seg == 0) {
            request->size -= left;
            if (request->size == 0) {
                status = XN_E_NOBUFS;
            }
            break;
        }
        left -= seg_size;
        BYTE *target = seg->transport_body();
        if (seg_size <= source_size) {
            memcpy(target, source, seg_size);
            source += seg_size;
            source_size -= seg_size;
        } else {
            UINT seg_left = seg_size;
            while (seg_left != 0) {
                while (source_size == 0) {
                    buffer++;
                    source = (BYTE *)buffer->buf;
                    source_size = buffer->len;
                }
                UINT copied = __min(seg_left, source_size);
                memcpy(target, source, copied);
                target += copied;
                source += copied;
                source_size -= copied;
                seg_left -= copied;
            }
        }
        XnDpcScope dpc;
        status = tcp->status;
        if (!NT_SUCCESS(status)) {
            packet_free(seg);
            break;
        }
        tcp_seg_queue(tcp, seg, left == 0 ? TCP_ACK | TCP_PSH : TCP_ACK,
                      seg_size);
    }
    tcp->flags_change(~0U, SOCKF_CONNECT_SEEN);
    return status;
}

// duplicate acknowledgement threshold for immediate retransmission of the first
// outstanding segment
#define TCP_FAST_REXMIT_DUP_ACKS 4

void XnStack::tcp_recv_ack(XnTcpSocket *tcp, DWORD ack)
{
    UINT acked = 0;
    if (SEQ_GT(ack, tcp->seq_send_una)) {
        tcp->seq_send_una = ack;
        if (tcp->rtt_tick != 0 && SEQ_GT(ack, tcp->rtt_seq)) {
            tcp_rtt_update(tcp);
        }
        XnTcpSegment *seg = tcp->seg_first();
        while (seg != 0 && seg->sends != 0 && SEQ_GE(ack, seg->seq_next)) {
            XnTcpSegment *next = tcp->seg_next(seg);
            RemoveEntryList(tcp->send_packets.Flink);
            tcp->send_size -= seg->data_size;
            sock_packet_release(seg);
            acked++;
            seg = next;
        }
    }
    BOOL fast_rexmit = (tcp->flags & SOCKF_FAST_REXMIT) != 0;
    // during fast recovery each duplicate acknowledgement permits another
    // segment. recovery ends when an acknowledgement frees a segment. below
    // slow_start_threshold the window grows by one segment per acknowledgement
    // and above it by about one segment per round trip
    // @bug logic: outside fast recovery, duplicate acknowledgements also grow
    // the window. RFC 2581 requires an acknowledgement of new data
    if (fast_rexmit) {
        if (acked != 0) {
            tcp->congestion_window = tcp->slow_start_threshold;
        } else {
            tcp_congestion_window_grow(tcp, tcp->send_mss);
        }
    } else if (tcp->congestion_window < tcp->slow_start_threshold) {
        tcp_congestion_window_grow(tcp, tcp->send_mss);
    } else {
        UINT increase =
            __max(1U, tcp->send_mss * tcp->send_mss / tcp->congestion_window);
        tcp_congestion_window_grow(tcp, increase);
    }
    if (acked != 0) {
        tcp->flags_change(~SOCKF_PERSIST, 0);
        tcp->flags_change(~SOCKF_FAST_REXMIT, 0);
        tcp->rexmit_tick = 0;
        tcp->dup_acks = 0;
        if (tcp->seq_send_una != tcp->seq_send_next) {
            XnTcpSegment *seg = tcp->seg_first();
            DWORD deadline = seg->send_tick + tcp->rto;
            DWORD now = ticks;
            if (seg->send_tick + tcp->rto <= now) {
                tcp_rexmit_timeout(tcp);
            } else {
                tcp->rexmit_tick =
                    timer_set_within(&tcp->timer, deadline - now);
            }
        }
        if (tcp->send_size < tcp->send_buffer_size) {
            XnSocketSendRequest *request = tcp->send_request;
            if (request != 0) {
                NTSTATUS status = tcp_send(tcp, request, PKTF_POOL_ALLOC);
                request->overlapped->Offset = request->size;
                sock_request_complete(tcp, request, status);
            } else if (tcp->flags & SOCK_EVENT_WRITE) {
                KeSetEvent(&tcp->event, EVENT_INCREMENT, FALSE);
            }
        }
    } else if (tcp->flags & SOCKF_PERSIST) {
        // the peer has answered the probe. sends is held below tcp_max_rexmit,
        // so that a window kept shut never resets the connection
        XnTcpSegment *seg = tcp->seg_first();
        if (SEQ_GE(ack, seg->seq) && seg->sends >= params.tcp_max_rexmit - 1) {
            seg->sends--;
        }
    } else if (tcp->seq_send_una != tcp->seq_send_next && !fast_rexmit) {
        // @bug logic: an acknowledgement that frees no segment counts as a
        // duplicate, even if it acknowledges part of the first segment or
        // carries data. four duplicates trigger fast recovery
        if (++tcp->dup_acks >= TCP_FAST_REXMIT_DUP_ACKS) {
            tcp_fast_rexmit(tcp);
        }
    }
    if (!(tcp->flags & SOCKF_PERSIST) || !tcp_persist_check(tcp)) {
        while (tcp->seg_unsent != 0 && tcp_xmit_next(tcp))
            ;
    }
}

XnTcpSocket *XnStack::tcp_recv_data(XnTcpSocket *tcp,
                                    const XnTcpHeaderTail *tcp_header,
                                    BYTE *data, UINT size)
{
    DWORD seq = NTOHL(tcp_header->seq);
    if (tcp_header->flags & TCP_ACK) {
        DWORD ack = NTOHL(tcp_header->ack);
        if (SEQ_GE(ack, tcp->seq_send_una)) {
            // by RFC 793, an acknowledgement of what was never sent is
            // answered, and the segment dropped
            if (SEQ_GT(ack, tcp->seq_send_next)) {
                tcp->ack_owed += TCP_ACK_IMMEDIATE;
                return tcp;
            }
            // a segment older than the last to set the window can't set it
            if (SEQ_LT(tcp->window_update_seq, seq) ||
                (tcp->window_update_seq == seq &&
                 SEQ_LE(tcp->window_update_ack, ack))) {
                tcp->send_window = NTOHS(tcp_header->window);
                tcp->window_update_seq = seq;
                tcp->window_update_ack = ack;
            }
            tcp_recv_ack(tcp, ack);
            // an empty send_packets means that a sent FIN is acknowledged
            // @hack redundant: the states tested ahead of the switch, which
            // passes over the others anyway
            if (tcp->state >= TCP_STATE_FIN_WAIT_1 &&
                tcp->state != TCP_STATE_CLOSE_WAIT &&
                IsListEmpty(&tcp->send_packets)) {
                switch (tcp->state) {
                case TCP_STATE_FIN_WAIT_1:
                    tcp->state = TCP_STATE_FIN_WAIT_2;
                    break;
                case TCP_STATE_CLOSING: {
                    tcp->state = TCP_STATE_TIME_WAIT;
                    DWORD close_at =
                        ticks + params.tcp_msl_seconds * TICKS_PER_SECOND * 2;
                    if (tcp->close_tick == 0 || close_at < tcp->close_tick) {
                        tcp->close_tick =
                            timer_set_within(&tcp->timer, close_at - ticks);
                    }
                    return 0;
                }
                case TCP_STATE_LAST_ACK:
                    sock_close(tcp, TRUE);
                    return 0;
                }
            }
        }
    }
    if (tcp->state >= TCP_STATE_CLOSING || size == 0) {
        return tcp;
    }
    tcp->ack_owed += size;
    if (seq != tcp->seq_recv_next || size > tcp->recv_window) {
        DWORD seq_end;
        DWORD seq_start;
        if (!tcp_window_trim(tcp, seq, seq + size, &seq_start, &seq_end)) {
            tcp->ack_owed += TCP_ACK_IMMEDIATE;
            return tcp;
        }
        data += seq_start - seq;
        size = seq_end - seq_start;
        seq = seq_start;
    }
    // data that comes once receiving is stopped resets the connection, as RFC
    // 1122 asks after a close
    if (tcp->flags & SOCKF_NOMORE_RECV) {
        tcp_xmit_abort(tcp);
        tcp_reset(tcp, XN_E_CONNRESET);
        return 0;
    }
    if (tcp->recv_request != 0 && seq == tcp->seq_recv_next &&
        IsListEmpty(&tcp->received)) {
        UINT copied = tcp_recv_direct(tcp, tcp_header->flags, data, size);
        if (copied == size) {
            return tcp;
        }
        data += copied;
        size -= copied;
        seq += copied;
    }
    XnTcpRecvBuffer *buffer =
        (XnTcpRecvBuffer *)pool_alloc(sizeof(XnTcpRecvBuffer) + size, 'bTEN');
    if (buffer == 0) {
        return tcp;
    }
    buffer->seq_next = seq + size;
    buffer->data_offset = sizeof(XnTcpRecvBuffer);
    buffer->tcp_flags = tcp_header->flags;
    buffer->size = size;
    memcpy(buffer + 1, data, size);
    if (seq == tcp->seq_recv_next) {
        UINT queued;
        XnTcpRecvBuffer *last = tcp->recv_prev(0);
        if (last != 0 && last->seq_next != seq) {
            queued = tcp_recv_insert_in_order(tcp, seq, buffer);
        } else {
            queued = size;
            InsertTailList(&tcp->received, &buffer->link);
        }
        tcp->recv_size += queued;
        tcp_recv_advance(tcp, queued);
        XnSocketRecvRequest *request = tcp->recv_request;
        if (request != 0) {
            request->overlapped->Offset += tcp_recv_copy(tcp, request);
            if (request->size == 0) {
                sock_request_complete(tcp, request, 0);
            }
            tcp_recv_advance(tcp, 0);
        } else if (tcp->flags & SOCK_EVENT_READ) {
            KeSetEvent(&tcp->event, EVENT_INCREMENT, FALSE);
        }
    } else {
        // RFC 2581 has a segment out of order acknowledged at once
        tcp->ack_owed += TCP_ACK_IMMEDIATE;
        tcp_recv_insert_out_of_order(tcp, seq, buffer);
    }
    return tcp;
}

BOOL XnStack::tcp_close(XnTcpSocket *tcp, BOOL abort)
{
    if (!abort && tcp->state >= TCP_STATE_SYN_RECEIVED &&
        (tcp->linger.l_onoff == 0 || tcp->linger.l_linger > 0) &&
        NT_SUCCESS(
            tcp_shutdown(tcp, SOCKF_NOMORE_SEND | SOCKF_NOMORE_RECV, FALSE))) {
        tcp->close_tick = timer_set_within(
            &tcp->timer, (tcp->linger.l_onoff ? tcp->linger.l_linger
                                              : params.tcp_linger_seconds) *
                             TICKS_PER_SECOND);
        return FALSE;
    }
    if (tcp->listener != 0) {
        tcp->listener->pending_remove(tcp);
    } else {
        tcp_pending_trim(tcp, 0);
    }
    timer_set(&tcp->timer, TIMER_INFINITE);
    return TRUE;
}

#define TCP_RECV_MSS 1304 // the recv_mss that a connection's SYN offers

NTSTATUS XnStack::tcp_connect(XnTcpSocket *tcp, XnIpAddr dst, XnIpPort dst_port,
                              BOOL syn_received)
{
    if (dst_port == 0 || dst == 0 || dst == IPADDR_BROADCAST ||
        dst.is_multicast() || (dst.is_loopback() && dst != IPADDR_LOOPBACK)) {
        return XN_E_ADDRNOTAVAIL;
    }
    if (tcp->state == TCP_STATE_LISTEN) {
        return XN_E_INVAL;
    }
    if (!(tcp->flags & SOCKF_BOUND)) {
        NTSTATUS status = sock_bind(tcp, 0);
        if (!NT_SUCCESS(status)) {
            return status;
        }
    }
    XnDpcScope dpc;
    if (tcp->flags & SOCKF_CONNECT_FAILED) {
        RemoveEntryList(&tcp->link);
        tcp_init_state(tcp);
        tcp->flags_change(~(SOCK_EVENT_ALL | SOCKF_CONNECT_SEEN |
                            SOCKF_CONNECT_FAILED | SOCKF_NOMORE_RECV |
                            SOCKF_NOMORE_SEND),
                          0);
        tcp->event.Header.SignalState = 0;
        tcp->status = 0;
        InsertTailList(&sockets, &tcp->link);
    } else if (!NT_SUCCESS(tcp->status)) {
        return tcp->status;
    }
    if (tcp->state > TCP_STATE_LISTEN && !syn_received) {
        return XN_E_ALREADY;
    }
    XnSocket *sock = sock_first();
    while (sock != 0) {
        // read first, since sock_close takes sock off the list
        XnSocket *next = sock_next(sock);
        // @bug logic: the walk meets tcp itself, whose dst and dst_port a reset
        // leaves as they were. a second try at the same peer fails with
        // XN_E_ADDRINUSE
        if (sock->is_tcp() && sock->src_port == tcp->src_port &&
            sock->dst == dst && sock->dst_port == dst_port) {
            if (!(sock->flags & SOCKF_CLOSING)) {
                return XN_E_ADDRINUSE;
            }
            sock_close(sock, TRUE);
        }
        sock = next;
    }
    if (!syn_received) {
        tcp->state = TCP_STATE_SYN_SENT;
    }
    tcp->recv_mss = TCP_RECV_MSS;
    tcp->recv_buffer_size = (tcp->recv_buffer_size + TCP_RECV_MSS - 1) /
                            TCP_RECV_MSS * TCP_RECV_MSS;
    if (tcp->recv_buffer_size > params.sock_max_recv_k * 1024) {
        tcp->recv_buffer_size = params.sock_max_recv_k * 1024;
    }
    tcp->dst = dst;
    tcp->dst_port = dst_port;
    LARGE_INTEGER now;
    xnet_time_now(&now);
    tcp->seq_iss = now.u.LowPart;
    tcp->recv_window = tcp->recv_buffer_size;
    return tcp_xmit_syn(tcp, syn_received);
}

BOOL XnStack::tcp_recv_syn(XnTcpSocket *listener,
                           const XnTcpHeaderTail *tcp_header, XnIpAddr src,
                           XnIpPort src_port, const BYTE *options,
                           UINT options_size)
{
    DWORD mss;
    if (!tcp_options_parse(options, options_size, &mss)) {
        return FALSE;
    }
    XnTcpSocket *tcp = tcp_pending_new(listener);
    if (tcp != 0) {
        tcp->state = TCP_STATE_SYN_RECEIVED;
        tcp->seq_irs = NTOHL(tcp_header->seq);
        tcp->seq_recv_next = tcp->seq_irs + 1;
        tcp->send_mss = mss;
        // owned while it connects, so a failure leaves it to be freed here
        tcp->flags_change(~0U, SOCKF_OWNED);
        NTSTATUS status = tcp_connect(tcp, src, src_port, TRUE);
        tcp->flags_change(~SOCKF_OWNED, 0);
        if (!NT_SUCCESS(status)) {
            if (tcp->flags & SOCKF_CLOSED_OWNED) {
                sock_free(tcp);
            } else {
                sock_close(tcp, TRUE);
            }
        } else {
            InsertTailList(&sockets, &tcp->link);
        }
    }
    return TRUE;
}

// SYN and FIN each consume one sequence number
#define TCP_FLAGS_SEQ_COUNT(flags)                                             \
    ((((flags) & TCP_SYN) != 0) + (((flags) & TCP_FIN) != 0))

void XnStack::tcp_recv_segment(XnPacket *packet, XnIpHeader *ip,
                               XnIpPort src_port, XnIpPort dst_port,
                               XnTcpHeaderTail *tcp_header, BYTE *data,
                               UINT size)
{
    UINT options_size =
        TCP_HEADER_LENGTH_SIZE(tcp_header->header_length) - TCP_HEADER_SIZE;
    // a SYN asks for a new connection, which no closing socket can take
    XnTcpSocket *tcp = (XnTcpSocket *)sock_lookup(
        dst_port, ip->src, src_port, SOCK_STREAM, tcp_header->flags & TCP_SYN);
    // a segment from another console, outside the security, needs a
    // SOCKF_INSECURE socket. with none, it goes unanswered
    if (!packet->is_esp() && !(packet->flags & PKTF_LOOPBACK) &&
        (tcp == 0 || !(tcp->flags & SOCKF_INSECURE))) {
        return;
    }
    if (tcp == 0) {
        goto reset;
    }
    if (tcp->state >= TCP_STATE_ESTABLISHED &&
        !(tcp_header->flags & (TCP_FIN | TCP_SYN | TCP_RST))) {
        tcp = tcp_recv_data(tcp, tcp_header, data, size);
        if (tcp == 0) {
            return;
        }
        if (tcp_header->flags & TCP_PSH) {
            tcp->ack_owed += TCP_ACK_IMMEDIATE;
        }
    } else {
        if (tcp->state == TCP_STATE_CLOSED) {
            goto reset;
        }
        BYTE flags = tcp_header->flags;
        // @hack spelling: has_ack holds flags & TCP_ACK, though each test could
        // use the expression, as the default case does
        BOOL has_ack = flags & TCP_ACK;
        switch (tcp->state) {
        case TCP_STATE_LISTEN:
            if (flags & TCP_RST) {
                return;
            }
            if (has_ack) {
                goto reset;
            }
            if (!(flags & TCP_SYN)) {
                return;
            }
            if (!tcp_recv_syn(tcp, tcp_header, ip->src, src_port,
                              data - options_size, options_size)) {
                goto reset;
            }
            break;
        case TCP_STATE_SYN_SENT:
            if (has_ack) {
                DWORD ack = NTOHL(tcp_header->ack);
                if (SEQ_LE(ack, tcp->seq_send_una) ||
                    SEQ_GT(ack, tcp->seq_send_next)) {
                    goto reset;
                }
            }
            if (flags & TCP_RST) {
                if (has_ack) {
                    tcp_reset(tcp, XN_E_CONNRESET);
                }
                return;
            }
            if (!(flags & TCP_SYN)) {
                return;
            }
            if (!tcp_recv_syn_ack(tcp, tcp_header, data - options_size,
                                  options_size)) {
                goto reset;
            }
            break;
        default: {
            DWORD seq = NTOHL(tcp_header->seq);
            DWORD seq_start;
            DWORD seq_end;
            if (!tcp_window_trim(tcp, seq,
                                 seq + TCP_FLAGS_SEQ_COUNT(flags) + size,
                                 &seq_start, &seq_end)) {
                if (!(flags & TCP_RST)) {
                    tcp->ack_owed += TCP_ACK_IMMEDIATE;
                }
                break;
            }
            if (flags & TCP_RST) {
                tcp_reset(tcp, XN_E_CONNRESET);
                return;
            }
            if (flags & TCP_SYN) {
                if (seq != seq_start) {
                    return;
                }
                // tcp_reset frees only a pending or a closing socket. nothing
                // listens, and a SYN's lookup skips closing ones, so tcp
                // stays
                tcp_reset(tcp, XN_E_CONNRESET);
                goto reset;
            }
            if (!(flags & TCP_ACK)) {
                return;
            }
            if (tcp->state == TCP_STATE_SYN_RECEIVED) {
                DWORD ack = NTOHL(tcp_header->ack);
                if (SEQ_LE(ack, tcp->seq_send_una) ||
                    SEQ_GT(ack, tcp->seq_send_next)) {
                    goto reset;
                }
                tcp_establish(tcp, tcp_header);
            }
            tcp = tcp_recv_data(tcp, tcp_header, data, size);
            if (tcp == 0) {
                return;
            }
            if (tcp_header->flags & TCP_FIN) {
                tcp_recv_fin(tcp, seq_end - 1);
            }
            break;
        }
        }
    }
    // @hack spelling: ack_owed > 0 here could read ack_owed != 0
    if (tcp->ack_owed > 0) {
        if (tcp->ack_owed >= 2 * tcp->recv_mss || tcp->recv_window == 0) {
            tcp_xmit_ack(tcp);
        } else {
            timer_set(&tcp->timer, ticks);
        }
    }
    return;
reset:
    // by RFC 793, a reset takes its number from the segment's acknowledgement.
    // for a segment without one, it acknowledges all the segment spans
    BYTE received_flags = tcp_header->flags;
    if (received_flags & TCP_RST) {
        return;
    }
    DWORD seq;
    DWORD ack;
    BYTE reset_flags;
    if (received_flags & TCP_ACK) {
        seq = NTOHL(tcp_header->ack);
        ack = 0;
        reset_flags = 0;
    } else {
        ack =
            NTOHL(tcp_header->seq) + TCP_FLAGS_SEQ_COUNT(received_flags) + size;
        seq = 0;
        reset_flags = TCP_ACK;
    }
    tcp_xmit_rst(tcp, ip->src, dst_port, src_port, seq, ack, reset_flags);
}
