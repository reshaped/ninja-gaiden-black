// shared Winsock operations: hold, bind, poll, wait on and drain sockets, and
// keep requests until they can complete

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

// the ports that bind gives in turn for port 0, in host order
#define SOCK_PORT_FIRST 1024
#define SOCK_PORT_LAST 1255
#define SOCK_PORTS (SOCK_PORT_LAST - SOCK_PORT_FIRST + 1)

DWORD xnet_buffers_length(const WSABUF *buffers, DWORD count)
{
    DWORD length = 0;
    for (; count != 0; count--, buffers++) {
        length += buffers->len;
    }
    return length;
}

void xnet_buffers_copy(const WSABUF *buffers, DWORD count, DWORD offset,
                       BYTE *target, DWORD size)
{
    while (size > 0 && count-- != 0) {
        char *source = buffers->buf;
        DWORD length = buffers->len;
        if (offset > 0) {
            DWORD skip = offset < length ? offset : length;
            source += skip;
            length -= skip;
            offset -= skip;
        }
        if (length > 0) {
            if (size < length) {
                length = size;
            }
            memcpy(target, source, length);
            size -= length;
            target += length;
        }
        buffers++;
    }
}

INT __stdcall WSAGetLastError(void)
{
    return GetLastError();
}

XnSocket *xnet_socket_hold(SOCKET s)
{
    XnSocket *sock = (XnSocket *)s;
    DWORD error;
    if (s == 0 || s == INVALID_SOCKET) {
        error = WSAENOTSOCK;
    } else {
        LONG signature = InterlockedCompareExchange(
            &sock->signature, SOCK_SIGNATURE_BUSY, SOCK_SIGNATURE_OK);
        if (signature == SOCK_SIGNATURE_OK) {
            return sock;
        }
        error = signature == SOCK_SIGNATURE_BUSY ? WSAEINPROGRESS : WSAENOTSOCK;
    }
    SetLastError(error);
    return 0;
}

NTSTATUS XnStack::sock_init(XnInitParams *init)
{
    NTSTATUS status = ip_init(init);
    if (!NT_SUCCESS(status)) {
        return status;
    }
    flags_set(STACK_SOCK_INIT);
    InitializeListHead(&sockets);
    InitializeListHead(&sockets_reset);
    port_next = SOCK_PORT_FIRST;
    return 0;
}

void XnSocket::flags_change(DWORD keep, DWORD set)
{
    LONG old;
    do {
        old = flags;
    } while (InterlockedCompareExchange(&flags, (old & keep) | set, old) !=
             old);
}

void XnStack::sock_free(XnSocket *sock)
{
    sock->signature = SOCK_SIGNATURE_FREED;
    if (sock->flags & SOCKF_POOL) {
        pool_free(sock);
    } else {
        ExFreePool(sock);
    }
    socket_count--;
}

void XnStack::sock_packet_release(XnPacket *packet)
{
    if (--((XnSocketPacket *)packet)->refs == 0) {
        packet_free(packet);
    } else {
        // the adapter has the other reference. it frees the packet when done
        packet->complete = &XnStack::packet_free;
    }
}

void XnStack::sock_recv_flush(XnSocket *sock)
{
    while (!IsListEmpty(&sock->received)) {
        LIST_ENTRY *entry = sock->received.Flink;
        RemoveEntryList(entry);
        pool_free(entry);
    }
    sock->recv_size = 0;
}

