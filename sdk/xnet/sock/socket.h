// sockets of XNet with their waiting requests, packets and data. a SOCKET in a
// title is the address of an XnSocket
#ifndef XNET_SOCK_SOCKET_H
#define XNET_SOCK_SOCKET_H
#include <windef.h>
#include <winnt.h>
#include <winsockx.h>
#include <xboxkrnl.h>

#include "xnet/addr.h"
#include "xnet/base.h"
#include "xnet/timer.h"

struct XnRoute;

// a socket's signature, which every call checks first. in memory the bytes lie
// the other way round: SOC+, SOC* and soc-
#define SOCK_SIGNATURE_OK '+COS' // free for a call
#define SOCK_SIGNATURE_BUSY '*COS' // held for a call by xnet_socket_hold
#define SOCK_SIGNATURE_FREED '-cos' // closed by the title, or freed

// XnSocket's flags. the field holds SOCK_EVENT_ bits too, 0x800 to 0x10000

#define SOCKF_POOL 0x1 // from the stack's pool, not the kernel's
#define SOCKF_TCP 0x2 // a stream, whose record is an XnTcpSocket
#define SOCKF_VDP 0x4 // made for IPPROTO_VDP
#define SOCKF_NOMORE_SEND 0x8 // it sends nothing more
#define SOCKF_NOMORE_RECV 0x10 // it receives nothing more
#define SOCKF_BOUND 0x20 // src_port is its port
// a stream's connection has come up, even if it has ended since. a datagram
// socket sends to dst and dst_port, and takes from them alone
#define SOCKF_CONNECTED 0x40
// the connection ended before it came up, so connect may try again
#define SOCKF_CONNECT_FAILED 0x80
// the title knows how its connect ended. sock_poll_events then reports
// SOCK_EVENT_CONNECT no more, nor a failure to a poll for SOCK_EVENT_ERROR
// alone
#define SOCKF_CONNECT_SEEN 0x100
// the peer's window is too small for the next segment, and nothing is in
// flight. the timer sends the segment anyway at each rexmit_tick, as a probe
#define SOCKF_PERSIST 0x200
// fast recovery: repeated acknowledgements have sent the first segment again,
// and none has freed a segment since
#define SOCKF_FAST_REXMIT 0x400
// the title's options, which a listener's connections take from it
#define SOCKF_BROADCAST 0x20000
#define SOCKF_NONBLOCKING 0x40000
#define SOCKF_REUSEADDR 0x80000
#define SOCKF_EXCLUSIVEADDRUSE 0x100000
#define SOCKF_NODELAY 0x200000 // nothing reads it
#define SOCKF_INHERIT_MASK                                                     \
    (SOCKF_BROADCAST | SOCKF_NONBLOCKING | SOCKF_REUSEADDR |                   \
     SOCKF_EXCLUSIVEADDRUSE | SOCKF_NODELAY)
// its owner frees it, and sock_close does not. the title owns a socket until
// closesocket, and tcp_recv_syn a new connection while it connects
#define SOCKF_OWNED 0x400000
// sock_close has closed it, and its owner is to free it
#define SOCKF_CLOSED_OWNED 0x800000
// the title has let go of a stream, which still closes gracefully
#define SOCKF_CLOSING 0x1000000
// set by SO_XNET_INSECURE. it may send and take packets outside the security
#define SOCKF_INSECURE 0x2000000

// the events a socket can be ready for. a bit set in XnSocket's flags arms its
// event for a waiter: once it comes, the stack sets the socket's KEVENT. the
// waiter clears the bits after its wait
#define SOCK_EVENT_READ 0x800
#define SOCK_EVENT_WRITE 0x1000
#define SOCK_EVENT_ACCEPT 0x2000
#define SOCK_EVENT_CONNECT 0x4000
#define SOCK_EVENT_CLOSE 0x8000
#define SOCK_EVENT_ERROR 0x10000
#define SOCK_EVENT_ALL                                                         \
    (SOCK_EVENT_READ | SOCK_EVENT_WRITE | SOCK_EVENT_ACCEPT |                  \
     SOCK_EVENT_CONNECT | SOCK_EVENT_CLOSE | SOCK_EVENT_ERROR)

// sock_poll_events's wait: whether it arms the events when none is ready. with
// SOCK_POLL_ARM_PEEK, a connection it reports doesn't set SOCKF_CONNECT_SEEN,
// so a later poll reports it again
#define SOCK_POLL_ARM_PEEK (-1)
#define SOCK_POLL_ONLY 0
#define SOCK_POLL_ARM 1

