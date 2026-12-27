// Winsock entry points, socket lifetime and packet delivery by sock_lookup

#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <winnt.h>
#include <winsockx.h>
#include <xboxkrnl.h>
#include "xnet/section.h"
#include "xnet/addr.h"
#include "xnet/base.h"
#include "xnet/sock/socket.h"
#include "xnet/stack.h"

INT XnStack::winsock_setsockopt(SOCKET s, INT level, INT optname,
                                const char *optval, INT optlen)
{
    INT error = this != 0 && wsa_startups > 0 ? 0 : WSANOTINITIALISED;
    if (error != 0) {
        SetLastError(error);
        return SOCKET_ERROR;
    }
    XnSocket *sock = xnet_socket_hold(s);
    if (sock == 0) {
        return SOCKET_ERROR;
    }
    DWORD value = optlen < (INT)sizeof(DWORD) ? *(const BYTE *)optval
                                              : *(const DWORD *)optval;
    // @hack spelling: gotos enter the default cases, and the outer default sits
    // between the cases of its switch. each case could set an error and break
    switch (level) {
    case SOL_SOCKET: {
        XnDpcScope dpc;
        switch (optname) {
        case SO_LINGER:
            if (!sock->is_tcp()) {
                goto no_option;
            }
            ((XnTcpSocket *)sock)->linger = *(const linger *)optval;
            break;
        case SO_BROADCAST:
            if (sock->flags & (SOCKF_TCP | SOCKF_VDP)) {
                goto no_option;
            }
            sock->flags_set_masked(SOCKF_BROADCAST,
                                   value ? SOCKF_BROADCAST : 0);
            break;
        case SO_REUSEADDR:
            // @bug logic: this option and SO_EXCLUSIVEADDRUSE each test their
            // own flag, where Winsock tests the other's. setting either twice
            // fails with WSAEINVAL, and both can be set at once
            if ((sock->flags & SOCKF_REUSEADDR) && value) {
                goto invalid;
            }
            sock->flags_set_masked(SOCKF_REUSEADDR,
                                   value ? SOCKF_REUSEADDR : 0);
            break;
        case SO_EXCLUSIVEADDRUSE:
            if ((sock->flags & SOCKF_EXCLUSIVEADDRUSE) && value) {
                goto invalid;
            }
            sock->flags_set_masked(SOCKF_EXCLUSIVEADDRUSE,
                                   value ? SOCKF_EXCLUSIVEADDRUSE : 0);
            break;
        case SO_DONTLINGER:
            if (!sock->is_tcp()) {
                goto no_option;
            }
            ((XnTcpSocket *)sock)->linger.l_onoff = value == 0;
            break;
        case SO_SNDBUF:
            error = sock_set_buffer_sizes(sock, value, sock->recv_buffer_size);
            if (!NT_SUCCESS(error)) {
                goto invalid;
            }
            break;
        case SO_XNET_INSECURE:
            if (sock->flags & SOCKF_VDP) {
                goto no_option;
            }
            if (optlen == sizeof(DWORD) && (const void *)optval == xo) {
                sock->flags_change(~0U, SOCKF_INSECURE);
            }
            break;
        case SO_RCVTIMEO:
            sock->recv_timeout = value;
            break;
        case SO_SNDTIMEO:
            sock->send_timeout = value;
            break;
        case SO_RCVBUF:
            error = sock_set_buffer_sizes(sock, sock->send_buffer_size, value);
            if (!NT_SUCCESS(error)) {
                goto invalid;
            }
            break;
        default:
            goto no_option;
        }
        break;
    }
    default:
    invalid:
        error = WSAEINVAL;
        break;
    case IPPROTO_TCP:
        if (!sock->is_tcp()) {
            goto no_option;
        }
        switch (optname) {
        default:
        no_option:
            error = WSAENOPROTOOPT;
            break;
        case TCP_NODELAY:
            sock->flags_set_masked(SOCKF_NODELAY, value ? SOCKF_NODELAY : 0);
            break;
        }
        break;
    }
    sock->signature = SOCK_SIGNATURE_OK;
    if (error != 0) {
        SetLastError(error);
        return SOCKET_ERROR;
    }
    return 0;
}

