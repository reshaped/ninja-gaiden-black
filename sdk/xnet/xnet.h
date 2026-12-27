// XNet types and entry points outside Winsock
#ifndef XNET_XNET_H
#define XNET_XNET_H
#include <windef.h>
#include <winsockx.h>

#ifdef __cplusplus
class __single_inheritance XnStack;
#else
typedef struct XnStack XnStack;
#endif

// a title's parameters for the stack. a byte of 0 takes the stack's default,
// and any other is held between the stack's least and most
typedef struct XNetStartupParams {
    // size of this record or of XnParams, which starts with this record. any
    // other size limits processing to XNET_STARTUP_SKIP_SETTINGS
    BYTE cfgSizeOfStruct;
    BYTE cfgFlags; // XNET_STARTUP_ flags
    BYTE cfgPrivatePoolSizeInPages;
    BYTE cfgEnetReceiveQueueLength;
    BYTE cfgIpFragMaxSimultaneous;
    BYTE cfgIpFragMaxPacketDiv256;
    BYTE cfgSockMaxSockets;
    BYTE cfgSockDefaultRecvBufsizeInK;
    BYTE cfgSockDefaultSendBufsizeInK;
    BYTE cfgKeyRegMax;
    BYTE cfgSecRegMax;
    BYTE cfgQosDataLimitDiv4;
} XNetStartupParams;

// in place of DHCP, take a link-local address at once
#define XNET_STARTUP_BYPASS_DHCP 0x02
// take a link-local address when DHCP gets no answer
#define XNET_STARTUP_AUTOIP_AFTER_DHCP 0x04
// start without applying the settings saved on the hard disk
#define XNET_STARTUP_SKIP_SETTINGS 0x80

// a console's address, as other consoles reach it. the Online fields are 0
// until it has logged on
typedef struct XNADDR {
    IN_ADDR ina;
    IN_ADDR inaOnline;
    WORD wPortOnline; // network order
    BYTE abEnet[6];
    BYTE abOnline[20];
} XNADDR;

// the id of a key a title registers. its first byte says whether the key's
// peers are on the system link or online
typedef struct XNKID {
    BYTE ab[8];
} XNKID;

#define XNET_XNKID_MASK 0xf0
#define XNET_XNKID_SYSTEM_LINK 0x00
#define XNET_XNKID_ONLINE_PEER 0x80
#define XNetXnKidIsSystemLink(pxnkid)                                          \
    (((pxnkid)->ab[0] & 0xe0) == XNET_XNKID_SYSTEM_LINK)
#define XNetXnKidIsOnlinePeer(pxnkid)                                          \
    (((pxnkid)->ab[0] & 0xe0) == XNET_XNKID_ONLINE_PEER)

#define XNET_BROADCAST_VERSION_OLDER 0x00000001
#define XNET_BROADCAST_VERSION_NEWER 0x00000002

// the key that goes with an XNKID
typedef struct XNKEY {
    BYTE ab[16];
} XNKEY;

// a DNS lookup's result, which the stack fills. it is final once iStatus is no
// longer WSAEINPROGRESS. it may never be final where the stack's pool has no
// room for a query
typedef struct XNDNS {
    int iStatus; // 0, WSAEINPROGRESS, WSAHOST_NOT_FOUND or WSAETIMEDOUT
    unsigned int cina; // address count in aina when iStatus is zero
    DWORD aina[8]; // network order
} XNDNS;

// what a QoS lookup reports of one target, in XNQOS
typedef struct XNQOSINFO {
    BYTE bFlags; // XNET_XNQOSINFO_ flags
    BYTE bReserved;
    WORD cProbesXmit;
    WORD cProbesRecv;
    WORD cbData;
    BYTE *pbData;
    WORD wRttMinInMsecs;
    WORD wRttMedInMsecs;
    DWORD dwUpBitsPerSec;
    DWORD dwDnBitsPerSec;
} XNQOSINFO;

#define XNET_XNQOSINFO_COMPLETE 0x01 // the results are final
#define XNET_XNQOSINFO_TARGET_CONTACTED 0x02 // its listener has replied
#define XNET_XNQOSINFO_TARGET_DISABLED 0x04 // its listener is not enabled
#define XNET_XNQOSINFO_DATA_RECEIVED 0x08 // pbData is the listener's data
// the results are from the pairs answered so far
#define XNET_XNQOSINFO_PARTIAL_COMPLETE 0x10

