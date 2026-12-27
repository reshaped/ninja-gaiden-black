// Winsock over XNet. failures return SOCKET_ERROR, INVALID_SOCKET or FALSE.
// call WSAGetLastError for the cause. concurrent operations on a busy socket
// fail with WSAEINPROGRESS
#ifndef WINSOCKX_H
#define WINSOCKX_H
#include <windef.h>
#include <winnt.h>
#include <winbase.h>

typedef UINT SOCKET;
#define INVALID_SOCKET ((SOCKET)~0)
#define SOCKET_ERROR (-1)

typedef HANDLE WSAEVENT;

#define AF_INET 2

#define SOCK_STREAM 1
#define SOCK_DGRAM 2

#define IPPROTO_TCP 6
#define IPPROTO_UDP 17
// the Xbox's voice protocol, over UDP. a datagram begins with the 16-bit length
// of the game's data, which is encrypted. voice follows it, unencrypted. a
// length past the datagram's end fails the send with WSAEMSGSIZE
#define IPPROTO_VDP 254

// for setsockopt
#define SOL_SOCKET 0xffff
#define TCP_NODELAY 0x0001
#define SO_REUSEADDR 0x0004
#define SO_BROADCAST 0x0020
#define SO_LINGER 0x0080
#define SO_DONTLINGER ((INT)(~SO_LINGER))
#define SO_EXCLUSIVEADDRUSE ((INT)(~SO_REUSEADDR))
#define SO_SNDBUF 0x1001
#define SO_RCVBUF 0x1002
#define SO_SNDTIMEO 0x1005
#define SO_RCVTIMEO 0x1006

// for ioctlsocket's cmd
#define FIONBIO 0x8004667eL // nonzero *argp enables nonblocking mode
// set *argp to the bytes that a stream holds, or to the size of the first
// datagram. an empty datagram gives 1
#define FIONREAD 0x4004667fL

#define WINSOCK_VERSION MAKEWORD(2, 2)

// what WSARecv sets *lpFlags to for a datagram longer than the buffer
#define MSG_PARTIAL 0x8000

// for shutdown's how
#define SD_RECEIVE 0
#define SD_SEND 1
#define SD_BOTH 2

// for WSAGetLastError
#define WSA_IO_INCOMPLETE 996L
#define WSA_IO_PENDING 997L
#define WSAEACCES 10013L
#define WSAEFAULT 10014L
#define WSAEINVAL 10022L
#define WSAEWOULDBLOCK 10035L
#define WSAEINPROGRESS 10036L
#define WSAEALREADY 10037L
#define WSAENOTSOCK 10038L
#define WSAEMSGSIZE 10040L
#define WSAENOPROTOOPT 10042L
#define WSAEPROTONOSUPPORT 10043L
#define WSAESOCKTNOSUPPORT 10044L
#define WSAEAFNOSUPPORT 10047L
#define WSAEADDRINUSE 10048L
#define WSAEADDRNOTAVAIL 10049L
#define WSAECONNABORTED 10053L
#define WSAECONNRESET 10054L
#define WSAENOBUFS 10055L
#define WSAEISCONN 10056L
#define WSAENOTCONN 10057L
#define WSAESHUTDOWN 10058L
#define WSAETIMEDOUT 10060L
#define WSAECONNREFUSED 10061L
#define WSAEHOSTUNREACH 10065L
#define WSANOTINITIALISED 10093L
#define WSAENOMORE 10102L
#define WSAECANCELLED 10103L
#define WSASYSCALLFAILURE 10107L
#define WSAHOST_NOT_FOUND 11001

typedef struct IN_ADDR { // in network order
    union {
        struct {
            BYTE s_b1, s_b2, s_b3, s_b4;
        } S_un_b;
        struct {
            WORD s_w1, s_w2;
        } S_un_w;
        DWORD S_addr;
    } S_un;
} IN_ADDR;
#define s_addr S_un.S_addr

#define INADDR_ANY 0 // the only address accepted by bind
#define INADDR_NONE 0xffffffff

struct sockaddr;

struct sockaddr_in {
    short sin_family;
    WORD sin_port; // in network order
    IN_ADDR sin_addr;
    char sin_zero[8];
};

#define FD_SETSIZE 64
typedef struct fd_set {
    UINT fd_count;
    SOCKET fd_array[FD_SETSIZE];
} fd_set;

#if !defined(NGB_ARM64) || !defined(_STRUCT_TIMEVAL)
struct timeval {
    long tv_sec;
    long tv_usec;
};
#endif

// with SO_LINGER enabled by l_onoff, a closed stream has l_linger seconds to
// finish in the background. zero l_linger drops it immediately
struct linger {
    WORD l_onoff;
    WORD l_linger;
};

typedef struct WSABUF {
    DWORD len;
    char *buf;
} WSABUF;

// hEvent is the caller's, and must not be null. XNet keeps its own state in the
// rest until WSAGetOverlappedResult
#define WSAOVERLAPPED OVERLAPPED

#define WSADESCRIPTION_LEN 256
#define WSASYS_STATUS_LEN 128