INT XnStack::winsock_bind(SOCKET s, const sockaddr *name, INT namelen)
{
    if (!sock_check_started()) {
        return SOCKET_ERROR;
    }
    XnSocket *sock = xnet_socket_hold(s);
    if (sock == 0) {
        return SOCKET_ERROR;
    }
    const sockaddr_in *sin = (const sockaddr_in *)name;
    DWORD error;
    if (sock->flags & SOCKF_BOUND) {
        error = WSAEINVAL;
    } else if (sin->sin_addr.s_addr != 0) {
        error = WSAEADDRNOTAVAIL;
    } else {
        NTSTATUS status = sock_bind(sock, sin->sin_port);
        error = NT_SUCCESS(status) ? 0 : RtlNtStatusToDosError(status);
    }
    sock->signature = SOCK_SIGNATURE_OK;
    if (error != 0) {
        SetLastError(error);
        return SOCKET_ERROR;
    }
    return 0;
}

INT XnStack::winsock_connect(SOCKET s, const sockaddr *name, INT namelen)
{
    if (!sock_check_started()) {
        return SOCKET_ERROR;
    }
    XnSocket *sock = xnet_socket_hold(s);
    if (sock == 0) {
        return SOCKET_ERROR;
    }
    DWORD error;
    if ((sock->flags & SOCKF_CONNECTED) && sock->is_tcp()) {
        error = WSAEISCONN;
    } else {
        const sockaddr_in *sin = (const sockaddr_in *)name;
        XnIpAddr dst = sin->sin_addr.s_addr;
        XnIpPort dst_port = sin->sin_port;
        NTSTATUS status;
        if (sec_addr_is_reset(dst)) {
            status = XN_E_HOSTUNREACH;
        } else if (sock->is_udp()) {
            status = udp_connect(sock, dst, dst_port);
        } else if (sock->flags & SOCKF_NONBLOCKING) {
            status = tcp_connect((XnTcpSocket *)sock, dst, dst_port, FALSE);
            if (NT_SUCCESS(status)) {
                status = XN_E_WOULDBLOCK;
            }
        } else {
            status = tcp_connect((XnTcpSocket *)sock, dst, dst_port, FALSE);
            if (NT_SUCCESS(status)) {
                // no limit, since the connection gives up at connect_tick
                status = sock_wait(sock, SOCK_EVENT_CONNECT, 0);
                sock->flags_change(~0U, SOCKF_CONNECT_SEEN);
            }
        }
        error = NT_SUCCESS(status) ? 0 : RtlNtStatusToDosError(status);
    }
    sock->signature = SOCK_SIGNATURE_OK;
    if (error != 0) {
        SetLastError(error);
        return SOCKET_ERROR;
    }
    return 0;
}

#define SELECT_READ_EVENTS                                                     \
    (SOCK_EVENT_READ | SOCK_EVENT_ACCEPT | SOCK_EVENT_CLOSE | SOCK_EVENT_ERROR)
#define SELECT_WRITE_EVENTS (SOCK_EVENT_WRITE | SOCK_EVENT_CONNECT)
#define SELECT_EXCEPT_EVENTS SOCK_EVENT_ERROR
#define TIME_UNITS_PER_MICROSECOND 10
#define MICROSECONDS_PER_SECOND 1000000
// the wait blocks select keeps on its stack. a wait on more sockets takes all
// its blocks from the kernel's pool
#define SELECT_WAIT_BLOCKS 3