// a Winsock error as an NTSTATUS, which RtlNtStatusToDosError turns back
#define NETERR(error) ((NTSTATUS)(0x80070000 | (error)))
#define XN_E_ACCES NETERR(WSAEACCES)
#define XN_E_INVAL NETERR(WSAEINVAL)
#define XN_E_ALREADY NETERR(WSAEALREADY)
#define XN_E_MSGSIZE NETERR(WSAEMSGSIZE)
#define XN_E_ADDRINUSE NETERR(WSAEADDRINUSE)
#define XN_E_ADDRNOTAVAIL NETERR(WSAEADDRNOTAVAIL)
#define XN_E_CONNRESET NETERR(WSAECONNRESET)
#define XN_E_NOBUFS NETERR(WSAENOBUFS)
#define XN_E_NOTCONN NETERR(WSAENOTCONN)
#define XN_E_SHUTDOWN NETERR(WSAESHUTDOWN)
#define XN_E_TIMEDOUT NETERR(WSAETIMEDOUT)
#define XN_E_CONNREFUSED NETERR(WSAECONNREFUSED)
#define XN_E_HOSTUNREACH NETERR(WSAEHOSTUNREACH)
#define XN_E_WOULDBLOCK NETERR(WSAEWOULDBLOCK)
#define XN_E_CANCELLED NETERR(WSAECANCELLED)
#define XN_E_SYSCALLFAILURE NETERR(WSASYSCALLFAILURE)
// the request is kept, to complete later. until then its overlapped's
// OffsetHigh holds this status. NT_SUCCESS takes it for a failure, so test for
// it first
#define XN_E_IO_PENDING NETERR(WSA_IO_PENDING)

// XOnline's own option of SOL_SOCKET, which sets SOCKF_INSECURE. optval must be
// the CXo that xonline_set was given, and optlen 4. any other does nothing, and
// succeeds. a VDP socket refuses the option
#define SO_XNET_INSECURE 0x4001

// a connection's states, RFC 793's. the code relies on their order. from
// TCP_STATE_ESTABLISHED on the connection has come up, and from
// TCP_STATE_CLOSING on the peer has sent its FIN
#define TCP_STATE_CLOSED 0
#define TCP_STATE_LISTEN 1
#define TCP_STATE_SYN_SENT 2
#define TCP_STATE_SYN_RECEIVED 3
#define TCP_STATE_ESTABLISHED 4
#define TCP_STATE_FIN_WAIT_1 5
#define TCP_STATE_FIN_WAIT_2 6
#define TCP_STATE_CLOSING 7
#define TCP_STATE_TIME_WAIT 8
#define TCP_STATE_CLOSE_WAIT 9
#define TCP_STATE_LAST_ACK 10

// the most data in a segment, each way, until the SYNs say otherwise
#define TCP_MSS_DEFAULT 0x200

// compare sequence numbers, which wrap
#define SEQ_LT(a, b) ((LONG)((a) - (b)) < 0)
#define SEQ_LE(a, b) ((LONG)((a) - (b)) <= 0)
#define SEQ_GT(a, b) ((LONG)((a) - (b)) > 0)
#define SEQ_GE(a, b) ((LONG)((a) - (b)) >= 0)

// what a receive and a send begin with
struct XnSocketRequest {
    // set when the request completes. it is the overlapped's event, referenced,
    // or the socket's own for a receive that blocks. any other receive has null
    // here, and a send with no overlapped leaves it unset
    KEVENT *event;
    // the caller's or null. sock_recv gives a receive that blocks its own
    WSAOVERLAPPED *overlapped;
};

// a receive. one that waits for data is its socket's recv_request. a receive
// that blocks waits there itself, and any other as a copy from the kernel's
// pool
struct XnSocketRecvRequest : XnSocketRequest {
    DWORD flags; // MSG_PARTIAL for a datagram cut to the buffer
    // gets the bytes received. a request that waits counts them in its
    // overlapped's Offset instead
    DWORD *received;
    // what is left of the caller's buffer, as a stream fills it
    BYTE *buffer;
    DWORD size;
    sockaddr_in *from; // gets the sender's address, or null

    __forceinline void set_from(XnIpAddr addr, WORD port)
    {
        if (from != 0) {
            from->sin_addr.s_addr = addr.value;
            from->sin_port = port;
        }
    }
};

// a send. one that waits for room is its socket's send_request, in a copy from
// the kernel's pool. the address and the WSABUFs are copied behind it, but the
// data stays in the caller's buffers
struct XnSocketSendRequest : XnSocketRequest {
    WSABUF *buffers;
    DWORD buffer_count;
    DWORD size; // of all the buffers. a stream cuts it to what it queued
    const sockaddr_in *to; // or null for the connected address
};

