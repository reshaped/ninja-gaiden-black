// A console whose network does not start. The ranking screen asks for it, takes
// the refusal and lists no account. A restart ends the online session whether
// or not there was one, and the SDK answers each of those calls before a start.
// Opening a socket and logging on still stop the run.
#include <xtl.h>
#include <winsockx.h>
#include <xonline.h>
#include "xnet/xnet.h"
#include "network_device.h"

namespace
{
unsigned calls;
}

unsigned ngb::take_network_calls()
{
    const auto taken = calls;
    calls = 0;
    return taken;
}

// The library answers this when it has no memory for the network.
INT XNetStartup(const XNetStartupParams *)
{
    return WSAENOBUFS;
}

DWORD XNetGetEthernetLinkStatus()
{
    return 0;
}

INT shutdown(SOCKET, INT)
{
    ++calls;
    return SOCKET_ERROR;
}

INT closesocket(SOCKET)
{
    ++calls;
    return SOCKET_ERROR;
}

HRESULT XOnlineCleanup()
{
    ++calls;
    return XONLINE_E_NOT_INITIALIZED;
}

INT WSACleanup()
{
    ++calls;
    return SOCKET_ERROR;
}

INT XNetCleanup()
{
    ++calls;
    return WSANOTINITIALISED;
}