INT XnStack::winsock_select(INT nfds, fd_set *readfds, fd_set *writefds,
                            fd_set *exceptfds, const timeval *timeout)
{
    KWAIT_BLOCK stack_blocks[SELECT_WAIT_BLOCKS];
    XnSelectEntry one_entry;
    LARGE_INTEGER interval;
    LARGE_INTEGER *wait_interval;
    void *one_object;
    INT selected = 0;
    KWAIT_BLOCK *blocks = stack_blocks;
    INT error;
    BOOL started = this != 0 && wsa_startups > 0;
    if (!started) {
        SetLastError(WSANOTINITIALISED);
        return SOCKET_ERROR;
    }
    // @hack type: mask each fd_count to its low 16 bits rather than using the
    // full field
    INT read_count = readfds ? readfds->fd_count & 0xffff : 0;
    INT write_count = writefds ? writefds->fd_count & 0xffff : 0;
    INT except_first = read_count + write_count;
    nfds = except_first + (exceptfds ? exceptfds->fd_count & 0xffff : 0);
    if (nfds == 0) {
        SetLastError(WSAEINVAL);
        return SOCKET_ERROR;
    }
    XnSelectEntry *entries;
    void **objects;
    if (nfds == 1) {
        objects = &one_object;
        entries = &one_entry;
        memset(&one_entry, 0, sizeof(one_entry));
    } else {
        entries = (XnSelectEntry *)sys_alloc_zeroed(
            nfds * sizeof(XnSelectEntry), 'hTEN');
        objects = (void **)ExAllocatePoolWithTag(nfds * sizeof(void *), 'hTEN');
        if (entries == 0 || objects == 0) {
            // the loop at release must read no entry
            nfds = 0;
            error = WSAENOBUFS;
            goto release;
        }
    }
    error = select_entries_add(readfds, entries, 0, SELECT_READ_EVENTS);
    if (error != 0) {
        goto release;
    }
    error =
        select_entries_add(writefds, entries, read_count, SELECT_WRITE_EVENTS);
    if (error != 0) {
        goto release;
    }
    error = select_entries_add(exceptfds, entries, except_first,
                               SELECT_EXCEPT_EVENTS);
    if (error != 0) {
        goto release;
    }
    if (timeout) {
        wait_interval = &interval;
        interval.QuadPart =
            (Int32x32To64(timeout->tv_sec, -MICROSECONDS_PER_SECOND) -
             timeout->tv_usec) *
            TIME_UNITS_PER_MICROSECOND;
    } else {
        wait_interval = 0;
    }
    // with a timeout of 0, select only polls, below
    if (wait_interval == 0 || wait_interval->QuadPart != 0) {
        INT wait_count = 0;
        INT i;
        XnSelectEntry *entry = entries;
        for (i = 0; i < nfds; i++, entry++) {
            XnSocket *sock = entry->sock;
            if (entry->events_all) {
                // peek so the poll after the wait can still report a completed
                // connection
                if (sock_poll_events(sock, entry->events_all,
                                     SOCK_POLL_ARM_PEEK)) {
                    break;
                }
                objects[wait_count++] = &sock->event;
            }
        }
        if (i == nfds) {
            if (wait_count > SELECT_WAIT_BLOCKS) {
                blocks = (KWAIT_BLOCK *)sys_alloc_zeroed(
                    wait_count * sizeof(KWAIT_BLOCK), 'hTEN');
                if (blocks == 0) {
                    error = WSAENOBUFS;
                    goto release;
                }
            }
            NTSTATUS status = KeWaitForMultipleObjects(
                wait_count, objects, WaitAny, UserRequest, UserMode, FALSE,
                wait_interval, blocks);
            // the wait gives the signalled object's index, or STATUS_TIMEOUT
            if ((status < 0 || status >= wait_count) &&
                status != STATUS_TIMEOUT) {
                error = WSAEFAULT;
                goto release;
            }
        }
    }
    if (readfds) {
        readfds->fd_count = 0;
    }
    if (writefds) {
        writefds->fd_count = 0;
    }
    if (exceptfds) {
        exceptfds->fd_count = 0;
    }
    // a block, since a goto to release may not pass entry's initialization
    {
        // @hack redundant: selected set to 0, which it holds already
        selected = 0;
        XnSelectEntry *entry = entries;
        for (INT c = nfds; c > 0; c--, entry++) {
            if (sock_poll_events(entry->sock, entry->events, SOCK_POLL_ONLY)) {
                fd_set *set = entry->set;
                UINT j;
                for (j = 0; j < set->fd_count; j++) {
                    if (set->fd_array[j] == entry->s) {
                        break;
                    }
                }
                if (j == set->fd_count && set->fd_count < FD_SETSIZE) {
                    entry->set->fd_array[j] = entry->s;
                    entry->set->fd_count++;
                }
                selected++;
            }
        }
    }
    // @hack redundant: error set to 0, which it holds already
    error = 0;
release:
    XnSelectEntry *entry = entries;
    for (INT c = nfds; c > 0; c--, entry++) {
        XnSocket *sock = entry->sock;
        if (sock && entry->events_all) {
            sock->flags_change(~SOCK_EVENT_ALL, 0);
            sock->signature = SOCK_SIGNATURE_OK;
        }
    }
    if (blocks != stack_blocks && blocks != 0) {
        ExFreePool(blocks);
    }
    if (entries != &one_entry && entries != 0) {
        ExFreePool(entries);
    }
    if (objects != &one_object && objects != 0) {
        ExFreePool(objects);
    }
    if (error != 0) {
        SetLastError(error);
        return SOCKET_ERROR;
    }
    return selected;
}