INT XnStack::winsock_shutdown(SOCKET s, INT how)
{
    if (!sock_check_started()) {
        return SOCKET_ERROR;
    }
    XnSocket *sock = xnet_socket_hold(s);
    if (sock == 0) {
        return SOCKET_ERROR;
    }
    DWORD stop;
    switch (how) {
    case SD_RECEIVE:
        stop = SOCKF_NOMORE_RECV;
        break;
    case SD_SEND:
        stop = SOCKF_NOMORE_SEND;
        break;
    default:
        stop = SOCKF_NOMORE_RECV | SOCKF_NOMORE_SEND;
        break;
    }
    NTSTATUS status;
    DWORD error;
    if (!sock->is_tcp()) {
        status = udp_shutdown(sock, stop);
    } else if (!(sock->flags & SOCKF_CONNECTED)) {
        // @hack spelling: goto release skips RtlNtStatusToDosError. testing for
        // this case first avoids the jump
        error = WSAENOTCONN;
        goto release;
    } else {
        status = tcp_shutdown((XnTcpSocket *)sock, stop, TRUE);
    }
    error = NT_SUCCESS(status) ? 0 : RtlNtStatusToDosError(status);
release:
    sock->signature = SOCK_SIGNATURE_OK;
    if (error != 0) {
        SetLastError(error);
        return SOCKET_ERROR;
    }
    return 0;
}

INT XnStack::winsock_ioctlsocket(SOCKET s, LONG cmd, DWORD *argp)
{
    if (!sock_check_started()) {
        return SOCKET_ERROR;
    }
    XnSocket *sock = xnet_socket_hold(s);
    if (sock == 0) {
        return SOCKET_ERROR;
    }
    DWORD error = 0;
    switch (cmd) {
    case FIONBIO:
        sock->flags_set_masked(SOCKF_NONBLOCKING,
                               *argp ? SOCKF_NONBLOCKING : 0);
        break;
    case FIONREAD: {
        XnDpcScope dpc;
        DWORD size;
        if (sock->is_udp()) {
            if (IsListEmpty(&sock->received)) {
                size = 0;
            } else {
                size = CONTAINING_RECORD(sock->received.Flink, XnUdpRecvBuffer,
                                         link)
                           ->size;
                // an empty datagram counts as 1 byte, as 0 means none waits
                if (size == 0) {
                    size = 1;
                }
            }
        } else {
            size = sock->recv_size;
        }
        *argp = size;
        break;
    }
    default:
        error = WSAENOPROTOOPT;
        break;
    }
    sock->signature = SOCK_SIGNATURE_OK;
    if (error != 0) {
        SetLastError(error);
        return SOCKET_ERROR;
    }
    return 0;
}

NTSTATUS XnStack::sock_set_buffer_sizes(XnSocket *sock, INT send_size,
                                        INT recv_size)
{
    INT limit = params.sock_max_send_k * 1024;
    if (send_size > limit) {
        send_size = limit;
    } else if (send_size <= 0) {
        send_size = 1;
    }
    limit = params.sock_max_recv_k * 1024;
    // @hack redundant: the <= test sets a size of 0 back to 0. < 0 is enough
    if (recv_size > limit) {
        recv_size = limit;
    } else if (recv_size <= 0) {
        recv_size = 0;
    }
    NTSTATUS status = 0;
    if (sock->is_tcp()) {
        sock->send_buffer_size = send_size;
        // @hack type: an INT cast on recv_buffer_size. the size could
        // stay a DWORD
        if (((XnTcpSocket *)sock)->state > TCP_STATE_LISTEN &&
            recv_size < (INT)sock->recv_buffer_size) {
            status = XN_E_INVAL;
        } else {
            sock->recv_buffer_size = recv_size;
        }
    } else {
        sock->send_buffer_size = send_size;
        sock->recv_buffer_size = recv_size;
    }
    return status;
}

