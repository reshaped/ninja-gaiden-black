// the addressing, which gets the console its IP address: from static settings,
// from DHCP, from PPP in a PPPoE session or by AutoIP. its messages are here
// too
#ifndef XNET_ADDRESSING_ADDRESSING_H
#define XNET_ADDRESSING_ADDRESSING_H
#include <windef.h>

#include "xnet/addr.h"

struct XnPppoeAcInfo;
struct XnSettings;

// xnet_settings_apply's flags. each sets the ADDRESSING_ flag of the same
// value. without XN_APPLY_EXPLICIT the other two do nothing.
// XN_APPLY_PPPOE_SCAN also needs XN_SETTINGS_PPPOE in the settings
#define XN_APPLY_EXPLICIT 0x1
#define XN_APPLY_ICMP_ECHO 0x2
#define XN_APPLY_PPPOE_SCAN 0x4

// the network's status. addresses are in network order, and a list of them ends
// at its first 0
#pragma pack(push, 2)
struct XnNetworkStatus {
    DWORD flags; // XN_STATUS_ flags
    DWORD addr;
    DWORD mask;
    DWORD gateways[4];
    DWORD dns[4];
    // the access concentrators a PPPoE scan has found so far, or 0 and null
    // without a scan. the next xnet_settings_apply with settings frees them,
    // and so does the stack's end
    DWORD pppoe_ac_count;
    const XnPppoeAcInfo *pppoe_acs;
    // TRUE when the gateway of a confirmed DHCP lease should be asked to map
    // the secure port, the console's UDP port for secure packets. the gateway
    // is new, or its mapping was saved before the addressing began
    BOOL nat_port_unconfirmed;
    WORD nat_port; // the port to ask for, in host order, or 0
};
#pragma pack(pop)

// XnNetworkStatus's flags, which XnStack keeps in network_status. what a bit
// from 0x100 to 0x20000000 means can differ between a static address, DHCP and
// PPPoE. addressing.cpp names the bits missing here, which are for
// troubleshooting

#define XN_STATUS_DONE 0x1 // the console has its address, or has given up
// XN_STATUS_PPPOE and XN_STATUS_STATIC say how the console gets its address.
// neither is set for DHCP or AutoIP, or with XN_STATUS_NO_LINK
#define XN_STATUS_PPPOE 0x2
#define XN_STATUS_STATIC 0x4
#define XN_STATUS_STATIC_DNS 0x8 // the settings give the DNS servers
#define XN_STATUS_NO_LINK 0x10 // the Ethernet link was down at the start
#define XN_STATUS_ENET_ADDR 0x20 // the settings give the station address
// for DHCP: no server answered, so the console took the saved lease
#define XN_STATUS_LEASE_UNCONFIRMED 0x800
// for PPPoE: the last phase PPP entered. each phase clears the bits from 0x4000
// to 0x8000000
#define XN_STATUS_PPP_PHASE_MASK 0x3000
#define XN_STATUS_PPP_LCP 0x1000
#define XN_STATUS_PPP_AUTH 0x2000
#define XN_STATUS_PPP_IPCP 0x3000 // it stays once PPP is up
// the authentication the peer asked for. in any phase but XN_STATUS_PPP_AUTH
// these bits mean something else
#define XN_STATUS_PPP_PAP 0x4000
#define XN_STATUS_PPP_CHAP 0x8000
// a setting was refused, or the link or an exchange failed, before the console
// held an address
#define XN_STATUS_TROUBLESHOOT 0x80000000

// the addressing's states, XnStack's addressing_state. each way to an address
// has a run of them, whose first state only starts the timer. the console holds
// its address in the _DONE states, in ADDRESSING_PPP_UP and from
// ADDRESSING_DHCP_BOUND to ADDRESSING_DHCP_REBINDING. a run that fails goes to
// ADDRESSING_NONE, but DHCP's goes to AutoIP under
// XNET_STARTUP_AUTOIP_AFTER_DHCP. a PPPoE scan takes no address, and always
// ends in ADDRESSING_NONE

#define ADDRESSING_NONE 0x00

#define ADDRESSING_STATIC 0x01
#define ADDRESSING_STATIC_PROBE 0x02 // ARP checks that the address is free
#define ADDRESSING_STATIC_PROBE_GATEWAY 0x03 // ARP looks for the gateway
#define ADDRESSING_STATIC_INFORM 0x04 // DHCPINFORM asks for DNS servers
#define ADDRESSING_STATIC_DONE 0x05

// RFC 2131's client, with ARP's checks that an address is free
#define ADDRESSING_DHCP 0x06
#define ADDRESSING_DHCP_PROBE_LEASE 0x07 // ARP checks the saved address
#define ADDRESSING_DHCP_INIT_REBOOT 0x08 // DHCPREQUEST asks for it again
#define ADDRESSING_DHCP_DISCOVER 0x09
#define ADDRESSING_DHCP_REQUEST 0x0a
#define ADDRESSING_DHCP_PROBE_ACK 0x0b // ARP checks the DHCPACK's address
#define ADDRESSING_DHCP_BOUND 0x0c
#define ADDRESSING_DHCP_RENEWING 0x0d
#define ADDRESSING_DHCP_REBINDING 0x0e
#define ADDRESSING_DHCP_DECLINE 0x0f // another station has that address