BOOL XnStack::winsock_get_overlapped_result(SOCKET s, WSAOVERLAPPED *overlapped,
                                            DWORD *transferred, BOOL wait,
                                            DWORD *flags)
{
    if (!sock_check_started()) {
        return FALSE;
    }
    XnSocket *sock = xnet_socket_hold(s);
    if (sock == 0) {
        return FALSE;
    }
    if (overlapped->OffsetHigh == XN_E_IO_PENDING && wait) {
        WaitForSingleObject(overlapped->hEvent, INFINITE);
        // a DPC can still complete the request before the scope begins, so the
        // status is tested again in it
        XnDpcScope dpc;
        if (overlapped->OffsetHigh == XN_E_IO_PENDING) {
            sock_request_complete(sock, (XnSocketRequest *)overlapped->Internal,
                                  overlapped->Offset ? 0 : XN_E_CANCELLED);
        }
    }
    NTSTATUS status = overlapped->OffsetHigh;
    DWORD error;
    // @hack redundant: status tested against XN_E_IO_PENDING, which NT_SUCCESS
    // takes for a failure anyway
    if (status != XN_E_IO_PENDING && NT_SUCCESS(status)) {
        *transferred = overlapped->Offset;
        *flags = overlapped->InternalHigh;
        error = 0;
    } else if (status == XN_E_IO_PENDING) {
        error = WSA_IO_INCOMPLETE;
    } else {
        error = RtlNtStatusToDosError(status);
    }
    sock->signature = SOCK_SIGNATURE_OK;
    if (error != 0) {
        SetLastError(error);
        return FALSE;
    }
    return TRUE;
}

INT XnStack::winsock_cancel_overlapped_io(SOCKET s)
{
    if (!sock_check_started()) {
        return SOCKET_ERROR;
    }
    XnSocket *sock = xnet_socket_hold(s);
    if (sock == 0) {
        return SOCKET_ERROR;
    }
    {
        XnDpcScope dpc;
        sock_request_complete(sock, sock->recv_request, XN_E_CANCELLED);
        sock_request_complete(sock, sock->send_request, XN_E_CANCELLED);
    }
    sock->signature = SOCK_SIGNATURE_OK;
    return 0;
}