// a socket. it is on the stack's sockets, or on sockets_reset once tcp_reset
// has ended its connection
struct XnSocket {
    LIST_ENTRY link;
    LONG signature; // a SOCK_SIGNATURE_
    LONG flags; // SOCKF_ and SOCK_EVENT_ bits. flags_change changes them
    // set when an armed event comes, or when a receive that blocks completes
    KEVENT event;
    XnSocketRecvRequest *recv_request; // the waiting receive, or null
    // what has come and has not been read. a datagram socket has
    // XnUdpRecvBuffers in the order they came, and a stream XnTcpRecvBuffers in
    // sequence order
    LIST_ENTRY received;
    DWORD recv_size; // the bytes ready to read. a stream's are in sequence
    XnSocketSendRequest *send_request; // the waiting send, or null
    LIST_ENTRY send_packets; // XnSocketPackets not yet done with, in order
    DWORD send_size; // the sum of their data_size
    NTSTATUS status; // 0, or the failure that ended a stream's connection
    // the peer, in network order. 0 is any peer
    XnIpAddr dst;
    WORD dst_port;
    WORD src_port; // the socket's own, in network order
    XnRoute *route; // to dst, referenced, or null
    // each is in milliseconds, or 0 for none. one of 0x80000000 or more ends
    // the wait at once
    DWORD send_timeout;
    DWORD recv_timeout;
    DWORD send_buffer_size; // bytes
    DWORD recv_buffer_size; // bytes

    // keep the flags of keep and add those of set, in one atomic step
    void flags_change(DWORD keep, DWORD set);
    // give the flags of mask the values they have in value
    void flags_set_masked(DWORD mask, DWORD value)
    {
        flags_change(~mask, value & mask);
    }
    BOOL is_tcp()
    {
        return (flags & SOCKF_TCP) != 0;
    }
    BOOL is_udp()
    {
        return !is_tcp();
    }
};

// a packet on a socket's send_packets. a segment stays there until the peer
// acknowledges it, and a datagram until the adapter has sent it
struct XnSocketPacket : XnPacket {
    LIST_ENTRY link; // on send_packets
    XnSocket *socket;
    INT data_size; // the bytes it counts for in the socket's send_size
    LONG refs; // the socket's, and the adapter's while it sends the packet
};

// a connection's queued segment. only the first on send_packets is resent
struct XnTcpSegment : XnSocketPacket {
    DWORD seq;
    DWORD seq_next; // next sequence number. SYN and FIN each use one
    // send attempts, including retries while the adapter is still sending. the
    // count resets when a probe finds the window open. a closed window keeps
    // the count below tcp_max_rexmit
    WORD sends;
    BYTE tcp_flags; // its header's TCP_ flags
    BYTE header_size; // its TCP header's bytes, options and all
    DWORD send_tick; // when tcp_xmit_next sent it
};

// a piece of a stream, on its connection's received. the data follows it
struct XnTcpRecvBuffer {
    LIST_ENTRY link;
    UINT size; // the bytes not yet read
    DWORD seq_next; // the number after its last byte
    WORD data_offset; // from the record to the first byte not yet read
    BYTE tcp_flags; // of the segment it came in
};

// a stream: a connection, or a listener with its pending connections. nothing
// sets TCP_STATE_LISTEN, so no socket listens. times are in ticks, and sizes in
// bytes
struct XnTcpSocket : XnSocket {
    XnTcpSocket *listener; // the one a pending connection waits on, or null
    LIST_ENTRY pending; // a listener's list, or a connection's link on it
    XnTimer timer; // tcp_timer's
    BYTE state; // a TCP_STATE_
    BYTE pending_count;
    BYTE pending_max; // 0: nothing sets it
    BYTE dup_acks; // acknowledgements in a row that freed no segment
    linger linger;
    XnTcpSegment *seg_unsent; // the first still to go out, or null

    // tcp_reset zeroes every field from here on

    // bytes received since the last acknowledgement, plus TCP_ACK_IMMEDIATE for
    // each acknowledgement due immediately
    DWORD ack_owed;
    // when tcp_timer acts, or 0
    DWORD connect_tick; // it ends an attempt to connect
    DWORD rexmit_tick; // it sends the first segment again, or a probe
    DWORD close_tick; // it ends a graceful close
    // the sequence numbers it sends, by RFC 793
    DWORD seq_iss; // the first
    DWORD seq_send_una; // the first not acknowledged
    DWORD seq_send_next; // the first not sent
    DWORD seq_send_end; // the first not queued
    // sequence and acknowledgement numbers from the last window update. the
    // advertised window spans send_window bytes starting at window_update_ack
    DWORD window_update_seq;
    DWORD window_update_ack;
    UINT send_window;
    UINT congestion_window; // the most in flight, up to TCP_WINDOW_MAX
    UINT slow_start_threshold;
    UINT send_mss; // the most data in a segment to the peer
    DWORD seq_irs; // the peer's first sequence number
    DWORD seq_recv_next; // the next number expected of the peer
    UINT recv_window; // the bytes from there on that the peer may send
    UINT recv_mss; // the most data in a segment from the peer
    UINT window_update_min; // the window's end moves on by no less than this
    LONG srtt_x8; // the smoothed round trip in 1/8 ticks, 0 until measured
    LONG rttvar_x4; // its mean deviation in 1/4 ticks
    UINT rto; // the first wait before a resend. each one after doubles it
    DWORD rtt_seq; // the segment being timed
    DWORD rtt_tick; // when it was sent, or 0 for none