#define ADDRESSING_PPPOE 0x10
#define ADDRESSING_PPPOE_PADI 0x11 // find an access concentrator
#define ADDRESSING_PPPOE_PADR 0x12 // request a session from the concentrator
#define ADDRESSING_PPP_LCP 0x13
#define ADDRESSING_PPP_AUTH 0x14
#define ADDRESSING_PPP_IPCP 0x15
#define ADDRESSING_PPP_UP 0x16

// AutoIP, which picks a link-local address, 169.254.x.y
#define ADDRESSING_AUTOIP 0x17
#define ADDRESSING_AUTOIP_PROBE 0x18 // ARP checks that the address is free
#define ADDRESSING_AUTOIP_ANNOUNCE 0x19
// the address is taken. after a wait AutoIP picks another, or gives up
#define ADDRESSING_AUTOIP_WAIT 0x1a
#define ADDRESSING_AUTOIP_DONE 0x1b

// the addressing's flags, XnStack's addressing_flags

// the settings' saved lease, nat_gateway and nat_port are ignored. ARP checks a
// static address before it is used, and checks an address from DHCP with more
// probes
#define ADDRESSING_EXPLICIT 0x1
#define ADDRESSING_ICMP_ECHO 0x2 // ICMP's echo requests are answered
// PPPoE's discovery records each access concentrator that offers, and asks none
// for a session
#define ADDRESSING_PPPOE_SCAN 0x4
#define ADDRESSING_UNSAVED 0x8 // the lease or PPPoE session is not saved
#define ADDRESSING_SAVED_LEASE 0x10 // the lease is the settings'
#define ADDRESSING_STATIC_DNS 0x40 // the DNS servers are the settings'
// PPPoE's frames take 3Com's Ethernet types. nothing sets this flag
#define ADDRESSING_PPPOE_3COM 0x80
// nat_port was set since the addressing began, and not by the settings
#define ADDRESSING_NAT_PORT_SET 0x100

// a DHCP message, in BOOTP's layout
struct XnDhcpMsg {
    BYTE op; // BOOTP_REQUEST or BOOTP_REPLY
    BYTE htype; // BOOTP_HTYPE_ETHERNET
    BYTE hlen;
    BYTE hops;
    DWORD xid;
    WORD secs;
    WORD flags;
    XnIpAddr ciaddr; // the client's own, or 0 while it has none
    XnIpAddr yiaddr; // the address the server gives
    XnIpAddr siaddr;
    XnIpAddr giaddr;
    BYTE chaddr[16];
    BYTE sname[64];
    BYTE file[128];
    DWORD cookie; // DHCP_COOKIE
    // a message received may end before this array does, or run on past it
    BYTE options[252];

    // find option opt. size includes the fixed fields before options. the
    // payload must contain one unit of unit_size bytes or, if multiple is TRUE,
    // one or more complete units. on success return TRUE and set *data and the
    // optional byte count *data_size. leave both outputs unchanged on failure
    BOOL find_option(UINT size, BYTE opt, UINT unit_size, BOOL multiple,
                     const BYTE **data, UINT *data_size) const;
};

#define BOOTP_REQUEST 1
#define BOOTP_REPLY 2
#define BOOTP_HTYPE_ETHERNET 1
#define DHCP_COOKIE 0x63538263 // network order
#define DHCP_CLIENT_PORT 0x4400 // 68, in network order
#define DHCP_SERVER_PORT 0x4300 // 67, in network order

// the options the stack uses, by RFC 2132's codes
#define DHCP_OPT_PAD 0
#define DHCP_OPT_SUBNET_MASK 1
#define DHCP_OPT_ROUTER 3
#define DHCP_OPT_DNS 6
#define DHCP_OPT_HOST_NAME 12
#define DHCP_OPT_REQUESTED_ADDRESS 50
#define DHCP_OPT_LEASE_TIME 51
#define DHCP_OPT_OVERLOAD 52
#define DHCP_OPT_MESSAGE_TYPE 53
#define DHCP_OPT_SERVER_ID 54
#define DHCP_OPT_PARAMETER_LIST 55
#define DHCP_OPT_VENDOR_CLASS 60
#define DHCP_OPT_CLIENT_ID 61
#define DHCP_OPT_END 0xff
// DHCP_OPT_OVERLOAD's bits, for the fields that hold more options
#define DHCP_OVERLOAD_FILE 1
#define DHCP_OVERLOAD_SNAME 2

// DHCP_OPT_MESSAGE_TYPE's values
#define DHCP_DISCOVER 1
#define DHCP_OFFER 2
#define DHCP_REQUEST 3
#define DHCP_DECLINE 4
#define DHCP_ACK 5
#define DHCP_NAK 6
#define DHCP_INFORM 8