NTSTATUS XnStack::sock_recv(XnSocket *sock, XnSocketRecvRequest *request)
{
    if (sock->is_tcp()) {
        if (!(sock->flags & SOCKF_CONNECTED)) {
            return XN_E_NOTCONN;
        }
    } else if (!(sock->flags & SOCKF_BOUND)) {
        return XN_E_INVAL;
    }
    if (sock->flags & SOCKF_NOMORE_RECV) {
        return !NT_SUCCESS(sock->status) ? sock->status : XN_E_SHUTDOWN;
    }
    WSAOVERLAPPED blocking_overlapped;
    WSAOVERLAPPED *overlapped = request->overlapped;
    if (overlapped) {
        KEVENT *event;
        request->event = overlapped->hEvent != 0 &&
                                 ObReferenceObjectByHandle(
                                     overlapped->hEvent, ExEventObjectType,
                                     (void **)&event) == STATUS_SUCCESS
                             ? event
                             : 0;
        if (request->event == 0) {
            return XN_E_SYSCALLFAILURE;
        }
    } else {
        request->event = 0;
    }
    BOOL tcp = sock->is_tcp();
    // @hack spelling: empty tests !tcp. swapping the two arms would let
    // it test tcp
    BOOL empty = !tcp ? IsListEmpty(&sock->received) : sock->recv_size == 0;
    if (empty && overlapped == 0) {
        if (sock->flags & SOCKF_NONBLOCKING) {
            // a stream whose peer has sent its FIN goes on, to read its end
            if (!tcp || ((XnTcpSocket *)sock)->state < TCP_STATE_CLOSING) {
                return XN_E_WOULDBLOCK;
            }
        } else {
            request->overlapped = &blocking_overlapped;
            request->event = &sock->event;
            request->event->Header.SignalState = 0;
        }
    }
    NTSTATUS status;
    if (sock->is_udp()) {
        status = udp_recv(sock, request);
    } else {
        status = tcp_recv((XnTcpSocket *)sock, request);
    }
    if (status == XN_E_IO_PENDING) {
        if (overlapped == 0) {
            LARGE_INTEGER interval;
            // @bug arithmetic: as in sock_wait, a recv_timeout of 0x80000000 ms
            // or more ends the wait at once
            interval.QuadPart =
                Int32x32To64(sock->recv_timeout, -TIME_UNITS_PER_MILLISECOND);
            KeWaitForSingleObject(request->event, UserRequest, UserMode, FALSE,
                                  sock->recv_timeout ? &interval : 0);
            // a DPC can still complete the request before the scope begins, so
            // the status is tested again in it
            if (blocking_overlapped.OffsetHigh == XN_E_IO_PENDING) {
                XnDpcScope dpc;
                if (blocking_overlapped.OffsetHigh == XN_E_IO_PENDING) {
                    sock_request_complete(sock, request, XN_E_TIMEDOUT);
                }
            }
            *request->received = blocking_overlapped.Offset;
            status = blocking_overlapped.OffsetHigh;
            request->flags = blocking_overlapped.InternalHigh;
        }
    } else if (overlapped) {
        overlapped->InternalHigh = request->flags;
        overlapped->Offset = *request->received;
        overlapped->OffsetHigh = status;
        KeSetEvent(request->event, 0, FALSE);
        ObfDereferenceObject(request->event);
    }
    return status;
}

NTSTATUS XnStack::sock_send(XnSocket *sock, XnSocketSendRequest *request)
{
    if (!(sock->flags & SOCKF_CONNECTED) && request->to == 0) {
        return XN_E_NOTCONN;
    }
    if (sock->flags & SOCKF_NOMORE_SEND) {
        return !NT_SUCCESS(sock->status) ? sock->status : XN_E_SHUTDOWN;
    }
    WSAOVERLAPPED *overlapped = request->overlapped;
    if (overlapped) {
        KEVENT *event;
        request->event = overlapped->hEvent != 0 &&
                                 ObReferenceObjectByHandle(
                                     overlapped->hEvent, ExEventObjectType,
                                     (void **)&event) == STATUS_SUCCESS
                             ? event
                             : 0;
        if (request->event == 0) {
            return XN_E_SYSCALLFAILURE;
        }
    }
    NTSTATUS status = 0;
    if (sock->send_size >= sock->send_buffer_size) {
        if (overlapped) {
            status = sock_queue_send(sock, request);
            if (status == XN_E_IO_PENDING) {
                return status;
            }
        } else {
            if ((sock->flags & SOCKF_NONBLOCKING) || sock->send_request) {
                return XN_E_WOULDBLOCK;
            }
            status = sock_wait(sock, SOCK_EVENT_WRITE, sock->send_timeout);
            if (!NT_SUCCESS(status)) {
                return status;
            }
        }
    }
    if (NT_SUCCESS(status)) {
        if (sock->is_udp()) {
            status = udp_send(sock, request, 0);
        } else {
            status = tcp_send((XnTcpSocket *)sock, request, 0);
        }
    }
    if (overlapped) {
        overlapped->InternalHigh = 0;
        overlapped->Offset = request->size;
        overlapped->OffsetHigh = status;
        KeSetEvent(request->event, 0, FALSE);
        ObfDereferenceObject(request->event);
    }
    return status;
}