// macOS has calls of these names too, and its linker would bind them unasked
#ifdef NGB_ARM64
#define XNET_CALL(name) __asm("_ngb_xnet_" #name)
#else
#define XNET_CALL(name)
#endif

typedef struct WSADATA {
    WORD wVersion;
    WORD wHighVersion;
    char szDescription[WSADESCRIPTION_LEN + 1];
    char szSystemStatus[WSASYS_STATUS_LEN + 1];
    unsigned short iMaxSockets;
    unsigned short iMaxUdpDg;
    char *lpVendorInfo;
} WSADATA;

#ifdef __cplusplus
extern "C" {
#endif

// start Winsock. WSACleanup ends it. it returns 0, or SOCKET_ERROR
INT __stdcall WSAStartup(WORD wVersionRequested, WSADATA *lpWSAData);
// end one WSAStartup. the last closes every socket
INT __stdcall WSACleanup(void);
INT __stdcall WSAGetLastError(void);

// af must be AF_INET or zero. if type or protocol is zero, infer it from the
// other value. if no socket is free, drop a closing stream or fail with
// WSAENOBUFS
SOCKET __stdcall socket(INT af, INT type, INT protocol) XNET_CALL(socket);
// close s. a stream goes on in the background until its close is done
INT __stdcall closesocket(SOCKET s);
// a stream must be connected
INT __stdcall shutdown(SOCKET s, INT how) XNET_CALL(shutdown);
// an unknown cmd fails with WSAENOPROTOOPT
INT __stdcall ioctlsocket(SOCKET s, LONG cmd, DWORD *argp);
// optval holds a DWORD, a byte if optlen is below four, or a linger structure.
// XNet caps buffer sizes in bytes. timeouts are in milliseconds with zero for
// no timeout. a timeout of 0x80000000 or more, including INFINITE, ends the
// wait immediately
INT __stdcall setsockopt(SOCKET s, INT level, INT optname, const char *optval,
                         INT optlen) XNET_CALL(setsockopt);
// sin_addr must be INADDR_ANY. a sin_port of 0 takes the next free one from
// 1024 to 1255
INT __stdcall bind(SOCKET s, const struct sockaddr *name, INT namelen)
    XNET_CALL(bind);
// connect a stream, or set where a datagram socket sends to and receives from.
// a stream that doesn't block fails with WSAEWOULDBLOCK, and select gives the
// outcome. a stream that couldn't connect can try another peer, but a second
// try at the same one fails with WSAEADDRINUSE
INT __stdcall connect(SOCKET s, const struct sockaddr *name, INT namelen)
    XNET_CALL(connect);
// wait for ready sockets and remove the others from each set. return the ready
// count or zero on timeout. a null timeout waits indefinitely. failed connects
// appear in both writefds and exceptfds. a reset on a connected stream
// monitored only in exceptfds can wake the wait with zero ready sockets. nfds
// is ignored
INT __stdcall select(INT nfds, fd_set *readfds, fd_set *writefds,
                     fd_set *exceptfds, const struct timeval *timeout)
    XNET_CALL(select);
// give what a call moved. a call still pending fails with WSA_IO_INCOMPLETE,
// unless fWait
BOOL __stdcall WSAGetOverlappedResult(SOCKET s, WSAOVERLAPPED *lpOverlapped,
                                      DWORD *lpcbTransfer, BOOL fWait,
                                      DWORD *lpdwFlags);
// end what is pending on s, with WSAECANCELLED
INT __stdcall WSACancelOverlappedIO(SOCKET s);
// receive into the first buffer only. with lpOverlapped, WSA_IO_PENDING means
// the receive is still in progress. an oversized datagram fills the first
// buffer and returns WSAEMSGSIZE. lpCompletionRoutine is ignored
INT __stdcall WSARecv(SOCKET s, WSABUF *lpBuffers, DWORD dwBufferCount,
                      DWORD *lpNumberOfBytesRecvd, DWORD *lpFlags,
                      WSAOVERLAPPED *lpOverlapped, void *lpCompletionRoutine);
// a stream may take fewer bytes than the buffers hold, and *lpNumberOfBytesSent
// says how many
INT __stdcall WSASend(SOCKET s, WSABUF *lpBuffers, DWORD dwBufferCount,
                      DWORD *lpNumberOfBytesSent, DWORD dwFlags,
                      WSAOVERLAPPED *lpOverlapped, void *lpCompletionRoutine);
// send a datagram to lpTo, binding s first if needed. streams ignore lpTo.
// broadcasts require SO_BROADCAST
INT __stdcall WSASendTo(SOCKET s, WSABUF *lpBuffers, DWORD dwBufferCount,
                        DWORD *lpNumberOfBytesSent, DWORD dwFlags,
                        const struct sockaddr *lpTo, INT iTolen,
                        WSAOVERLAPPED *lpOverlapped, void *lpCompletionRoutine);

// parse cp as an address in network byte order. return INADDR_NONE for invalid
// text or zero for an empty string
DWORD __stdcall inet_addr(const char *cp);
#ifndef htons
unsigned short __stdcall htons(unsigned short hostshort);
#endif

#ifdef __cplusplus
}
#endif

#endif