    // this listener's pending connections. each returns null past the end
    XnTcpSocket *pending_first()
    {
        LIST_ENTRY *entry = pending.Flink;
        return entry != &pending
                   ? CONTAINING_RECORD(entry, XnTcpSocket, pending)
                   : 0;
    }
    XnTcpSocket *pending_last()
    {
        LIST_ENTRY *entry = pending.Blink;
        return entry != &pending
                   ? CONTAINING_RECORD(entry, XnTcpSocket, pending)
                   : 0;
    }
    XnTcpSocket *pending_next(XnTcpSocket *tcp)
    {
        LIST_ENTRY *entry = tcp->pending.Flink;
        return entry != &pending
                   ? CONTAINING_RECORD(entry, XnTcpSocket, pending)
                   : 0;
    }
    // the segments on send_packets. each returns null past the list's end
    XnTcpSegment *seg_first()
    {
        LIST_ENTRY *entry = send_packets.Flink;
        return entry != &send_packets
                   ? CONTAINING_RECORD(entry, XnTcpSegment, link)
                   : 0;
    }
    XnTcpSegment *seg_next(XnTcpSegment *seg)
    {
        LIST_ENTRY *entry = seg->link.Flink;
        return entry != &send_packets
                   ? CONTAINING_RECORD(entry, XnTcpSegment, link)
                   : 0;
    }
    // return the piece of received after prev, or before next, or null past the
    // list's end. a null argument gives the list's first or last piece
    __forceinline XnTcpRecvBuffer *recv_next(XnTcpRecvBuffer *prev)
    {
        LIST_ENTRY *entry = prev == 0 ? received.Flink : prev->link.Flink;
        return entry != &received
                   ? CONTAINING_RECORD(entry, XnTcpRecvBuffer, link)
                   : 0;
    }
    __forceinline XnTcpRecvBuffer *recv_prev(XnTcpRecvBuffer *next)
    {
        LIST_ENTRY *entry = next == 0 ? received.Blink : next->link.Blink;
        return entry != &received
                   ? CONTAINING_RECORD(entry, XnTcpRecvBuffer, link)
                   : 0;
    }
    // the bytes that the peer's window and the congestion window still let out.
    // it is negative where more has gone than they now allow
    __forceinline LONG send_window_left()
    {
        DWORD seq_end = send_window + window_update_ack;
        DWORD seq_congestion = congestion_window + seq_send_una;
        if (SEQ_GT(seq_end, seq_congestion)) {
            seq_end = seq_congestion;
        }
        return seq_end - seq_send_next;
    }

    void pending_remove(XnTcpSocket *tcp); // tcp's listener becomes null
    // put buffer on received behind after, or first for a null after
    void recv_insert_after(XnTcpRecvBuffer *buffer, XnTcpRecvBuffer *after);
    // put tcp last on this listener's pending list, with the listener's port,
    // timeouts, buffer sizes, linger and options
    void pending_insert(XnTcpSocket *tcp);
    // return the first whose connection has come up, or null
    XnTcpSocket *pending_first_ready();
};

// queued datagram with the payload immediately after the record. a VDP payload
// starts with a two-byte data length, followed by game data and then voice data
struct XnUdpRecvBuffer {
    LIST_ENTRY link;
    UINT size; // the bytes that follow
    XnIpAddr from_addr;
    WORD from_port; // network order
    WORD pad_12;
};

// select's record of one handle in one of its sets
struct XnSelectEntry {
    SOCKET s;
    fd_set *set; // the one s is in
    DWORD events; // the SOCK_EVENT_ bits that set asks for
    // held once for all the socket's records, or null if it can't be
    XnSocket *sock;
    // on a socket's first record, what all of them ask for. on the others, 0
    DWORD events_all;
};

// return the bytes in all of count buffers
DWORD xnet_buffers_length(const WSABUF *buffers, DWORD count);
// copy size bytes of the buffers' data to target, from offset bytes into it. it
// copies fewer where the data ends first
void xnet_buffers_copy(const WSABUF *buffers, DWORD count, DWORD offset,
                       BYTE *target, DWORD size);
// hold s's socket for a title's call. the caller lets go by storing
// SOCK_SIGNATURE_OK in its signature. when it can't be held, it returns null
// and sets the thread's last error. that is WSAEINPROGRESS while another call
// holds it, or else WSAENOTSOCK. any s but 0 and INVALID_SOCKET is read as an
// address, with no check
XnSocket *xnet_socket_hold(SOCKET s);

#endif