#define SOCK_LOOKUP_NO_MATCH 3 // exceeds any valid wildcard count

XnSocket *XnStack::sock_lookup(WORD src_port, XnIpAddr dst, WORD dst_port,
                               BYTE type, BOOL skip_closing)
{
    XnSocket *best = 0;
    // how many of best's dst and dst_port are 0, and so take any
    UINT best_wild = SOCK_LOOKUP_NO_MATCH;
    BOOL udp = type == SOCK_DGRAM;
    for (XnSocket *sock = sock_first(); sock; sock = sock_next(sock)) {
        if (sock->is_udp() != udp || sock->src_port != src_port) {
            continue;
        }
        if (skip_closing && (sock->flags & SOCKF_CLOSING)) {
            continue;
        }
        UINT wild = 0;
        if (sock->dst != dst) {
            if (sock->dst != 0) {
                continue;
            }
            wild = 1;
        }
        if (sock->dst_port != dst_port) {
            if (sock->dst_port != 0) {
                continue;
            }
            wild++;
        }
        if (wild == 0) {
            best = sock;
            break;
        }
        if (wild < best_wild) {
            best = sock;
            best_wild = wild;
        }
    }
    return best;
}

NTSTATUS XnStack::sock_close(XnSocket *sock, BOOL abort)
{
    XnDpcScope dpc;
    if (sock->is_tcp() && !tcp_close((XnTcpSocket *)sock, abort)) {
        sock->flags_change(~0U, SOCKF_CLOSING | SOCKF_NOMORE_RECV |
                                    SOCKF_NOMORE_SEND);
        sock->signature = SOCK_SIGNATURE_FREED;
    } else {
        RemoveEntryList(&sock->link);
        sock_drain(sock);
        if (sock->flags & SOCKF_OWNED) {
            sock->flags_change(~0U, SOCKF_CLOSED_OWNED);
        } else {
            sock_free(sock);
        }
    }
    return 0;
}

INT XnStack::winsock_recv(SOCKET s, WSABUF *buffers, DWORD buffer_count,
                          DWORD *received, DWORD *flags,
                          WSAOVERLAPPED *overlapped, void *completion_routine)
{
    if (!sock_check_started()) {
        return SOCKET_ERROR;
    }
    XnSocket *sock = xnet_socket_hold(s);
    if (sock == 0) {
        return SOCKET_ERROR;
    }
    XnSocketRecvRequest request;
    request.buffer = (BYTE *)buffers->buf;
    request.size = buffers->len;
    request.from = 0;
    request.flags = *flags;
    request.received = received;
    request.overlapped = overlapped;
    NTSTATUS status = sock_recv(sock, &request);
    *flags = request.flags;
    DWORD error = NT_SUCCESS(status) ? 0 : RtlNtStatusToDosError(status);
    sock->signature = SOCK_SIGNATURE_OK;
    if (error != 0) {
        SetLastError(error);
        return SOCKET_ERROR;
    }
    return 0;
}

INT XnStack::winsock_send(SOCKET s, WSABUF *buffers, DWORD buffer_count,
                          DWORD *sent, DWORD flags, WSAOVERLAPPED *overlapped,
                          void *completion_routine)
{
    if (!sock_check_started()) {
        return SOCKET_ERROR;
    }
    XnSocket *sock = xnet_socket_hold(s);
    if (sock == 0) {
        return SOCKET_ERROR;
    }
    XnSocketSendRequest request;
    request.overlapped = overlapped;
    request.buffers = buffers;
    // @hack type: narrow buffer_count to WORD before use
    request.buffer_count = (WORD)buffer_count;
    request.size = xnet_buffers_length(buffers, buffer_count);
    request.to = 0;
    NTSTATUS status = sock_send(sock, &request);
    DWORD error;
    if (NT_SUCCESS(status)) {
        *sent = request.size;
        error = 0;
    } else {
        error = RtlNtStatusToDosError(status);
    }
    sock->signature = SOCK_SIGNATURE_OK;
    if (error != 0) {
        SetLastError(error);
        return SOCKET_ERROR;
    }
    return 0;
}