// a QoS lookup's results
typedef struct XNQOS {
    UINT cxnqos;
    UINT cxnqosPending; // number of targets still pending
    XNQOSINFO axnqosinfo[1]; // cxnqos of them
} XNQOS;

// XNetGetTitleXnAddr's answer. it is PENDING until the console has its address
// or has given up. then one of ETHERNET, STATIC, DHCP and PPPOE says how it got
// the address, and the flags after them say what came with it
#define XNET_GET_XNADDR_PENDING 0x0
#define XNET_GET_XNADDR_NONE 0x1 // there is no stack
#define XNET_GET_XNADDR_ETHERNET 0x2 // a link-local address, or no address
#define XNET_GET_XNADDR_STATIC 0x4
#define XNET_GET_XNADDR_DHCP 0x8
#define XNET_GET_XNADDR_PPPOE 0x10
#define XNET_GET_XNADDR_GATEWAY 0x20
#define XNET_GET_XNADDR_DNS 0x40
#define XNET_GET_XNADDR_ONLINE 0x80
// a setting was refused, or the link or an exchange failed
#define XNET_GET_XNADDR_TROUBLESHOOT 0x8000

#define XNET_ETHERNET_LINK_ACTIVE 0x01
#define XNET_ETHERNET_LINK_100MBPS 0x02
#define XNET_ETHERNET_LINK_10MBPS 0x04
#define XNET_ETHERNET_LINK_FULL_DUPLEX 0x08
#define XNET_ETHERNET_LINK_HALF_DUPLEX 0x10

#ifdef __cplusplus
extern "C" {
#endif

// the stack, or null while there is none
extern XnStack *xnet_stack;

// an INT is 0 for success, or a Win32 error. without a stack the calls below
// return WSANOTINITIALISED, except where one says otherwise

// start XNet, and make the stack where there is none. each start needs its own
// XNetCleanup. pxnsp may be null, and only the start that makes the stack reads
// it. a start that returns an error leaves no stack, and leaks the memory of
// the one it made. where there is no room for the tables of cfgKeyRegMax and
// cfgSecRegMax or the logon's challenge, it returns 0 all the same. the stack
// then divides by zero at its first tick
INT __stdcall XNetStartup(const XNetStartupParams *pxnsp);
// undo one XNetStartup. it returns WSANOTINITIALISED when none is left. the
// last cleanup of XNet and Winsock ends the stack. it saves a DHCP lease that
// is still held, and otherwise clears the saved lease. it always clears the
// saved PPPoE session
INT __stdcall XNetCleanup(void);
// fill pb with cb random bytes
INT __stdcall XNetRandom(BYTE *pb, UINT cb);
// start to look pszHost up. *ppxndns gets the result, which the stack fills and
// XNetDnsRelease frees. hEvent, which may be null, is set once the result is
// final. it returns WSAEFAULT for a host that is no name, WSASYSCALLFAILURE for
// an hEvent that is no event and WSAENOBUFS when the pool has no room
INT __stdcall XNetDnsLookup(const char *pszHost, WSAEVENT hEvent,
                            XNDNS **ppxndns);
// free a lookup's result, and end the lookup if it still runs. it returns
// WSAEINVAL for a pxndns that is no lookup's
INT __stdcall XNetDnsRelease(XNDNS *pxndns);
// fill *pxna with the console's address, and return XNET_GET_XNADDR_ flags.
// without a stack it returns XNET_GET_XNADDR_NONE, and leaves *pxna alone
DWORD __stdcall XNetGetTitleXnAddr(XNADDR *pxna);
// write to *pina the secure address for the dwServiceId server at ina, and make
// an association with that server if none exists. if the association has been
// reset, the function still returns 0, but nothing sent to the address goes
// out. returns WSAEINVAL if ina is the address of this console or is not that
// of a single host, or if XOnline has no key for the service. returns
// WSAENOMORE if no association is free
INT __stdcall XNetServerToInAddr(const IN_ADDR ina, DWORD dwServiceId,
                                 IN_ADDR *pina);
// return XNET_ETHERNET_LINK_ flags, or 0 for no link. it needs no stack
DWORD __stdcall XNetGetEthernetLinkStatus(void);

#ifdef __cplusplus
}
#endif

#endif