NTSTATUS XnStack::sock_bind(XnSocket *sock, XnIpPort port)
{
    INT tries;
    if (port.value != 0) {
        tries = 0;
    } else {
        tries = params.startup.cfgSockMaxSockets < SOCK_PORTS
                    ? params.startup.cfgSockMaxSockets
                    : SOCK_PORTS;
    }
    XnDpcScope dpc;
    for (;;) {
        if (tries-- > 0) {
            port.value = HTONS(port_next);
            if (++port_next > SOCK_PORT_LAST) {
                port_next = SOCK_PORT_FIRST;
            }
        }
        // sockets of the same type can share a port only if the new socket sets
        // SO_REUSEADDR and neither socket sets SO_EXCLUSIVEADDRUSE
        XnSocket *other;
        for (other = sock_first(); other != 0; other = sock_next(other)) {
            if ((other->flags & SOCKF_BOUND) &&
                other->is_udp() == sock->is_udp() &&
                other->src_port == port.value &&
                ((other->flags & SOCKF_EXCLUSIVEADDRUSE) ||
                 (sock->flags & SOCKF_EXCLUSIVEADDRUSE) ||
                 !(sock->flags & SOCKF_REUSEADDR))) {
                break;
            }
        }
        if (other == 0) {
            sock->src_port = port.value;
            sock->flags_change(~0U, SOCKF_BOUND);
            return 0;
        }
        if (tries <= 0) {
            return XN_E_ADDRINUSE;
        }
    }
}

INT XnStack::select_entries_add(fd_set *set, XnSelectEntry *entries,
                                INT entry_count, DWORD events)
{
    // @hack type: mask fd_count to 16 bits rather than using the full field
    INT count = set ? (set->fd_count & 0xffff) : 0;
    for (INT i = 0; i < count; i++) {
        SOCKET s = set->fd_array[i];
        INT entry = entry_count + i;
        entries[entry].s = s;
        entries[entry].set = set;
        entries[entry].events = events;
        INT first;
        for (first = 0; first < entry; first++) {
            if (entries[first].s == s) {
                break;
            }
        }
        if (first == entry) {
            entries[entry].events_all = events;
            entries[entry].sock = xnet_socket_hold(s);
            if (entries[entry].sock == 0) {
                return GetLastError();
            }
        } else {
            entries[first].events_all |= events;
            entries[entry].events_all = 0;
            entries[entry].sock = entries[first].sock;
        }
    }
    return 0;
}

DWORD XnStack::sock_poll_events(XnSocket *sock, DWORD events, INT wait)
{
    XnDpcScope dpc;
    DWORD ready;
    if (sock->is_tcp()) {
        XnTcpSocket *tcp = (XnTcpSocket *)sock;
        if (sock->status < 0 && (events != SOCK_EVENT_ERROR ||
                                 !(sock->flags & SOCKF_CONNECT_SEEN))) {
            return SOCK_EVENT_ERROR;
        }
        BOOL accept = tcp->pending_first_ready() != 0;
        ready = sock->recv_size ? SOCK_EVENT_READ : 0;
        ready |= tcp->state >= TCP_STATE_CLOSING
                     ? SOCK_EVENT_READ | SOCK_EVENT_CLOSE
                     : 0;
        DWORD &ready_ref = ready;
        ready_ref |= accept ? SOCK_EVENT_ACCEPT : 0;
        if (sock->flags & SOCKF_CONNECTED) {
            if (sock->send_size < sock->send_buffer_size) {
                ready |= SOCK_EVENT_WRITE;
            }
            if ((events & SOCK_EVENT_CONNECT) &&
                !(sock->flags & SOCKF_CONNECT_SEEN)) {
                ready |= SOCK_EVENT_CONNECT;
                if (wait >= 0) {
                    sock->flags_change(~0U, SOCKF_CONNECT_SEEN);
                }
            }
        }
    } else {
        ready =
            (sock->send_size < sock->send_buffer_size ? SOCK_EVENT_WRITE : 0) |
            (!IsListEmpty(&sock->received) ? SOCK_EVENT_READ : 0);
    }
    ready &= events;
    // @bug logic: a poll for SOCK_EVENT_ERROR alone arms it here even where
    // SOCKF_CONNECT_SEEN keeps it from being reported. a select with the socket
    // in exceptfds alone then wakes at a reset, finds nothing ready, and
    // returns 0 before its timeout
    if (ready == 0 && wait != SOCK_POLL_ONLY) {
        sock->flags_set_masked(SOCK_EVENT_ALL, events);
        sock->event.Header.SignalState = 0;
    }
    return ready;
}