// a tag of PPPoE's discovery frames. the tags lie one after another to the
// frame's end. type and length are in network order
#pragma pack(push, 1)
struct XnPppoeTag {
    WORD type; // a PPPOE_TAG_, or 0 to end the tags before the frame ends
    WORD length; // the bytes in data
    BYTE data[1];
};
#pragma pack(pop)

// RFC 2516's tags, in network order
#define PPPOE_TAG_SERVICE_NAME 0x0101
#define PPPOE_TAG_AC_NAME 0x0201
#define PPPOE_TAG_HOST_UNIQ 0x0301
#define PPPOE_TAG_AC_COOKIE 0x0401
#define PPPOE_TAG_RELAY_SESSION_ID 0x1001

// an access concentrator a PPPoE scan found. each name is cut to its first 39
// bytes, with a 0 after them
struct XnPppoeAcInfo {
    char name[40];
    DWORD service_count;
    char *services[8]; // the first service_count of service_names
    char service_names[8][40];
};

// what PPPoE's discovery keeps in the stack's pool. a scan keeps the access
// concentrators it finds. otherwise it keeps an offer's tags, for the PADR to
// send back
struct XnPppoeDiscovery {
    union {
        DWORD size; // the bytes of tags in data
        DWORD ac_count; // the records in data, under ADDRESSING_PPPOE_SCAN
    };
    // size bytes of tags, or ac_count of XnPppoeAcInfo
    char data[1];
};

// LCP's and IPCP's messages, by RFC 1661's codes
#define PPP_CODE_CONFIGURE_REQUEST 1
#define PPP_CODE_CONFIGURE_ACK 2
#define PPP_CODE_CONFIGURE_NAK 3
#define PPP_CODE_CONFIGURE_REJECT 4
#define PPP_CODE_TERMINATE_REQUEST 5
#define PPP_CODE_TERMINATE_ACK 6
#define PPP_CODE_CODE_REJECT 7
#define PPP_CODE_PROTOCOL_REJECT 8
#define PPP_CODE_ECHO_REQUEST 9
#define PPP_CODE_ECHO_REPLY 10
#define PPP_CODE_DISCARD_REQUEST 11
// PAP's and CHAP's messages, by RFC 1334's codes
#define PAP_CODE_REQUEST 1
#define PAP_CODE_ACK 2
#define PAP_CODE_NAK 3
#define CHAP_CODE_CHALLENGE 1
#define CHAP_CODE_RESPONSE 2
#define CHAP_CODE_SUCCESS 3
#define CHAP_CODE_FAILURE 4

// configure message options the stack uses. LCP option codes come from RFC
// 1661, IPCP_OPT_ADDRESS from RFC 1332 and the DNS server codes from RFC 1877
#define LCP_OPT_MRU 1
#define LCP_OPT_AUTH 3
#define LCP_OPT_MAGIC 5
#define IPCP_OPT_ADDRESS 3
#define IPCP_OPT_DNS1 0x81
#define IPCP_OPT_DNS2 0x83

// XnStack::ppp_option_take's answers
#define PPP_OPTION_MALFORMED 0
#define PPP_OPTION_REJECT 1
#define PPP_OPTION_NAK 2
#define PPP_OPTION_ACCEPT 3

// RFC 1661's states of a negotiation, for XnStack's lcp_state and ipcp_state
#define PPP_STATE_CLOSED 0
#define PPP_STATE_REQ_SENT 1
#define PPP_STATE_ACK_RCVD 2
#define PPP_STATE_ACK_SENT 3
#define PPP_STATE_OPENED 4

// XnStack's ppp_flags. a PPPF_NO_ flag leaves its option out of the stack's
// configure requests. it is set once the peer rejects the option, or asks for a
// value the stack can't take
#define PPPF_NO_MAGIC 0x1
#define PPPF_NO_MRU 0x2
#define PPPF_AUTH_PAP 0x4 // the peer asked for PAP
#define PPPF_AUTH_CHAP 0x8 // the peer asked for CHAP
#define PPPF_NO_ADDRESS 0x10
// under ADDRESSING_STATIC_DNS the stack sets these itself as IPCP begins
#define PPPF_NO_DNS1 0x20
#define PPPF_NO_DNS2 0x40

// the authentication PPP settled on, XnStack's ppp_auth
#define PPP_AUTH_UNDECIDED 0 // LCP is not opened yet
#define PPP_AUTH_PAP 1
#define PPP_AUTH_CHAP 2
#define PPP_AUTH_NONE 3 // the peer asked for none

extern "C" {

// each returns 0, or WSANOTINITIALISED while there is no stack, except where
// one says otherwise

// start the addressing over with settings and XN_APPLY_ flags. the console
// loses its address, and every association and TCP connection but the system
// link's. null settings do nothing but clear ADDRESSING_ICMP_ECHO. it returns
// WSAENOBUFS when a PPPoE scan has no room for its records, and leaves the
// console with no address
INT __stdcall xnet_settings_apply(const XnSettings *settings, DWORD flags);
INT __stdcall xnet_get_network_status(XnNetworkStatus *status);
}

#endif
