// XNet and Winsock calls dispatch to stack methods that check for a null this
// pointer. startup and cleanup are the exceptions

#include <winbase.h>
#include <windef.h>
#include <winsockx.h>
#include <xboxkrnl.h>
#include "xnet/section.h"
#include "xnet/addressing/addressing.h"
#include "xnet/config.h"
#include "xnet/sock/socket.h"
#include "xnet/stack.h"
#include "xnet/time.h"
#include "xnet/xnet.h"

LONG xnet_start_lock; // 1 while a start or a cleanup runs

INT XnStack::api_random(BYTE *data, UINT size)
{
    if (this == 0) {
        return WSANOTINITIALISED;
    }
    random_bytes(data, size);
    return 0;
}

DWORD XnStack::api_get_title_xnaddr(XNADDR *xnaddr)
{
    if (this == 0) {
        return XNET_GET_XNADDR_NONE;
    }
    return title_xnaddr_get(xnaddr);
}

INT XnStack::api_dns_release(XNDNS *result)
{
    if (this == 0) {
        return WSANOTINITIALISED;
    }
    return dns_release(result);
}

INT XnStack::api_settings_apply(const XnSettings *settings, DWORD flags)
{
    if (this == 0) {
        return WSANOTINITIALISED;
    }
    return settings_apply(settings, flags);
}

INT XnStack::api_get_network_status(XnNetworkStatus *status)
{
    if (this == 0) {
        return WSANOTINITIALISED;
    }
    return network_status_get(status);
}

INT __stdcall xnet_settings_apply(const XnSettings *settings, DWORD flags)
{
    return xnet_stack->api_settings_apply(settings, flags);
}

INT __stdcall xnet_get_network_status(XnNetworkStatus *status)
{
    return xnet_stack->api_get_network_status(status);
}

INT __stdcall XNetRandom(BYTE *pb, UINT cb)
{
    return xnet_stack->api_random(pb, cb);
}

INT __stdcall XNetDnsLookup(const char *pszHost, WSAEVENT hEvent,
                            XNDNS **ppxndns)
{
    return xnet_stack->api_dns_lookup(pszHost, hEvent, ppxndns);
}

INT __stdcall XNetDnsRelease(XNDNS *pxndns)
{
    return xnet_stack->api_dns_release(pxndns);
}

DWORD __stdcall XNetGetTitleXnAddr(XNADDR *pxna)
{
    return xnet_stack->api_get_title_xnaddr(pxna);
}

SOCKET __stdcall socket(INT af, INT type, INT protocol)
{
    return xnet_stack->winsock_socket(af, type, protocol);
}

INT __stdcall closesocket(SOCKET s)
{
    return xnet_stack->winsock_closesocket(s);
}

INT __stdcall shutdown(SOCKET s, INT how)
{
    return xnet_stack->winsock_shutdown(s, how);
}

INT __stdcall ioctlsocket(SOCKET s, LONG cmd, DWORD *argp)
{
    return xnet_stack->winsock_ioctlsocket(s, cmd, argp);
}

INT __stdcall setsockopt(SOCKET s, INT level, INT optname, const char *optval,
                         INT optlen)
{
    return xnet_stack->winsock_setsockopt(s, level, optname, optval, optlen);
}

INT __stdcall bind(SOCKET s, const struct sockaddr *name, INT namelen)
{
    return xnet_stack->winsock_bind(s, name, namelen);
}

INT __stdcall connect(SOCKET s, const struct sockaddr *name, INT namelen)
{
    return xnet_stack->winsock_connect(s, name, namelen);
}

INT __stdcall select(INT nfds, fd_set *readfds, fd_set *writefds,
                     fd_set *exceptfds, const struct timeval *timeout)
{
    return xnet_stack->winsock_select(nfds, readfds, writefds, exceptfds,
                                      timeout);
}

BOOL __stdcall WSAGetOverlappedResult(SOCKET s, WSAOVERLAPPED *lpOverlapped,
                                      DWORD *lpcbTransfer, BOOL fWait,
                                      DWORD *lpdwFlags)
{
    return xnet_stack->winsock_get_overlapped_result(
        s, lpOverlapped, lpcbTransfer, fWait, lpdwFlags);
}

INT __stdcall WSACancelOverlappedIO(SOCKET s)
{
    return xnet_stack->winsock_cancel_overlapped_io(s);
}

INT __stdcall WSARecv(SOCKET s, WSABUF *lpBuffers, DWORD dwBufferCount,
                      DWORD *lpNumberOfBytesRecvd, DWORD *lpFlags,
                      WSAOVERLAPPED *lpOverlapped, void *lpCompletionRoutine)
{
    return xnet_stack->winsock_recv(s, lpBuffers, dwBufferCount,
                                    lpNumberOfBytesRecvd, lpFlags, lpOverlapped,
                                    lpCompletionRoutine);
}

INT __stdcall WSASend(SOCKET s, WSABUF *lpBuffers, DWORD dwBufferCount,
                      DWORD *lpNumberOfBytesSent, DWORD dwFlags,
                      WSAOVERLAPPED *lpOverlapped, void *lpCompletionRoutine)
{
    return xnet_stack->winsock_send(s, lpBuffers, dwBufferCount,
                                    lpNumberOfBytesSent, dwFlags, lpOverlapped,
                                    lpCompletionRoutine);
}