NTSTATUS XnStack::sock_queue_recv(XnSocket *sock, XnSocketRecvRequest *request)
{
    if (sock->recv_request != 0) {
        return XN_E_WOULDBLOCK;
    }
    if (request->event == 0) {
        return XN_E_WOULDBLOCK;
    }
    XnSocketRecvRequest *kept;
    if (request->event == &sock->event) {
        kept = request;
    } else {
        // winsock_recv returns before its local request completes
        kept = (XnSocketRecvRequest *)ExAllocatePoolWithTag(
            sizeof(XnSocketRecvRequest), 'cTEN');
        if (kept == 0) {
            return XN_E_NOBUFS;
        }
        *kept = *request;
    }
    sock->recv_request = kept;
    kept->overlapped->Offset = 0;
    kept->overlapped->InternalHigh = 0;
    kept->overlapped->Internal = (DWORD)kept;
    kept->overlapped->OffsetHigh = XN_E_IO_PENDING;
    return XN_E_IO_PENDING;
}

NTSTATUS XnStack::sock_queue_send(XnSocket *sock, XnSocketSendRequest *request)
{
    XnDpcScope dpc;
    NTSTATUS status;
    if (sock->send_request != 0) {
        status = XN_E_WOULDBLOCK;
    } else if (sock->send_size < sock->send_buffer_size) {
        status = 0;
    } else {
        DWORD size = sizeof(XnSocketSendRequest) +
                     request->buffer_count * sizeof(WSABUF) +
                     (request->to ? sizeof(sockaddr_in) : 0);
        XnSocketSendRequest *kept =
            (XnSocketSendRequest *)ExAllocatePoolWithTag(size, 'dTEN');
        if (kept == 0) {
            status = XN_E_NOBUFS;
        } else {
            sock->send_request = kept;
            *kept = *request;
            BYTE *next = (BYTE *)(kept + 1);
            if (request->to != 0) {
                kept->to = (sockaddr_in *)next;
                *(sockaddr_in *)next = *request->to;
                next = (BYTE *)(kept->to + 1);
            }
            kept->buffers = (WSABUF *)next;
            memcpy(next, request->buffers,
                   request->buffer_count * sizeof(WSABUF));
            kept->overlapped->Offset = 0;
            kept->overlapped->InternalHigh = 0;
            kept->overlapped->Internal = (DWORD)kept;
            kept->overlapped->OffsetHigh = status = XN_E_IO_PENDING;
        }
    }
    return status;
}

DWORD __stdcall inet_addr(const char *cp)
{
    DWORD parts[4];
    UINT count = 0;
    for (;;) {
        while (*cp == ' ') {
            cp++;
        }
        if (count >= 4) {
            break;
        }
        BYTE c = *cp;
        if (c == 0) {
            // @hack spelling: goto assemble skips the end-of-string test. a
            // break exits the loop at the same point
            goto assemble;
        }
        DWORD value = 0;
        if (c == '0' && (cp[1] == 'x' || cp[1] == 'X')) {
            cp += 2;
            const char *start = cp;
            for (;; cp++) {
                c = *cp;
                if (c >= '0' && c <= '9') {
                    value = value * 16 + c - '0';
                } else if (c >= 'a' && c <= 'f') {
                    value = value * 16 + c - 'a' + 10;
                } else if (c >= 'A' && c <= 'F') {
                    value = value * 16 + c - 'A' + 10;
                } else {
                    break;
                }
            }
            if (start == cp) {
                return INADDR_NONE;
            }
        } else if (c == '0') {
            do {
                value = value * 8 + c - '0';
                c = *++cp;
            } while (c >= '0' && c <= '7');
        } else if (c >= '1' && c <= '9') {
            do {
                value = value * 10 + c - '0';
                c = *++cp;
            } while (c >= '0' && c <= '9');
        } else {
            break;
        }
        while (*cp == ' ') {
            cp++;
        }
        if (*cp == '.') {
            cp++;
        }
        parts[count++] = value;
    }
    if (*cp != 0) {
        return INADDR_NONE;
    }
assemble:
    // each part is a byte, from the top down, but the last fills the rest
    DWORD address;
    switch (count) {
    case 1:
        address = parts[0];
        break;
    case 2:
        address = (parts[0] << 24) | (parts[1] & 0xffffff);
        break;
    case 3:
        address =
            (parts[0] << 24) | ((parts[1] & 0xff) << 16) | (parts[2] & 0xffff);
        break;
    case 4:
        address = (parts[0] << 24) | ((parts[1] & 0xff) << 16) |
                  ((parts[2] & 0xff) << 8) | (parts[3] & 0xff);
        break;
    default:
        address = 0;
        break;
    }
    return HTONL(address);
}