INT XnStack::winsock_send_to(SOCKET s, WSABUF *buffers, DWORD buffer_count,
                             DWORD *sent, DWORD flags, const sockaddr *to,
                             INT to_size, WSAOVERLAPPED *overlapped,
                             void *completion_routine)
{
    if (!sock_check_started()) {
        return SOCKET_ERROR;
    }
    XnSocket *sock = xnet_socket_hold(s);
    if (sock == 0) {
        return SOCKET_ERROR;
    }
    XnSocketSendRequest request;
    request.overlapped = overlapped;
    request.buffers = buffers;
    // @hack type: narrow buffer_count to WORD before use
    request.buffer_count = (WORD)buffer_count;
    request.size = xnet_buffers_length(buffers, buffer_count);
    const sockaddr_in *sin = (const sockaddr_in *)to;
    NTSTATUS status;
    DWORD error;
    if (sock->is_tcp() || sin == 0) {
        request.to = 0;
    } else {
        XnIpAddr dst = sin->sin_addr.s_addr;
        if (dst == 0 || sin->sin_port == 0 ||
            (dst.is_loopback() && dst != IPADDR_LOOPBACK)) {
            error = WSAEADDRNOTAVAIL;
            goto release;
        }
        // @hack redundant: is_multicast already excludes IPADDR_BROADCAST,
        // making the separate comparison with dst unnecessary
        if (dst.is_multicast() && dst != IPADDR_BROADCAST &&
            !(sock->flags & SOCKF_INSECURE)) {
            error = WSAEADDRNOTAVAIL;
            goto release;
        }
        if (dst == IPADDR_BROADCAST && !(sock->flags & SOCKF_BROADCAST)) {
            error = WSAEACCES;
            goto release;
        }
        if (!(sock->flags & SOCKF_BOUND)) {
            status = sock_bind(sock, 0);
            if (!NT_SUCCESS(status)) {
                error = RtlNtStatusToDosError(status);
                goto release;
            }
        }
        request.to = sin;
    }
    status = sock_send(sock, &request);
    if (NT_SUCCESS(status)) {
        *sent = request.size;
        error = 0;
    } else {
        error = RtlNtStatusToDosError(status);
    }
release:
    sock->signature = SOCK_SIGNATURE_OK;
    if (error != 0) {
        SetLastError(error);
        return SOCKET_ERROR;
    }
    return 0;
}

void XnStack::sock_close_all(void)
{
    if (!(flags & STACK_SOCK_INIT)) {
        return;
    }
    XnDpcScope dpc;
    while (!IsListEmpty(&sockets)) {
        sock_close(CONTAINING_RECORD(sockets.Flink, XnSocket, link), TRUE);
    }
    while (!IsListEmpty(&sockets_reset)) {
        sock_close(CONTAINING_RECORD(sockets_reset.Flink, XnSocket, link),
                   TRUE);
    }
}