INT __stdcall WSASendTo(SOCKET s, WSABUF *lpBuffers, DWORD dwBufferCount,
                        DWORD *lpNumberOfBytesSent, DWORD dwFlags,
                        const struct sockaddr *lpTo, INT iTolen,
                        WSAOVERLAPPED *lpOverlapped, void *lpCompletionRoutine)
{
    return xnet_stack->winsock_send_to(
        s, lpBuffers, dwBufferCount, lpNumberOfBytesSent, dwFlags, lpTo, iTolen,
        lpOverlapped, lpCompletionRoutine);
}

INT __stdcall XNetServerToInAddr(const IN_ADDR ina, DWORD dwServiceId,
                                 IN_ADDR *pina)
{
    return xnet_stack->api_server_to_in_addr(ina, dwServiceId, pina);
}

#define WINSOCK_HIGH_VERSION 0x202 // 2.2, the major version low

// xnet_startup and xnet_cleanup serve XNet, or Winsock where winsock is set.
// each returns 0 or a Win32 error. for Winsock the error goes to
// WSAGetLastError, and each returns SOCKET_ERROR in its place

// make the stack at *stack_ptr where there is none. version_requested and
// wsa_data are Winsock's. a failure leaves *stack_ptr null. every caller
// passes 0 for unk_4, which nothing reads
extern "C" INT __stdcall xnet_startup(XnStack **stack_ptr, const void *unk_4,
                                      const XNetStartupParams *startup,
                                      BOOL winsock, WORD version_requested,
                                      WSADATA *wsa_data)
{
    while (InterlockedCompareExchange(&xnet_start_lock, 1, 0) != 0) {
        Sleep(0);
    }
    XnStack *stack = *stack_ptr;
    INT err = 0;
    if (stack == 0) {
        stack = new XnStack;
        *stack_ptr = stack;
        if (stack == 0) {
            err = RtlNtStatusToDosError(XN_E_NOBUFS);
            goto done;
        }
        XnInitParams init;
        init.startup = startup;
        init.unk_4 = unk_4;
        xnet_time_now(&init.time);
        stack->config_volume = xnet_config_open();
        XnSettings settings;
        xnet_settings_load(&settings);
        init.seed = settings.seed;
        NTSTATUS status = stack->sock_init(&init);
        if (!NT_SUCCESS(status)) {
            err = RtlNtStatusToDosError(status);
            if (err != 0) {
                goto fail;
            }
        }
        settings.seed = init.seed;
        xnet_settings_save(&settings);
        if (startup == 0 || !(startup->cfgFlags & XNET_STARTUP_SKIP_SETTINGS)) {
            err = stack->settings_apply(&settings, 0);
            if (err != 0) {
                goto fail;
            }
        }
        stack->nic_start();
    }
    if (winsock) {
        stack->wsa_startups++;
        wsa_data->wVersion = version_requested;
        wsa_data->wHighVersion = WINSOCK_HIGH_VERSION;
        wsa_data->lpVendorInfo = 0;
        wsa_data->iMaxSockets = 0;
        wsa_data->iMaxUdpDg = 0;
        wsa_data->szDescription[0] = 0;
        wsa_data->szSystemStatus[0] = 0;
    } else {
        stack->xnet_startups++;
    }
    goto done;
fail:
    xnet_config_close(stack->config_volume);
    stack->sock_term();
    // @bug memory: the stack is forgotten and never deleted, so each start
    // that fails once the stack is made keeps its block of the kernel's
    // pool
    *stack_ptr = 0;
done:
    xnet_start_lock = 0;
    if (err != 0 && winsock) {
        SetLastError(err);
        err = SOCKET_ERROR;
    }
    return err;
}

INT __stdcall XNetStartup(const XNetStartupParams *pxnsp)
{
    return xnet_startup(&xnet_stack, 0, pxnsp, FALSE, 0, 0);
}

INT __stdcall WSAStartup(WORD wVersionRequested, WSADATA *lpWSAData)
{
    return xnet_startup(&xnet_stack, 0, 0, TRUE, wVersionRequested, lpWSAData);
}

// undo one start. the last cleanup of Winsock closes every socket, and the last
// of all ends the stack and leaves *stack_ptr null
extern "C" INT __stdcall xnet_cleanup(XnStack **stack_ptr, BOOL winsock)
{
    INT err = 0;
    while (InterlockedCompareExchange(&xnet_start_lock, 1, 0) != 0) {
        Sleep(0);
    }
    XnStack *stack = *stack_ptr;
    if (stack == 0 || (winsock && !stack->wsa_startups) ||
        (!winsock && !stack->xnet_startups)) {
        err = WSANOTINITIALISED;
    } else {
        if (winsock) {
            if (--stack->wsa_startups == 0) {
                stack->sock_close_all();
            }
        } else {
            --stack->xnet_startups;
        }
        if (stack->wsa_startups + stack->xnet_startups == 0) {
            xnet_settings_save_lease(TRUE, TRUE);
            xnet_config_close(stack->config_volume);
            stack->sock_term();
            delete stack;
            *stack_ptr = 0;
        }
    }
    xnet_start_lock = 0;
    if (err != 0 && winsock) {
        SetLastError(err);
        err = SOCKET_ERROR;
    }
    return err;
}

INT __stdcall XNetCleanup(void)
{
    return xnet_cleanup(&xnet_stack, FALSE);
}

INT __stdcall WSACleanup(void)
{
    return xnet_cleanup(&xnet_stack, TRUE);
}