NTSTATUS XnStack::sock_wait(XnSocket *sock, DWORD events, DWORD timeout)
{
    LARGE_INTEGER interval;
    NTSTATUS status;
    DWORD ready = sock_poll_events(sock, events, SOCK_POLL_ARM);
    if (ready & SOCK_EVENT_ERROR) {
        // @hack spelling: goto return_status reaches the return after the wait.
        // this branch could return directly
        goto return_status;
    }
    if (ready != 0) {
        return 0;
    }
    // @bug arithmetic: Int32x32To64 treats timeout as a signed LONG. values of
    // 0x80000000 ms or more produce a positive interval, an absolute time in
    // 1601. the wait returns XN_E_TIMEDOUT immediately unless an event arrived
    // first
    interval.QuadPart = Int32x32To64(timeout, -TIME_UNITS_PER_MILLISECOND);
    status = KeWaitForSingleObject(&sock->event, UserRequest, UserMode, FALSE,
                                   timeout ? &interval : 0);
    status = status != STATUS_SUCCESS ? XN_E_TIMEDOUT : 0;
    sock->flags_change(~SOCK_EVENT_ALL, 0);
    if (NT_SUCCESS(status)) {
    return_status:
        return sock->status;
    }
    return status;
}

void XnStack::sock_request_complete(XnSocket *sock, XnSocketRequest *request,
                                    NTSTATUS status)
{
    if (request == 0) {
        return;
    }
    if (sock->send_request == request) {
        sock->send_request = 0;
    } else if (sock->recv_request == request) {
        sock->recv_request = 0;
    }
    request->overlapped->OffsetHigh = status;
    KeSetEvent(request->event, EVENT_INCREMENT, FALSE);
    if (request->event != &sock->event) {
        ObfDereferenceObject(request->event);
        ExFreePool(request);
    }
}

void XnStack::tcp_reset_from(XnIpAddr addr)
{
    if (!(flags & STACK_SOCK_INIT) || (flags & STACK_SOCK_TERM)) {
        return;
    }
    XnSocket *sock = sock_first();
    while (sock != 0) {
        // read first, since tcp_reset takes sock off the list
        XnSocket *next = sock_next(sock);
        if (sock->is_tcp() && ((XnTcpSocket *)sock)->state > TCP_STATE_LISTEN &&
            sock->dst != 0 &&
            (sock->dst == addr || (addr == 0 && !sock->dst.is_secure()))) {
            tcp_reset((XnTcpSocket *)sock, XN_E_CONNRESET);
        }
        sock = next;
    }
}

void XnStack::sock_drain(XnSocket *sock)
{
    NTSTATUS status = NT_SUCCESS(sock->status) ? XN_E_CANCELLED : sock->status;
    sock_request_complete(sock, sock->recv_request, status);
    sock_request_complete(sock, sock->send_request, status);
    sock_recv_flush(sock);
    while (!IsListEmpty(&sock->send_packets)) {
        LIST_ENTRY *entry = sock->send_packets.Flink;
        RemoveEntryList(entry);
        sock_packet_release(CONTAINING_RECORD(entry, XnSocketPacket, link));
    }
    sock->send_size = 0;
    if (sock->route != 0) {
        route_release(sock->route);
        sock->route = 0;
    }
}