XnSocket *XnStack::sock_alloc(BOOL tcp, BOOL pool)
{
    UINT size = tcp ? sizeof(XnTcpSocket) : sizeof(XnSocket);
    DWORD tag = tcp ? 'aTEN' : '8TEN';
    while (socket_count >= params.startup.cfgSockMaxSockets) {
        XnTcpSocket *soonest = 0;
        for (XnSocket *sock = sock_first(); sock; sock = sock_next(sock)) {
            if (sock->is_tcp() && (sock->flags & SOCKF_CLOSING) &&
                (soonest == 0 ||
                 ((XnTcpSocket *)sock)->close_tick < soonest->close_tick)) {
                soonest = (XnTcpSocket *)sock;
            }
        }
        if (soonest == 0) {
            break;
        }
        sock_close(soonest, TRUE);
    }
    // @hack redundant: this test repeats the loop condition. the break could
    // return null itself
    if (socket_count >= params.startup.cfgSockMaxSockets) {
        return 0;
    }
    XnSocket *sock = (XnSocket *)(pool ? pool_alloc_zeroed(size, tag)
                                       : sys_alloc_zeroed(size, tag));
    if (sock != 0) {
        sock->signature = SOCK_SIGNATURE_OK;
        sock->flags = (tcp ? SOCKF_TCP : 0) | (pool ? SOCKF_POOL : 0);
        sock->send_buffer_size =
            params.startup.cfgSockDefaultSendBufsizeInK * 1024;
        sock->recv_buffer_size =
            params.startup.cfgSockDefaultRecvBufsizeInK * 1024;
        InitializeListHead(&sock->received);
        InitializeListHead(&sock->send_packets);
        InitializeListHead(&sock->link);
        KeInitializeEvent(&sock->event, NotificationEvent, FALSE);
        if (tcp) {
            tcp_init_state((XnTcpSocket *)sock);
        }
        socket_count++;
    }
    return sock;
}

INT XnStack::winsock_closesocket(SOCKET s)
{
    if (!sock_check_started()) {
        return SOCKET_ERROR;
    }
    XnSocket *sock = xnet_socket_hold(s);
    if (sock == 0) {
        return SOCKET_ERROR;
    }
    NTSTATUS status;
    {
        XnDpcScope dpc;
        if (sock->flags & SOCKF_CLOSED_OWNED) {
            sock_free(sock);
            status = 0;
        } else {
            sock->flags_change(~SOCKF_OWNED, 0);
            status = sock_close(sock, FALSE);
        }
    }
    DWORD error = NT_SUCCESS(status) ? 0 : RtlNtStatusToDosError(status);
    if (error != 0) {
        SetLastError(error);
        return SOCKET_ERROR;
    }
    return 0;
}

void XnStack::sock_term(void)
{
    {
        XnDpcScope dpc;
        if (flags & STACK_SOCK_INIT) {
            ip_stop();
            sock_close_all();
        }
        flags_set(STACK_SOCK_TERM);
        ip_term();
    }
    logon_challenge_free();
}

SOCKET XnStack::winsock_socket(INT af, INT type, INT protocol)
{
    if (!sock_check_started()) {
        return INVALID_SOCKET;
    }
    DWORD error;
    if (af != 0 && af != AF_INET) {
        error = WSAEAFNOSUPPORT;
    } else if (type != 0 && type != SOCK_STREAM && type != SOCK_DGRAM) {
        error = WSAESOCKTNOSUPPORT;
    } else if (protocol != 0 && protocol != IPPROTO_TCP &&
               protocol != IPPROTO_UDP && protocol != IPPROTO_VDP) {
        error = WSAEPROTONOSUPPORT;
    } else {
        if (type == 0) {
            type = protocol == IPPROTO_UDP || protocol == IPPROTO_VDP
                       ? SOCK_DGRAM
                       : SOCK_STREAM;
        }
        if (protocol == 0) {
            protocol = type == SOCK_DGRAM ? IPPROTO_UDP : IPPROTO_TCP;
        }
        BOOL tcp = type == SOCK_STREAM;
        if (tcp != (protocol == IPPROTO_TCP)) {
            error = WSAEPROTONOSUPPORT;
        } else {
            {
                XnDpcScope dpc;
                XnSocket *sock = sock_alloc(tcp, FALSE);
                if (sock) {
                    sock->flags_change(~0U, SOCKF_OWNED);
                    if (protocol == IPPROTO_VDP) {
                        sock->flags_change(~0U, SOCKF_VDP);
                    }
                    InsertTailList(&sockets, &sock->link);
                    return (SOCKET)sock;
                }
            }
            SetLastError(WSAENOBUFS);
            return INVALID_SOCKET;
        }
    }
    SetLastError(error);
    return INVALID_SOCKET;
}
