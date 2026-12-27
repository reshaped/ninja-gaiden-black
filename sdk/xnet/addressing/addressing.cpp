// address configuration and message handling for DHCP, PPPoE discovery and PPP

#include <stddef.h>
#include <string.h>
#include <windef.h>
#include <winnls.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include "xnet/section.h"
#include "xnet/addr.h"
#include "xnet/addressing/addressing.h"
#include "xnet/base.h"
#include "xnet/config.h"
#include "xnet/ip/ip.h"
#include "xnet/ip/sec.h"
#include "xnet/md5.h"
#include "xnet/stack.h"
#include "xnet/timer.h"
#include "xnet/wire.h"
#include "xnet/xnet.h"

// additional network_status flags grouped by configuration method. a bit can
// have a different meaning in each group

// flags shared by all configuration methods
#define XN_STATUS_BAD_ENET_ADDR 0x40 // the settings' station address
#define XN_STATUS_BAD_STATIC_DNS 0x80 // one of the settings' DNS servers
// discovery or PPP request retries exhausted
#define XN_STATUS_NO_ANSWER 0x40000000

// static address flags
#define XN_STATUS_STATIC_BAD_ADDR 0x100
#define XN_STATUS_STATIC_BAD_MASK 0x200
// the gateway is 0 or refused, or lies outside the address's subnet
#define XN_STATUS_STATIC_BAD_GATEWAY 0x400
#define XN_STATUS_STATIC_ADDR_TAKEN 0x800 // by another station
#define XN_STATUS_STATIC_GATEWAY_SILENT 0x1000 // it never answered ARP

// DHCP flags. static configuration also uses the flags for DHCPINFORM and its
// reply
#define XN_STATUS_DHCP_BAD_HOST_NAME 0x100 // too long for host_name
// the current time falls outside the saved lease or fewer than
// dhcp_saved_lease_min_hours remain
#define XN_STATUS_DHCP_LEASE_EXPIRED 0x200
#define XN_STATUS_DHCP_LEASE_INVALID 0x400 // a field of it is refused
#define XN_STATUS_DHCP_DISCOVER_SENT 0x1000
#define XN_STATUS_DHCP_OFFER_RECEIVED 0x2000
#define XN_STATUS_DHCP_REQUEST_SENT 0x4000
#define XN_STATUS_DHCP_ACK_RECEIVED 0x8000
#define XN_STATUS_DHCP_INFORM_SENT 0x10000
#define XN_STATUS_DHCP_NAK_RECEIVED 0x20000
#define XN_STATUS_DHCP_DECLINE_SENT 0x40000
#define XN_STATUS_DHCP_BAD_REPLY 0x80000 // invalid op, htype, hlen or cookie
// missing or invalid reply field
#define XN_STATUS_DHCP_BAD_TYPE 0x100000
#define XN_STATUS_DHCP_BAD_SERVER 0x200000
#define XN_STATUS_DHCP_BAD_ADDR 0x400000
#define XN_STATUS_DHCP_BAD_LEASE_TIME 0x800000
#define XN_STATUS_DHCP_BAD_MASK 0x1000000
// unexpected message in the current state
#define XN_STATUS_DHCP_ACK_UNEXPECTED 0x2000000
#define XN_STATUS_DHCP_OFFER_UNEXPECTED 0x4000000
#define XN_STATUS_DHCP_NAK_UNEXPECTED 0x8000000
// renewal or rebind acknowledgment changed the address or subnet mask
#define XN_STATUS_DHCP_LEASE_CHANGED 0x10000000
#define XN_STATUS_DHCP_ADDR_TAKEN 0x20000000 // by another station

// PPPoE discovery flags
// configured string fills its field without a terminator
#define XN_STATUS_PPPOE_BAD_USER 0x100
#define XN_STATUS_PPPOE_BAD_PASSWORD 0x200
#define XN_STATUS_PPPOE_BAD_AC_NAME 0x400
#define XN_STATUS_PPPOE_BAD_SERVICE 0x800
// discovery frames
#define XN_STATUS_PPPOE_PADI_SENT 0x4000
#define XN_STATUS_PPPOE_PADO_RECEIVED 0x8000
#define XN_STATUS_PPPOE_PADR_SENT 0x10000
#define XN_STATUS_PPPOE_PADS_RECEIVED 0x20000
#define XN_STATUS_PPPOE_BAD_TAGS 0x40000
#define XN_STATUS_PPPOE_NO_HOST_UNIQ 0x80000
#define XN_STATUS_PPPOE_NO_AC_NAME 0x100000
// offer from a different access concentrator than the one configured
#define XN_STATUS_PPPOE_OTHER_AC 0x200000
// missing service or no match for the configured service
#define XN_STATUS_PPPOE_NO_SERVICE 0x400000
// PADO includes a session ID or PADS lacks one
#define XN_STATUS_PPPOE_BAD_SESSION 0x800000
#define XN_STATUS_PPPOE_PADT_RECEIVED 0x10000000

// PPP phase flags for a PPPoE connection
#define XN_STATUS_PPP_PHASE_BITS 0x0fffc000 // cleared as a phase begins
// LCP's and IPCP's configure messages
#define XN_STATUS_PPP_REQUEST_SENT 0x4000
#define XN_STATUS_PPP_ACK_SENT 0x8000
#define XN_STATUS_PPP_NAK_SENT 0x10000
#define XN_STATUS_PPP_REJECT_SENT 0x20000
#define XN_STATUS_PPP_REQUEST_RECEIVED 0x40000
#define XN_STATUS_PPP_ACK_RECEIVED 0x80000
#define XN_STATUS_PPP_NAK_RECEIVED 0x100000
#define XN_STATUS_PPP_REJECT_RECEIVED 0x200000
// the phase of XN_STATUS_PPP_AUTH ended with no success. CHAP's failure sets it
// in IPCP's phase too, and there it reads as XN_STATUS_PPP_NAK_SENT
#define XN_STATUS_PPP_AUTH_FAILED 0x10000
// a message of PAP or CHAP was too short for its lengths. in LCP's and IPCP's
// phases it reads as XN_STATUS_PPP_REJECT_SENT
#define XN_STATUS_PPP_AUTH_MALFORMED 0x20000
#define XN_STATUS_PPP_NO_ADDR 0x800000 // once IPCP is done
#define XN_STATUS_PPP_NO_DNS 0x1000000 // once IPCP is done
// the peer sent a Terminate-Request, a Code-Reject or a Protocol-Reject
#define XN_STATUS_PPP_ENDED 0x20000000

#define SECONDS_PER_MINUTE 60
#define SECONDS_PER_HOUR (60 * 60)
#define SECONDS_PER_DAY (60 * 60 * 24)

#define PPPOE_TAG_HEADER_SIZE offsetof(XnPppoeTag, data)
// Ethernet's 1500, less PPPoE's 6-byte header and PPP's 2-byte protocol
#define PPPOE_MRU 1492
#define PPP_OPTIONS_SIZE 28 // the room for options in a request or a nak
// each option starts with a type and a length. the length includes both header
// bytes and the value
#define PPP_OPTION_HEAD_SIZE 2
// the sizes of the options the stack takes. each of IPCP's is an address
#define LCP_OPT_MRU_SIZE 4
#define LCP_OPT_MAGIC_SIZE 6
#define LCP_OPT_AUTH_PAP_SIZE 4
#define LCP_OPT_AUTH_CHAP_SIZE 5
#define IPCP_OPT_SIZE 6

// header of a PPP control message: LCP, IPCP, PAP or CHAP
struct XnPppHeader {
    BYTE code;
    BYTE id;
    WORD length; // of the whole message, in network order
};

// a frame of a PPPoE session up to its control message's data
#pragma pack(push, 1)
struct XnPppFrame {
    XnEnetHeader enet;
    XnPppoeSessionHeader pppoe;
    XnPppHeader ppp;
};
// a frame of PPPoE's discovery up to its tags
struct XnPppoeFrame {
    XnEnetHeader enet;
    XnPppoeHeader pppoe;
};
#pragma pack(pop)

extern "C" {
// the earliest system time at which a lease is saved, or is taken as saved
extern const LARGE_INTEGER xnet_lease_time_min = {
#include "xnet/addressing/addressing/xnet_lease_time_min.inc"
};
// DHCP_OPT_VENDOR_CLASS's value in every message but DHCPDECLINE
extern const BYTE xnet_dhcp_vendor_class[8] = {
#include "xnet/addressing/addressing/xnet_dhcp_vendor_class.inc"
};
}

void XnStack::addressing_stop()
{
    timer_set(&addressing_timer, TIMER_INFINITE);
    pool_free(pppoe_discovery);
    pppoe_discovery = 0;
}

BOOL XnStack::string_copy_bounded(char *dst, UINT dst_size, const char *src,
                                  UINT src_length)
{
    char *to = dst;
    UINT left = dst_size;
    while (left > 1 && src_length > 0 && *src != 0) {
        *to++ = *src++;
        left--;
        src_length--;
    }
    *to = 0;
    if (src_length > 0 && *src != 0) {
        memset(dst, 0, dst_size);
        return FALSE;
    }
    return TRUE;
}

#define NAME_WIDE_CHARS 64 // the room for a name's wide copy

BOOL XnStack::pppoe_names_equal(const char *first, int first_length,
                                const char *second, int second_length)
{
    if (first_length == 0 || second_length == 0) {
        return first_length == second_length;
    }
    WCHAR first_wide[NAME_WIDE_CHARS];
    WCHAR second_wide[NAME_WIDE_CHARS];
    // @bug logic: MultiByteToWideChar counts characters. halving each count
    // ignores the second half of each name, so even distinct single-character
    // names compare equal
    //
    // @bug logic: an oversized name yields a count of zero. it compares equal
    // to another oversized name or any single-character name
    UINT first_count =
        (UINT)MultiByteToWideChar(CP_UTF8, 0, first, first_length, first_wide,
                                  NAME_WIDE_CHARS) /
        2;
    UINT second_count =
        (UINT)MultiByteToWideChar(CP_UTF8, 0, second, second_length,
                                  second_wide, NAME_WIDE_CHARS) /
        2;
    // @hack redundant: MultiByteToWideChar already limits first_count to
    // NAME_WIDE_CHARS
    return first_count == second_count && first_count <= NAME_WIDE_CHARS &&
           _wcsnicmp(first_wide, second_wide, first_count) == 0;
}

// find option opt among size bytes of options, as XnDhcpMsg::find_option
// does in one of the message's fields. while overload is not null and
// holds 0, each DHCP_OPT_OVERLOAD of one byte met on the way stores its
// value there
BOOL dhcp_options_find(const BYTE *options, UINT size, BYTE opt, UINT unit_size,
                       BOOL multiple, const BYTE **data, UINT *data_size,
                       BYTE *overload)
{
    while (size > 0) {
        BYTE code = *options++;
        size--;
        if (code == DHCP_OPT_END) {
            break;
        }
        if (code == DHCP_OPT_PAD) {
            continue;
        }
        if (size == 0) {
            break;
        }
        BYTE length = *options++;
        size--;
        if (length == 0 || length > size) {
            break;
        }
        if (code == DHCP_OPT_OVERLOAD && overload && *overload == 0 &&
            length == 1) {
            *overload = *options;
        }
        if (code == opt) {
            if (!multiple) {
                if (length != unit_size) {
                    break;
                }
            } else if (length < unit_size || length % unit_size != 0) {
                break;
            }
            *data = options;
            if (data_size) {
                *data_size = length;
            }
            return TRUE;
        }
        options += length;
        size -= length;
    }
    return FALSE;
}

INT XnStack::network_status_get(XnNetworkStatus *status)
{
    memset(status, 0, sizeof(*status));
    XnDpcScope dpc;
    status->flags = network_status;
    status->addr = addr;
    status->mask = mask;
    memcpy(status->gateways, gateways, sizeof(gateways));
    memcpy(status->dns, dns, sizeof(dns));
    if (addressing_flags & ADDRESSING_PPPOE_SCAN) {
        status->pppoe_ac_count = pppoe_discovery->ac_count;
        status->pppoe_acs = (const XnPppoeAcInfo *)pppoe_discovery->data;
    }
    if (addressing_state >= ADDRESSING_DHCP_BOUND &&
        addressing_state <= ADDRESSING_DHCP_REBINDING) {
        const BYTE *server = dhcp_server_enet;
        if (!ENET_ADDR_IS_ZERO(server)) {
            BOOL server_is_gateway =
                memcmp(server, nat_gateway, ENET_ADDR_SIZE) == 0;
            if (!server_is_gateway ||
                (nat_port != 0 &&
                 !(addressing_flags & ADDRESSING_NAT_PORT_SET))) {
                status->nat_port_unconfirmed = TRUE;
                status->nat_port = server_is_gateway
                                       ? NTOHS(nat_port)
                                       : NTOHS(XNET_PORT_SECURE_DEFAULT);
            }
        }
    }
    return 0;
}

// apply the lease once and set XN_STATUS_DONE. ADDRESSING_NONE keeps the
// existing settings. with an address and no active PPP link, add a subnet route
// and a default route through each gateway
void XnStack::addressing_lease_apply()
{
    if (network_status & XN_STATUS_DONE) {
        return;
    }
    network_status |= XN_STATUS_DONE;
    BYTE state = addressing_state;
    if (state != ADDRESSING_NONE) {
        addr = lease_addr;
        mask = lease_mask;
        memcpy(gateways, lease_gateways, sizeof(gateways));
        memcpy(dns, lease_dns, sizeof(dns));
    }
    if (addr != 0 && state != ADDRESSING_PPP_UP) {
        route_add(addr & mask, mask, addr, ROUTE_LOCAL, 1);
        for (UINT i = 0; i < sizeof(gateways) / sizeof(gateways[0]); i++) {
            if (gateways[i] == 0) {
                break;
            }
            route_add(0, 0, gateways[i], ROUTE_ANY_DST, (WORD)(i + 1));
        }
        arp_probe(IPADDR_BROADCAST, IPADDR_BROADCAST, FALSE);
    }
}

BOOL XnStack::addressing_lease_save(XnSettings *settings)
{
    BOOL result;
    XnDpcScope dpc;
    if (settings == 0) {
        result = (addressing_flags & ADDRESSING_UNSAVED) != 0;
    } else {
        addressing_flags &= ~ADDRESSING_UNSAVED;
        memcpy(settings->pppoe_ac, pppoe_ac, ENET_ADDR_SIZE);
        settings->pppoe_session = pppoe_session;
        settings->lease_saved.QuadPart = 0;
        if (addressing_state == ADDRESSING_DHCP_BOUND ||
            addressing_state == ADDRESSING_DHCP_RENEWING ||
            addressing_state == ADDRESSING_DHCP_REBINDING) {
            LARGE_INTEGER now;
            KeQuerySystemTime(&now);
            if (now.QuadPart >= xnet_lease_time_min.QuadPart) {
                DWORD elapsed = (ticks - lease_tick) / TICKS_PER_SECOND;
                if (elapsed <= lease_seconds) {
                    DWORD saved =
                        params.dhcp_saved_lease_max_days * SECONDS_PER_DAY;
                    DWORD left = lease_seconds - elapsed;
                    if (left < saved) {
                        saved = left;
                    }
                    if (saved >=
                        params.dhcp_saved_lease_min_hours * SECONDS_PER_HOUR) {
                        settings->lease_saved = now;
                        settings->lease_seconds = saved;
                        settings->lease_addr = lease_addr;
                        settings->lease_mask = lease_mask;
                        settings->lease_server = dhcp_server;
                        memcpy(settings->lease_gateways, lease_gateways,
                               sizeof(lease_gateways));
                        memcpy(settings->lease_dns, lease_dns,
                               sizeof(lease_dns));
                    }
                }
            }
        }
        result = TRUE;
    }
    return result;
}

BOOL XnStack::secure_port_set(XnSettings *settings, WORD port)
{
    XnDpcScope dpc;
    BOOL changed = FALSE;
    secure_port.value = port == 0 ? XNET_PORT_SECURE_DEFAULT : HTONS(port);
    if (addressing_state >= ADDRESSING_DHCP_BOUND &&
        addressing_state <= ADDRESSING_DHCP_REBINDING) {
        const BYTE *server = dhcp_server_enet;
        if (!ENET_ADDR_IS_ZERO(server)) {
            memcpy(settings->nat_gateway, server, ENET_ADDR_SIZE);
            settings->nat_port = port;
            addressing_flags |= ADDRESSING_NAT_PORT_SET;
            memcpy(nat_gateway, server, ENET_ADDR_SIZE);
            nat_port = HTONS(port);
            changed = TRUE;
        }
    }
    return changed;
}

// pad the options to 60 bytes with DHCP_OPT_PAD so the BOOTP message reaches
// its 300-byte minimum
#define DHCP_OPTIONS_LEAST 60

// send the state's message, to the server while renewing and else broadcast
void XnStack::dhcp_send()
{
    XnPacket *packet =
        packet_alloc('jTEN', PKTF_INSECURE | PKTF_POOL_ALLOC | PKTF_TYPE_UDP,
                     sizeof(XnDhcpMsg), 0, 0, 0);
    if (!packet) {
        return;
    }
    XnUdpHeader *udp = (XnUdpHeader *)packet->ip_body();
    XnDhcpMsg *msg = (XnDhcpMsg *)(udp + 1);
    BYTE *options = msg->options;
    BYTE *at = options;
    memset(msg, 0, sizeof(*msg));
    msg->op = BOOTP_REQUEST;
    msg->htype = BOOTP_HTYPE_ETHERNET;
    msg->hlen = ENET_ADDR_SIZE;
    msg->xid = HTONL(dhcp_xid);
    memcpy(msg->chaddr, enet_addr, ENET_ADDR_SIZE);
    msg->cookie = DHCP_COOKIE;
    if (addressing_state == ADDRESSING_STATIC_INFORM ||
        addressing_state == ADDRESSING_DHCP_RENEWING ||
        addressing_state == ADDRESSING_DHCP_REBINDING) {
        msg->ciaddr = lease_addr;
    }
    *at++ = DHCP_OPT_MESSAGE_TYPE;
    *at++ = 1;
    if (addressing_state == ADDRESSING_STATIC_INFORM) {
        network_status |= XN_STATUS_DHCP_INFORM_SENT;
        *at++ = DHCP_INFORM;
    } else {
        if (addressing_state == ADDRESSING_DHCP_DISCOVER) {
            network_status |= XN_STATUS_DHCP_DISCOVER_SENT;
            *at++ = DHCP_DISCOVER;
        } else if (addressing_state == ADDRESSING_DHCP_DECLINE) {
            network_status |= XN_STATUS_DHCP_DECLINE_SENT;
            *at++ = DHCP_DECLINE;
        } else {
            network_status |= XN_STATUS_DHCP_REQUEST_SENT;
            *at++ = DHCP_REQUEST;
        }
        if (host_name[0]) {
            *at++ = DHCP_OPT_HOST_NAME;
            UINT length = strlen(host_name);
            *at++ = (BYTE)length;
            memcpy(at, host_name, length);
            at += length;
        }
    }
    BYTE *least = options + DHCP_OPTIONS_LEAST;
    *at++ = DHCP_OPT_CLIENT_ID;
    *at++ = 1 + ENET_ADDR_SIZE;
    *at++ = BOOTP_HTYPE_ETHERNET;
    memcpy(at, enet_addr, ENET_ADDR_SIZE);
    at += ENET_ADDR_SIZE;
    if (addressing_state != ADDRESSING_DHCP_DECLINE) {
        *at++ = DHCP_OPT_VENDOR_CLASS;
        *at++ = sizeof(xnet_dhcp_vendor_class);
        memcpy(at, xnet_dhcp_vendor_class, sizeof(xnet_dhcp_vendor_class));
        at += sizeof(xnet_dhcp_vendor_class);
        // DHCPINFORM asks for the DNS servers alone
        *at++ = DHCP_OPT_PARAMETER_LIST;
        if (addressing_state == ADDRESSING_STATIC_INFORM) {
            *at++ = 1;
        } else {
            *at++ = 3;
            *at++ = DHCP_OPT_SUBNET_MASK;
            *at++ = DHCP_OPT_ROUTER;
        }
        *at++ = DHCP_OPT_DNS;
    }
    if (lease_addr && (addressing_state == ADDRESSING_DHCP_INIT_REBOOT ||
                       addressing_state == ADDRESSING_DHCP_DISCOVER ||
                       addressing_state == ADDRESSING_DHCP_REQUEST ||
                       addressing_state == ADDRESSING_DHCP_DECLINE)) {
        *at++ = DHCP_OPT_REQUESTED_ADDRESS;
        *at++ = sizeof(XnIpAddr);
        *(XnIpAddr *)at = lease_addr;
        at += sizeof(XnIpAddr);
    }
    if (dhcp_server && (addressing_state == ADDRESSING_DHCP_REQUEST ||
                        addressing_state == ADDRESSING_DHCP_DECLINE)) {
        *at++ = DHCP_OPT_SERVER_ID;
        *at++ = sizeof(XnIpAddr);
        *(XnIpAddr *)at = dhcp_server;
        at += sizeof(XnIpAddr);
    }
    *at++ = DHCP_OPT_END;
    if (at < least) {
        at = least;
    }
    packet->size = (WORD)(at - options +
                          (sizeof(XnIpHeader) + sizeof(XnUdpHeader) +
                           offsetof(XnDhcpMsg, options)));
    udp->src_port = DHCP_CLIENT_PORT;
    udp->dst_port = DHCP_SERVER_PORT;
    ip_send(packet,
            addressing_state == ADDRESSING_DHCP_RENEWING
                ? dhcp_server
                : XnIpAddr(IPADDR_BROADCAST),
            IPPROTO_UDP, 0);
}

BOOL XnDhcpMsg::find_option(UINT size, BYTE opt, UINT unit_size, BOOL multiple,
                            const BYTE **data, UINT *data_size) const
{
    BYTE overload = 0;
    if (dhcp_options_find(options, size - offsetof(XnDhcpMsg, options), opt,
                          unit_size, multiple, data, data_size, &overload)) {
        return TRUE;
    }
    if ((overload & DHCP_OVERLOAD_FILE) &&
        dhcp_options_find(file, sizeof(file), opt, unit_size, multiple, data,
                          data_size, 0)) {
        return TRUE;
    }
    if ((overload & DHCP_OVERLOAD_SNAME) &&
        dhcp_options_find(sname, sizeof(sname), opt, unit_size, multiple, data,
                          data_size, 0)) {
        return TRUE;
    }
    return FALSE;
}

// the standard's type and 3Com's. a PADI sent again goes out in both
#define PPPOE_DISCOVERY_TYPES 2

// send the state's PADI or PADR, with dhcp_xid as its Host-Uniq. a PADR carries
// the tags kept from the offer
void XnStack::pppoe_send_discovery()
{
    BOOL padi = addressing_state == ADDRESSING_PPPOE_PADI;
    UINT service_length = strlen(pppoe_service);
    UINT tags_size = (padi ? service_length + PPPOE_TAG_HEADER_SIZE
                           : pppoe_discovery->size) +
                     PPPOE_TAG_HEADER_SIZE + sizeof(dhcp_xid);
    UINT sends = padi && addressing_retries > 0 ? PPPOE_DISCOVERY_TYPES : 1;
    do {
        XnPacket *packet =
            packet_alloc('ITEN', PKTF_FRAME | PKTF_POOL_ALLOC,
                         tags_size + sizeof(XnPppoeHeader), 0, 0, 0);
        if (!packet) {
            return;
        }
        XnPppoeFrame *frame = (XnPppoeFrame *)packet->enet_header();
        BYTE *at = (BYTE *)(frame + 1);
        if (padi) {
            ENET_ADDR_SET_BROADCAST(frame->enet.dst);
        } else {
            memcpy(frame->enet.dst, pppoe_ac, ENET_ADDR_SIZE);
        }
        memcpy(frame->enet.src, enet_addr, ENET_ADDR_SIZE);
        // @bug logic: nothing sets ADDRESSING_PPPOE_3COM. PADR uses the
        // standard type even if the access concentrator offered the 3Com type.
        // a concentrator accepting only 3Com frames never replies, so discovery
        // restarts when the retries run out
        frame->enet.type = (addressing_flags & ADDRESSING_PPPOE_3COM) ||
                                   sends == PPPOE_DISCOVERY_TYPES
                               ? ENET_TYPE_PPPOE_DISCOVERY_3COM
                               : ENET_TYPE_PPPOE_DISCOVERY;
        frame->pppoe.code = padi ? PPPOE_CODE_PADI : PPPOE_CODE_PADR;
        frame->pppoe.session = 0;
        frame->pppoe.ver_type = PPPOE_VER_TYPE;
        frame->pppoe.length = HTONS((WORD)tags_size);
        if (padi) {
            XnPppoeTag *tag = (XnPppoeTag *)at;
            tag->type = PPPOE_TAG_SERVICE_NAME;
            tag->length = HTONS((WORD)service_length);
            memcpy(tag->data, pppoe_service, service_length);
            at += service_length + PPPOE_TAG_HEADER_SIZE;
        } else {
            memcpy(at, pppoe_discovery->data, pppoe_discovery->size);
            at += pppoe_discovery->size;
        }
        XnPppoeTag *tag = (XnPppoeTag *)at;
        tag->type = PPPOE_TAG_HOST_UNIQ;
        tag->length = HTONS((WORD)sizeof(dhcp_xid));
        *(DWORD *)tag->data = dhcp_xid;
        enet_xmit(packet, 0);
        network_status |=
            padi ? XN_STATUS_PPPOE_PADI_SENT : XN_STATUS_PPPOE_PADR_SENT;
    } while (--sends);
}

void XnStack::pppoe_send_padt(const BYTE *dst, WORD type, WORD session)
{
    XnPacket *packet = packet_alloc('ITEN', PKTF_FRAME | PKTF_POOL_ALLOC,
                                    sizeof(XnPppoeHeader), 0, 0, 0);
    if (!packet) {
        return;
    }
    XnPppoeFrame *frame = (XnPppoeFrame *)packet->enet_header();
    memcpy(frame->enet.dst, dst, ENET_ADDR_SIZE);
    memcpy(frame->enet.src, enet_addr, ENET_ADDR_SIZE);
    frame->enet.type = type;
    XnPppoeHeader *pppoe = &frame->pppoe;
    pppoe->length = 0;
    pppoe->session = session;
    pppoe->ver_type = PPPOE_VER_TYPE;
    pppoe->code = PPPOE_CODE_PADT;
    enet_xmit(packet, 0);
}

#define CHAP_MD5 5 // the algorithm byte of LCP_OPT_AUTH for CHAP

UINT XnStack::ppp_option_take(const BYTE *data, WORD protocol, BYTE code,
                              BYTE **reply, BOOL apply)
{
    BYTE length = data[1];
    BYTE type = data[0];
    BOOL lcp = protocol == PPP_PROTO_LCP;
    BYTE *nak = reply ? *reply : 0;
    if (lcp) {
        if (type == LCP_OPT_MRU) {
            if (length != LCP_OPT_MRU_SIZE) {
                goto malformed;
            }
            WORD mru = NTOHS(*(const WORD *)(data + PPP_OPTION_HEAD_SIZE));
            if (code == PPP_CODE_CONFIGURE_REQUEST) {
                if (apply && !nak) {
                    ppp_peer_mru = mru;
                }
            } else if (apply && code != PPP_CODE_CONFIGURE_ACK) {
                if (code != PPP_CODE_CONFIGURE_REJECT && mru <= PPPOE_MRU) {
                    ppp_mru = mru;
                } else {
                    ppp_flags |= PPPF_NO_MRU;
                }
            }
        } else if (type == LCP_OPT_MAGIC) {
            if (length != LCP_OPT_MAGIC_SIZE) {
                goto malformed;
            }
            DWORD magic = *(const DWORD *)(data + PPP_OPTION_HEAD_SIZE);
            if (code == PPP_CODE_CONFIGURE_REQUEST) {
                if (magic != ppp_magic) {
                    if (apply && !nak) {
                        ppp_peer_magic = magic;
                    }
                } else {
                    // the stack's own magic number means a looped link. the nak
                    // asks for its complement
                    if (nak) {
                        nak[0] = LCP_OPT_MAGIC;
                        nak[1] = LCP_OPT_MAGIC_SIZE;
                        *(DWORD *)(nak + PPP_OPTION_HEAD_SIZE) = ~magic;
                        *reply = nak + LCP_OPT_MAGIC_SIZE;
                    }
                    return PPP_OPTION_NAK;
                }
            } else if (apply && code != PPP_CODE_CONFIGURE_ACK) {
                if (code == PPP_CODE_CONFIGURE_REJECT) {
                    ppp_flags |= PPPF_NO_MAGIC;
                } else {
                    ppp_magic = random_dword();
                }
            }
        } else if (code == PPP_CODE_CONFIGURE_REQUEST && type == LCP_OPT_AUTH) {
            if (length < LCP_OPT_AUTH_PAP_SIZE) {
                goto malformed;
            }
            WORD auth = *(const WORD *)(data + PPP_OPTION_HEAD_SIZE);
            BOOL pap = length == LCP_OPT_AUTH_PAP_SIZE && auth == PPP_PROTO_PAP;
            BOOL chap = length == LCP_OPT_AUTH_CHAP_SIZE &&
                        auth == PPP_PROTO_CHAP &&
                        data[PPP_OPTION_HEAD_SIZE + sizeof(auth)] == CHAP_MD5;
            if (!pap && !chap) {
                if (nak) {
                    nak[0] = LCP_OPT_AUTH;
                    nak[1] = LCP_OPT_AUTH_CHAP_SIZE;
                    *(WORD *)(nak + PPP_OPTION_HEAD_SIZE) = PPP_PROTO_CHAP;
                    nak[PPP_OPTION_HEAD_SIZE + sizeof(auth)] = CHAP_MD5;
                    *reply = nak + LCP_OPT_AUTH_CHAP_SIZE;
                }
                return PPP_OPTION_NAK;
            }
            if (apply && !nak) {
                // @bug logic: the AND keeps an earlier request's flag, where it
                // should clear both. with PAP's and CHAP's flags set, PAP sends
                // nothing, CHAP's challenge is dropped, and the tries run out.
                // the AND also clears every PPPF_NO_ flag, so an option the
                // peer rejected is asked for again. once IPCP has begun, so are
                // the DNS servers, though the settings give them
                ppp_flags = (ppp_flags & (PPPF_AUTH_PAP | PPPF_AUTH_CHAP)) |
                            (pap ? PPPF_AUTH_PAP : 0) |
                            (chap ? PPPF_AUTH_CHAP : 0);
            }
        } else {
            return PPP_OPTION_REJECT;
        }
    } else if (code == PPP_CODE_CONFIGURE_REQUEST && type == IPCP_OPT_ADDRESS) {
        if (length != IPCP_OPT_SIZE) {
            goto malformed;
        }
    } else if (code != PPP_CODE_CONFIGURE_REQUEST &&
               (type == IPCP_OPT_ADDRESS || type == IPCP_OPT_DNS1 ||
                type == IPCP_OPT_DNS2)) {
        // @hack spelling: choose the address and flag before testing the
        // length. the choice could follow the test
        XnIpAddr *taken;
        BYTE refused;
        if (type == IPCP_OPT_ADDRESS) {
            taken = &lease_addr;
            refused = PPPF_NO_ADDRESS;
        } else {
            taken = &lease_dns[type != IPCP_OPT_DNS1];
            refused = type == IPCP_OPT_DNS1 ? PPPF_NO_DNS1 : PPPF_NO_DNS2;
        }
        if (length != IPCP_OPT_SIZE) {
            goto malformed;
        }
        if (apply) {
            XnIpAddr value = *(const XnIpAddr *)(data + PPP_OPTION_HEAD_SIZE);
            if (code != PPP_CODE_CONFIGURE_ACK) {
                if (code != PPP_CODE_CONFIGURE_REJECT &&
                    value.is_valid_unicast()) {
                    *taken = value;
                } else {
                    ppp_flags |= refused;
                }
            }
        }
    } else {
        return PPP_OPTION_REJECT;
    }
    return PPP_OPTION_ACCEPT;
malformed:
    return PPP_OPTION_MALFORMED;
}

void XnStack::ppp_send(WORD protocol, BYTE code, BYTE id, const void *data1,
                       UINT size1, const void *data2, UINT size2,
                       const void *data3, UINT size3, const void *data4,
                       UINT size4, const BYTE *dst, WORD type, WORD session)
{
    if (dst == 0) {
        type = pppoe_type;
        dst = pppoe_ac;
        session = pppoe_session;
    }
    XnPacket *packet = packet_alloc(
        'KTEN', PKTF_PPPOE | PKTF_POOL_ALLOC,
        size1 + size2 + size3 + size4 + sizeof(XnPppHeader), 0, 0, 0);
    if (!packet) {
        return;
    }
    XnPppFrame *frame = (XnPppFrame *)packet->enet_header();
    memcpy(frame->enet.dst, dst, ENET_ADDR_SIZE);
    memcpy(frame->enet.src, enet_addr, ENET_ADDR_SIZE);
    frame->enet.type = type;
    XnPppoeSessionHeader *pppoe = &frame->pppoe;
    pppoe->session = session;
    pppoe->ver_type = PPPOE_VER_TYPE;
    pppoe->code = PPPOE_CODE_SESSION;
    pppoe->length = HTONS(packet->size + sizeof(pppoe->protocol));
    pppoe->protocol = protocol;
    frame->ppp.code = code;
    frame->ppp.id = id;
    frame->ppp.length = HTONS(packet->size);
    BYTE *at = (BYTE *)(frame + 1);
    if (size1 > 0) {
        memcpy(at, data1, size1);
        at += size1;
    }
    if (size2 > 0) {
        memcpy(at, data2, size2);
        at += size2;
    }
    if (size3 > 0) {
        memcpy(at, data3, size3);
        at += size3;
    }
    if (size4 > 0) {
        memcpy(at, data4, size4);
    }
    enet_xmit(packet, 0);
}

// send PAP's request, unless the peer asked for CHAP
void XnStack::pap_send_request()
{
    if (ppp_flags & PPPF_AUTH_CHAP) {
        return;
    }
    ppp_id = ppp_id_next++;
    BYTE user_length = (BYTE)strlen(ppp_user);
    BYTE password_length = (BYTE)strlen(ppp_password);
    ppp_send(PPP_PROTO_PAP, PAP_CODE_REQUEST, ppp_id, &user_length,
             sizeof(user_length), ppp_user, user_length, &password_length,
             sizeof(password_length), ppp_password, password_length, 0, 0, 0);
}

void XnStack::pppoe_terminate(const BYTE *dst, WORD type, WORD session)
{
    if (dst == 0) {
        dst = pppoe_ac;
        type = pppoe_type;
        session = pppoe_session;
        pppoe_session = 0;
    }
    if (session != 0) {
        ppp_send(PPP_PROTO_LCP, PPP_CODE_TERMINATE_REQUEST, ppp_id_next++, 0, 0,
                 0, 0, 0, 0, 0, 0, dst, type, session);
        // the discovery's Ethernet type is one below the session's
        pppoe_send_padt(dst, HTONS(NTOHS(type) - 1), session);
    }
}

// @hack spelling: at moves past each option by the length byte just stored
// rather than by the option size
void XnStack::ppp_send_configure_request()
{
    BYTE options[PPP_OPTIONS_SIZE];
    BYTE *at = options;
    WORD protocol;
    if (addressing_state == ADDRESSING_PPP_LCP) {
        if (!(ppp_flags & PPPF_NO_MRU)) {
            at[0] = LCP_OPT_MRU;
            at[1] = LCP_OPT_MRU_SIZE;
            *(WORD *)&at[PPP_OPTION_HEAD_SIZE] = HTONS(ppp_mru);
            at += at[1];
        }
        if (!(ppp_flags & PPPF_NO_MAGIC)) {
            at[0] = LCP_OPT_MAGIC;
            at[1] = LCP_OPT_MAGIC_SIZE;
            *(DWORD *)&at[PPP_OPTION_HEAD_SIZE] = ppp_magic;
            at += at[1];
        }
        protocol = PPP_PROTO_LCP;
    } else {
        if (!(ppp_flags & PPPF_NO_ADDRESS)) {
            at[0] = IPCP_OPT_ADDRESS;
            at[1] = IPCP_OPT_SIZE;
            *(XnIpAddr *)&at[PPP_OPTION_HEAD_SIZE] = lease_addr;
            at += at[1];
        }
        if (!(ppp_flags & PPPF_NO_DNS1)) {
            at[0] = IPCP_OPT_DNS1;
            at[1] = IPCP_OPT_SIZE;
            *(XnIpAddr *)&at[PPP_OPTION_HEAD_SIZE] = lease_dns[0];
            at += at[1];
        }
        if (!(ppp_flags & PPPF_NO_DNS2)) {
            at[0] = IPCP_OPT_DNS2;
            at[1] = IPCP_OPT_SIZE;
            *(XnIpAddr *)&at[PPP_OPTION_HEAD_SIZE] = lease_dns[1];
            at += at[1];
        }
        protocol = PPP_PROTO_IPCP;
    }
    network_status |= XN_STATUS_PPP_REQUEST_SENT;
    ppp_send(protocol, PPP_CODE_CONFIGURE_REQUEST, ppp_id, options,
             at - options, 0, 0, 0, 0, 0, 0, 0, 0, 0);
}

#define ADDRESSING_TRIES_MOST 0xff // addressing_retries counts no further
// AutoIP's network, 169.254.0.0. an address's last two bytes are each from 1 to
// AUTOIP_BYTE_MOST
#define AUTOIP_NET_FIRST 169
#define AUTOIP_NET_SECOND 254
#define AUTOIP_BYTE_MOST 254

void XnStack::addressing_set_state(BYTE state, DWORD retry)
{
    // a new state begins a new transaction
    dhcp_xid += state != addressing_state;
    addressing_state = state;
    if (!retry) {
        addressing_retries = 0;
    } else if (addressing_retries < ADDRESSING_TRIES_MOST) {
        addressing_retries++;
    }
    arp_probe(0, 0, FALSE);
    switch (addressing_state) {
    case ADDRESSING_DHCP_BOUND:
        if (!(network_status & XN_STATUS_LEASE_UNCONFIRMED)) {
            addressing_flags |= ADDRESSING_UNSAVED;
            if (logon_event) {
                KeSetEvent(logon_event, EVENT_INCREMENT, FALSE);
            }
        }
        // fall through
    case ADDRESSING_NONE:
    case ADDRESSING_STATIC_DONE:
    case ADDRESSING_PPP_UP:
    case ADDRESSING_AUTOIP_DONE:
        addressing_lease_apply();
        break;
    case ADDRESSING_STATIC_PROBE:
    case ADDRESSING_DHCP_PROBE_LEASE:
    case ADDRESSING_DHCP_PROBE_ACK:
        arp_probe(lease_addr, lease_addr, FALSE);
        break;
    case ADDRESSING_AUTOIP_ANNOUNCE:
        arp_probe(lease_addr, lease_addr, TRUE);
        break;
    case ADDRESSING_AUTOIP_PROBE:
        if (addressing_retries == 0) {
            if (addressing_attempts++ >= params.autoip_attempts) {
                network_status |= XN_STATUS_TROUBLESHOOT;
                addressing_set_state(ADDRESSING_NONE, 0);
                return;
            }
            // the first address comes from the station address, so a console
            // takes the same one at each start. the rest are random
            // @hack type: lease_addr is stored a byte at a time through casts.
            // one DWORD store could set all four bytes
            ((BYTE *)&lease_addr)[0] = AUTOIP_NET_FIRST;
            ((BYTE *)&lease_addr)[1] = AUTOIP_NET_SECOND;
            if (addressing_attempts == 1) {
                ((BYTE *)&lease_addr)[2] =
                    (BYTE)((enet_addr[4] ^ enet_addr[2] ^ enet_addr[0]) %
                               AUTOIP_BYTE_MOST +
                           1);
                ((BYTE *)&lease_addr)[3] =
                    (BYTE)((enet_addr[5] ^ enet_addr[3] ^ enet_addr[1]) %
                               AUTOIP_BYTE_MOST +
                           1);
            } else {
                ((BYTE *)&lease_addr)[2] =
                    (BYTE)(random_dword() % AUTOIP_BYTE_MOST + 1);
                ((BYTE *)&lease_addr)[3] =
                    (BYTE)(random_dword() % AUTOIP_BYTE_MOST + 1);
            }
        }
        arp_probe(0, lease_addr, TRUE);
        break;
    case ADDRESSING_DHCP_DISCOVER:
        if (addressing_retries == 0 &&
            addressing_attempts++ >= params.dhcp_attempts) {
            if (params.startup.cfgFlags & XNET_STARTUP_AUTOIP_AFTER_DHCP) {
                addressing_set_state(ADDRESSING_AUTOIP, 0);
                return;
            }
            network_status |= XN_STATUS_TROUBLESHOOT | XN_STATUS_NO_ANSWER;
            addressing_set_state(ADDRESSING_NONE, 0);
            return;
        }
        dhcp_send();
        break;
    case ADDRESSING_STATIC_PROBE_GATEWAY:
        arp_probe(lease_addr, lease_gateways[0], FALSE);
        break;
    case ADDRESSING_STATIC_INFORM:
    case ADDRESSING_DHCP_INIT_REBOOT:
    case ADDRESSING_DHCP_REQUEST:
    case ADDRESSING_DHCP_RENEWING:
    case ADDRESSING_DHCP_REBINDING:
    case ADDRESSING_DHCP_DECLINE:
        dhcp_send();
        break;
    case ADDRESSING_PPPOE_PADI:
        if (addressing_retries == 0 &&
            addressing_attempts++ >= params.pppoe_attempts) {
            addressing_give_up(XN_STATUS_TROUBLESHOOT | XN_STATUS_NO_ANSWER);
            return;
        }
        // fall through
    case ADDRESSING_PPPOE_PADR:
        pppoe_send_discovery();
        break;
    case ADDRESSING_PPP_LCP:
    case ADDRESSING_PPP_IPCP:
        ppp_send_configure_request();
        break;
    case ADDRESSING_PPP_AUTH:
        pap_send_request();
        break;
    }
    DWORD tick = TIMER_INFINITE;
    switch (addressing_state) {
    case ADDRESSING_STATIC:
    case ADDRESSING_DHCP:
    case ADDRESSING_PPPOE:
    case ADDRESSING_AUTOIP:
        tick = ticks;
        break;
    case ADDRESSING_STATIC_PROBE:
    case ADDRESSING_STATIC_PROBE_GATEWAY:
    case ADDRESSING_DHCP_PROBE_LEASE:
    case ADDRESSING_DHCP_PROBE_ACK:
    case ADDRESSING_AUTOIP_ANNOUNCE:
        tick = ticks + params.arp_retry_seconds * TICKS_PER_SECOND;
        break;
    case ADDRESSING_AUTOIP_WAIT:
        tick = ticks + params.autoip_retry_fifths * TICKS_PER_SECOND / 5;
        break;
    case ADDRESSING_AUTOIP_PROBE:
        tick = ticks + params.autoip_probe_fifths * TICKS_PER_SECOND / 5;
        break;
    case ADDRESSING_STATIC_INFORM:
    case ADDRESSING_DHCP_INIT_REBOOT:
    case ADDRESSING_DHCP_DISCOVER:
    case ADDRESSING_DHCP_REQUEST:
        tick = ticks + params.dhcp_retry_seconds * TICKS_PER_SECOND;
        break;
    case ADDRESSING_DHCP_BOUND:
        tick = lease_tick + lease_t1 * TICKS_PER_SECOND;
        break;
    case ADDRESSING_DHCP_RENEWING:
    case ADDRESSING_DHCP_REBINDING: {
        // RFC 2131 sets the retry delay to half the time left before T2 for
        // renewal or half the remaining lease for rebinding. wait at least
        // dhcp_renew_min_seconds unless the deadline comes first
        tick = ticks;
        DWORD end = lease_tick + (addressing_state == ADDRESSING_DHCP_RENEWING
                                      ? lease_t2
                                      : lease_seconds) *
                                     TICKS_PER_SECOND;
        if (tick < end) {
            DWORD delay = (end - tick) / 2;
            DWORD least = params.dhcp_renew_min_seconds * TICKS_PER_SECOND;
            if (delay >= least) {
                tick += delay;
            } else {
                tick += least;
            }
            if (tick > end) {
                tick = end;
            }
        }
        break;
    }
    case ADDRESSING_DHCP_DECLINE:
        tick = ticks + params.dhcp_decline_seconds * TICKS_PER_SECOND;
        break;
    case ADDRESSING_PPPOE_PADI:
    case ADDRESSING_PPPOE_PADR:
    case ADDRESSING_PPP_LCP:
    case ADDRESSING_PPP_AUTH:
    case ADDRESSING_PPP_IPCP:
        tick = ticks + params.ppp_retry_seconds * TICKS_PER_SECOND;
        break;
    }
    if (tick < ticks) {
        tick = ticks;
    }
    timer_set(&addressing_timer, tick);
}

void XnStack::ppp_set_phase(BYTE state)
{
    if (state == ADDRESSING_PPP_LCP) {
        ppp_id = ppp_id_next++;
        lcp_state = PPP_STATE_REQ_SENT;
        ppp_mru = PPPOE_MRU;
        // @hack redundant: the assignment writes a nonzero ppp_magic back to
        // itself. only a ppp_magic of 0 needs a store
        ppp_magic = ppp_magic ? ppp_magic : random_dword();
        ppp_flags &=
            ~(PPPF_NO_MAGIC | PPPF_NO_MRU | PPPF_AUTH_PAP | PPPF_AUTH_CHAP);
        ppp_auth = PPP_AUTH_UNDECIDED;
        network_status = (network_status & ~(XN_STATUS_PPP_PHASE_BITS |
                                             XN_STATUS_PPP_PHASE_MASK)) |
                         XN_STATUS_PPP_LCP;
    }
    if (state == ADDRESSING_PPP_AUTH) {
        if (!(ppp_flags & (PPPF_AUTH_PAP | PPPF_AUTH_CHAP))) {
            ppp_auth = PPP_AUTH_NONE;
            state = ADDRESSING_PPP_IPCP;
        } else {
            ppp_auth =
                (ppp_flags & PPPF_AUTH_PAP) ? PPP_AUTH_PAP : PPP_AUTH_CHAP;
            network_status =
                (network_status &
                 ~(XN_STATUS_PPP_PHASE_BITS | XN_STATUS_PPP_PHASE_MASK)) |
                ((ppp_flags & PPPF_AUTH_PAP) ? XN_STATUS_PPP_PAP
                                             : XN_STATUS_PPP_CHAP) |
                XN_STATUS_PPP_AUTH;
        }
    }
    if (state == ADDRESSING_PPP_IPCP) {
        ppp_id = ppp_id_next++;
        ipcp_state = PPP_STATE_REQ_SENT;
        network_status = (network_status & ~(XN_STATUS_PPP_PHASE_BITS |
                                             XN_STATUS_PPP_PHASE_MASK)) |
                         XN_STATUS_PPP_IPCP;
        if (addressing_flags & ADDRESSING_STATIC_DNS) {
            ppp_flags |= PPPF_NO_DNS1 | PPPF_NO_DNS2;
        }
    }
    if (state == ADDRESSING_PPP_UP) {
        if (lease_addr == 0) {
            network_status |= XN_STATUS_TROUBLESHOOT | XN_STATUS_PPP_NO_ADDR;
            state = ADDRESSING_NONE;
        }
        if (lease_dns[0] == 0) {
            lease_dns[0] = lease_dns[1];
            lease_dns[1] = 0;
        }
        if (lease_dns[0] == 0) {
            network_status |= XN_STATUS_PPP_NO_DNS;
        }
    }
    addressing_set_state(state, 0);
}

void XnStack::addressing_probe_answered(const BYTE *station)
{
    switch (addressing_state) {
    case ADDRESSING_STATIC_PROBE:
        network_status |= XN_STATUS_TROUBLESHOOT | XN_STATUS_STATIC_ADDR_TAKEN;
        addressing_set_state(ADDRESSING_NONE, 0);
        break;
    case ADDRESSING_STATIC_PROBE_GATEWAY:
        addressing_set_state((addressing_flags & ADDRESSING_STATIC_DNS)
                                 ? ADDRESSING_STATIC_DONE
                                 : ADDRESSING_STATIC_INFORM,
                             0);
        break;
    case ADDRESSING_DHCP_PROBE_LEASE:
        addressing_flags &= ~ADDRESSING_SAVED_LEASE;
        lease_addr = 0;
        dhcp_server = 0;
        addressing_set_state(ADDRESSING_DHCP_DISCOVER, 0);
        break;
    case ADDRESSING_DHCP_PROBE_ACK:
        // DHCPDECLINE keeps the request's transaction, so this takes back the 1
        // that addressing_set_state adds
        dhcp_xid--;
        network_status |= XN_STATUS_DHCP_ADDR_TAKEN;
        addressing_set_state(ADDRESSING_DHCP_DECLINE, 0);
        break;
    case ADDRESSING_AUTOIP_PROBE:
    case ADDRESSING_AUTOIP_ANNOUNCE:
        lease_addr = 0;
        addressing_set_state(ADDRESSING_AUTOIP_WAIT, 0);
        break;
    }
}

void XnStack::addressing_reset()
{
    pppoe_terminate(0, 0, 0);
    timer_set(&addressing_timer, TIMER_INFINITE);
    arp_flush(FALSE);
    route_flush();
    XnSecAssoc *assoc = sec_assocs;
    if (assoc) {
        XnSecAssoc *end = assoc + params.startup.cfgSecRegMax;
        for (; assoc < end; assoc++) {
            if (assoc->state != SEC_STATE_FREE &&
                !(assoc->flags & SEC_ASSOC_LAN)) {
                sec_assoc_reset(assoc, 0);
            }
        }
    }
    tcp_reset_from(XnIpAddr(0));
    nic_set_enet_addr(0);
    pool_free(pppoe_discovery);
    memset(&addressing_state, 0, (BYTE *)&addressing_timer - &addressing_state);
    addr = 0;
    mask = 0;
    // @hack redundant: addressing_state, gateways and dns cleared again,
    // though the memset above has cleared them
    addressing_state = ADDRESSING_NONE;
    memset(gateways, 0, sizeof(gateways));
    memset(dns, 0, sizeof(dns));
    secure_port.value = XNET_PORT_SECURE_DEFAULT;
}

INT XnStack::settings_apply(const XnSettings *settings, DWORD flags)
{
    XnDpcScope dpc;
    if (!settings) {
        addressing_flags &= ~ADDRESSING_ICMP_ECHO;
        return 0;
    }
    addressing_reset();
    network_status = 0;
    if (flags & XN_APPLY_EXPLICIT) {
        addressing_flags |= ADDRESSING_EXPLICIT;
        if (flags & XN_APPLY_ICMP_ECHO) {
            addressing_flags |= ADDRESSING_ICMP_ECHO;
        }
        if (flags & XN_APPLY_PPPOE_SCAN) {
            pppoe_discovery = (XnPppoeDiscovery *)pool_alloc_zeroed(
                params.pppoe_ac_max * sizeof(XnPppoeAcInfo) +
                    offsetof(XnPppoeDiscovery, data),
                'JTEN');
            if (!pppoe_discovery) {
                addressing_set_state(ADDRESSING_NONE, 0);
                return WSAENOBUFS;
            }
            addressing_flags |= ADDRESSING_PPPOE_SCAN;
        }
    }
    if (!(addressing_flags & ADDRESSING_EXPLICIT)) {
        memcpy(nat_gateway, settings->nat_gateway, ENET_ADDR_SIZE);
        nat_port = HTONS(settings->nat_port);
    }
    if (!(PhyGetLinkState(FALSE) & XNET_ETHERNET_LINK_ACTIVE)) {
        network_status |= XN_STATUS_TROUBLESHOOT | XN_STATUS_NO_LINK;
        addressing_set_state(ADDRESSING_NONE, 0);
        return 0;
    }
    if (settings->flags & XN_SETTINGS_ENET_ADDR) {
        const BYTE *station = settings->enet_addr;
        if (!ENET_ADDR_IS_ZERO(station) && !(station[0] & ENET_ADDR_GROUP)) {
            network_status |= XN_STATUS_ENET_ADDR;
            nic_set_enet_addr(station);
        } else {
            network_status |= XN_STATUS_TROUBLESHOOT | XN_STATUS_BAD_ENET_ADDR;
        }
    }
    if (settings->flags & XN_SETTINGS_STATIC_DNS) {
        network_status |= XN_STATUS_STATIC_DNS;
        addressing_flags |= ADDRESSING_STATIC_DNS;
        XnIpAddr *to = lease_dns;
        const DWORD *from = settings->static_dns;
        for (UINT count =
                 sizeof(settings->static_dns) / sizeof(settings->static_dns[0]);
             count; count--, from++) {
            XnIpAddr server(*from);
            if (server) {
                if (!server.is_valid_unicast()) {
                    network_status |=
                        XN_STATUS_TROUBLESHOOT | XN_STATUS_BAD_STATIC_DNS;
                } else {
                    *to++ = server;
                }
            }
        }
    }
    if (settings->flags & XN_SETTINGS_PPPOE) {
        network_status |= XN_STATUS_PPPOE;
        if (!(addressing_flags & ADDRESSING_PPPOE_SCAN)) {
            if (!string_copy_bounded(ppp_user, sizeof(ppp_user),
                                     settings->ppp_user,
                                     sizeof(settings->ppp_user))) {
                network_status |=
                    XN_STATUS_TROUBLESHOOT | XN_STATUS_PPPOE_BAD_USER;
            }
            if (!string_copy_bounded(ppp_password, sizeof(ppp_password),
                                     settings->ppp_password,
                                     sizeof(settings->ppp_password))) {
                network_status |=
                    XN_STATUS_TROUBLESHOOT | XN_STATUS_PPPOE_BAD_PASSWORD;
            }
            if (!string_copy_bounded(pppoe_ac_name, sizeof(pppoe_ac_name),
                                     settings->pppoe_ac_name,
                                     sizeof(settings->pppoe_ac_name))) {
                network_status |=
                    XN_STATUS_TROUBLESHOOT | XN_STATUS_PPPOE_BAD_AC_NAME;
            }
            if (!string_copy_bounded(pppoe_service, sizeof(pppoe_service),
                                     settings->pppoe_service,
                                     sizeof(settings->pppoe_service))) {
                network_status |=
                    XN_STATUS_TROUBLESHOOT | XN_STATUS_PPPOE_BAD_SERVICE;
            }
        }
        memcpy(pppoe_saved_ac, settings->pppoe_ac, ENET_ADDR_SIZE);
        pppoe_saved_session = settings->pppoe_session;
        ppp_recv_tick = ticks;
        // any rejected setting stops PPPoE setup. static configuration and DHCP
        // can continue after an invalid station address or DNS server
        addressing_set_state((network_status & XN_STATUS_TROUBLESHOOT)
                                 ? ADDRESSING_NONE
                                 : ADDRESSING_PPPOE,
                             0);
        return 0;
    }
    if (settings->flags & XN_SETTINGS_STATIC_ADDR) {
        network_status |= XN_STATUS_STATIC;
        lease_addr = settings->static_addr;
        lease_mask = settings->static_mask;
        lease_gateways[0] = settings->static_gateway;
        if (!lease_addr.is_valid_unicast()) {
            lease_addr = 0;
            network_status |=
                XN_STATUS_TROUBLESHOOT | XN_STATUS_STATIC_BAD_ADDR;
        }
        if (!lease_mask || !lease_mask.is_valid_mask()) {
            lease_mask = lease_addr.default_mask();
            network_status |=
                XN_STATUS_TROUBLESHOOT | XN_STATUS_STATIC_BAD_MASK;
        }
        if (!lease_gateways[0].is_valid_unicast() ||
            (lease_addr &&
             ((lease_addr & lease_mask) != (lease_gateways[0] & lease_mask)))) {
            lease_gateways[0] = 0;
            network_status |=
                XN_STATUS_TROUBLESHOOT | XN_STATUS_STATIC_BAD_GATEWAY;
        }
        addressing_set_state(
            lease_addr != 0 ? ADDRESSING_STATIC : ADDRESSING_NONE, 0);
        return 0;
    }
    if (params.startup.cfgFlags & XNET_STARTUP_BYPASS_DHCP) {
        addressing_set_state(ADDRESSING_AUTOIP, 0);
        return 0;
    }
    if (!string_copy_bounded(host_name, sizeof(host_name), settings->host_name,
                             sizeof(settings->host_name))) {
        network_status |= XN_STATUS_TROUBLESHOOT | XN_STATUS_DHCP_BAD_HOST_NAME;
    }
    if (!(addressing_flags & ADDRESSING_EXPLICIT)) {
        lease_addr = settings->lease_addr;
        if (lease_addr && !lease_addr.is_valid_unicast()) {
            lease_addr = 0;
            goto invalid_saved;
        }
        if (settings->lease_saved.QuadPart) {
            // @hack type: test the saved address and server through field
            // pointers cast to XnIpAddr. the tests could convert each value to
            // XnIpAddr instead
            if (settings->lease_saved.QuadPart < xnet_lease_time_min.QuadPart ||
                settings->lease_seconds <
                    params.dhcp_saved_lease_min_hours * SECONDS_PER_HOUR ||
                settings->lease_seconds >
                    params.dhcp_saved_lease_max_days * SECONDS_PER_DAY ||
                !((const XnIpAddr *)&settings->lease_addr)
                     ->is_valid_unicast() ||
                !XnIpAddr(settings->lease_mask).is_valid_mask() ||
                !((const XnIpAddr *)&settings->lease_server)
                     ->is_valid_unicast()) {
                goto invalid_saved;
            }
            // the gateways, then the DNS servers. a list ends at its first 0
            // @hack type: walk the lists through XnIpAddr pointer casts. each
            // DWORD could convert to XnIpAddr by value
            const XnIpAddr *addr = (const XnIpAddr *)settings->lease_gateways;
            const XnIpAddr *end =
                addr + sizeof(settings->lease_gateways) /
                           sizeof(settings->lease_gateways[0]);
            for (UINT list = 0; list < 2; list++) {
                for (; addr < end; addr++) {
                    if (*addr == 0) {
                        break;
                    }
                    if (!addr->is_valid_unicast()) {
                        goto invalid_saved;
                    }
                }
                addr = (const XnIpAddr *)settings->lease_dns;
                end = addr + sizeof(settings->lease_dns) /
                                 sizeof(settings->lease_dns[0]);
            }
            LARGE_INTEGER now;
            KeQuerySystemTime(&now);
            if (now.QuadPart < settings->lease_saved.QuadPart ||
                now.QuadPart >= settings->lease_saved.QuadPart +
                                    (__int64)settings->lease_seconds *
                                        FILETIME_UNITS_PER_SECOND) {
                goto expired_saved;
            }
            DWORD left =
                settings->lease_seconds -
                (DWORD)((now.QuadPart - settings->lease_saved.QuadPart) /
                        FILETIME_UNITS_PER_SECOND);
            if (left < params.dhcp_saved_lease_min_hours * SECONDS_PER_HOUR) {
                goto expired_saved;
            }
            // apply the RFC 2131 defaults for T1 and T2 to the remaining lease
            // time
            lease_tick = ticks;
            lease_t1 = left / 2;
            lease_t2 = left * 7 / 8;
            lease_seconds = left;
            lease_addr = settings->lease_addr;
            lease_mask = settings->lease_mask;
            dhcp_server = settings->lease_server;
            memcpy(lease_gateways, settings->lease_gateways,
                   sizeof(lease_gateways));
            if (!(addressing_flags & ADDRESSING_STATIC_DNS)) {
                memcpy(lease_dns, settings->lease_dns, sizeof(lease_dns));
            }
            addressing_flags |= ADDRESSING_SAVED_LEASE;
        }
    }
    addressing_set_state(ADDRESSING_DHCP, 0);
    return 0;
invalid_saved:
    network_status |= XN_STATUS_DHCP_LEASE_INVALID;
    addressing_set_state(ADDRESSING_DHCP, 0);
    return 0;
expired_saved:
    network_status |= XN_STATUS_DHCP_LEASE_EXPIRED;
    addressing_set_state(ADDRESSING_DHCP, 0);
    return 0;
}

void XnStack::addressing_give_up(DWORD status)
{
    BYTE state = addressing_state;
    // @bug logic: ADDRESSING_DHCP_RENEWING holds its address as the states
    // here do, but is left out. a DHCPNAK while renewing leaves the refused
    // address, its routes and its gateways in use at ADDRESSING_NONE, with
    // no timer to renew it
    if (state == ADDRESSING_STATIC_DONE || state == ADDRESSING_DHCP_BOUND ||
        state == ADDRESSING_DHCP_REBINDING || state == ADDRESSING_PPP_UP) {
        addressing_reset();
    } else {
        network_status |= status;
        if (state == ADDRESSING_PPP_AUTH) {
            network_status |=
                XN_STATUS_TROUBLESHOOT | XN_STATUS_PPP_AUTH_FAILED;
        }
    }
    addressing_set_state(ADDRESSING_NONE, 0);
}

void XnStack::dhcp_recv(XnPacket *packet, XnUdpHeader *udp, UINT size)
{
    if (size < offsetof(XnDhcpMsg, options)) {
        return;
    }
    const XnDhcpMsg *msg =
        (const XnDhcpMsg *)((BYTE *)udp + sizeof(XnUdpHeader));
    if (NTOHL(msg->xid) != dhcp_xid) {
        return;
    }
    if (memcmp(msg->chaddr, enet_addr, ENET_ADDR_SIZE)) {
        return;
    }
    if (msg->op != BOOTP_REPLY || msg->htype != BOOTP_HTYPE_ETHERNET ||
        msg->hlen != ENET_ADDR_SIZE || msg->cookie != DHCP_COOKIE) {
        network_status |= XN_STATUS_DHCP_BAD_REPLY;
        return;
    }
    const BYTE *type;
    if (!msg->find_option(size, DHCP_OPT_MESSAGE_TYPE, 1, FALSE, &type, 0)) {
        network_status |= XN_STATUS_DHCP_BAD_TYPE;
        return;
    }
    if (*type != DHCP_OFFER && *type != DHCP_ACK && *type != DHCP_NAK) {
        network_status |= XN_STATUS_DHCP_BAD_TYPE;
        return;
    }
    const XnIpAddr *server;
    if (!msg->find_option(size, DHCP_OPT_SERVER_ID, sizeof(XnIpAddr), FALSE,
                          (const BYTE **)&server, 0)) {
        network_status |= XN_STATUS_DHCP_BAD_SERVER;
        return;
    }
    if (!server->is_valid_unicast()) {
        network_status |= XN_STATUS_DHCP_BAD_SERVER;
        return;
    }
    if (*type == DHCP_NAK) {
        BYTE state = addressing_state;
        if (state != ADDRESSING_DHCP_INIT_REBOOT &&
            state != ADDRESSING_DHCP_REQUEST &&
            state != ADDRESSING_DHCP_RENEWING &&
            state != ADDRESSING_DHCP_REBINDING) {
            network_status |= XN_STATUS_DHCP_NAK_UNEXPECTED;
            return;
        }
        network_status |= XN_STATUS_DHCP_NAK_RECEIVED;
        // @hack redundant: the second branch tests state again. a bare else
        // covers the remaining cases
        if (state == ADDRESSING_DHCP_INIT_REBOOT ||
            state == ADDRESSING_DHCP_REQUEST) {
            addressing_flags &= ~ADDRESSING_SAVED_LEASE;
            lease_addr = 0;
            dhcp_server = 0;
            addressing_set_state(ADDRESSING_DHCP_DISCOVER, 0);
        } else if (state == ADDRESSING_DHCP_RENEWING ||
                   state == ADDRESSING_DHCP_REBINDING) {
            addressing_give_up(0);
        }
        return;
    }
    if (addressing_state != ADDRESSING_STATIC_INFORM &&
        !msg->yiaddr.is_valid_unicast()) {
        network_status |= XN_STATUS_DHCP_BAD_ADDR;
        return;
    }
    if (*type == DHCP_OFFER) {
        if (addressing_state != ADDRESSING_DHCP_DISCOVER) {
            network_status |= XN_STATUS_DHCP_OFFER_UNEXPECTED;
            return;
        }
        network_status |= XN_STATUS_DHCP_OFFER_RECEIVED;
        lease_addr = msg->yiaddr;
        dhcp_server = *server;
        addressing_flags &= ~ADDRESSING_SAVED_LEASE;
        // DHCPREQUEST keeps the offer's transaction, so this takes back the 1
        // that addressing_set_state adds
        dhcp_xid--;
        addressing_set_state(ADDRESSING_DHCP_REQUEST, 0);
        return;
    }
    BYTE state = addressing_state;
    if (state != ADDRESSING_DHCP_INIT_REBOOT &&
        state != ADDRESSING_DHCP_REQUEST && state != ADDRESSING_DHCP_RENEWING &&
        state != ADDRESSING_DHCP_REBINDING &&
        state != ADDRESSING_STATIC_INFORM) {
        network_status |= XN_STATUS_DHCP_ACK_UNEXPECTED;
        return;
    }
    const DWORD *lease_time = 0;
    const XnIpAddr *subnet_mask = 0;
    if (state != ADDRESSING_STATIC_INFORM) {
        if (!msg->find_option(size, DHCP_OPT_LEASE_TIME, sizeof(DWORD), FALSE,
                              (const BYTE **)&lease_time, 0)) {
            network_status |= XN_STATUS_DHCP_BAD_LEASE_TIME;
            return;
        }
        if (NTOHL(*lease_time) <
            params.dhcp_lease_min_minutes * SECONDS_PER_MINUTE) {
            network_status |= XN_STATUS_DHCP_BAD_LEASE_TIME;
            return;
        }
        if (!msg->find_option(size, DHCP_OPT_SUBNET_MASK, sizeof(XnIpAddr),
                              FALSE, (const BYTE **)&subnet_mask, 0) ||
            !subnet_mask->is_valid_mask()) {
            network_status |= XN_STATUS_DHCP_BAD_MASK;
            return;
        }
    }
    network_status |= XN_STATUS_DHCP_ACK_RECEIVED;
    if (addressing_state != ADDRESSING_DHCP_RENEWING &&
        addressing_state != ADDRESSING_DHCP_REBINDING) {
        // the gateways, unless the run is the static one, then the DNS servers,
        // unless the settings give them. each list takes its option's unicast
        // addresses, each once, while it has room
        XnIpAddr *list = lease_gateways;
        BYTE option = DHCP_OPT_ROUTER;
        for (;;) {
            XnIpAddr *to = list;
            UINT room = sizeof(lease_gateways) / sizeof(lease_gateways[0]);
            if (option != DHCP_OPT_ROUTER ||
                !(network_status & XN_STATUS_STATIC)) {
                memset(list, 0, sizeof(lease_gateways));
                const XnIpAddr *from;
                UINT count;
                if (msg->find_option(size, option, sizeof(XnIpAddr), TRUE,
                                     (const BYTE **)&from, &count)) {
                    count /= sizeof(XnIpAddr);
                    while (count > 0 && room > 0) {
                        if (from->is_valid_unicast()) {
                            XnIpAddr *seen = list;
                            while (seen < to && *seen != *from) {
                                seen++;
                            }
                            if (seen == to) {
                                *to++ = *from;
                                room--;
                            }
                        }
                        count--;
                        from++;
                    }
                }
                if (option == DHCP_OPT_DNS) {
                    break;
                }
            }
            if (addressing_flags & ADDRESSING_STATIC_DNS) {
                break;
            }
            list = lease_dns;
            option = DHCP_OPT_DNS;
        }
        if (addressing_state == ADDRESSING_STATIC_INFORM) {
            dhcp_server = *server;
            addressing_set_state(ADDRESSING_STATIC_DONE, 0);
            return;
        }
        lease_addr = msg->yiaddr;
        lease_mask = *subnet_mask;
    } else if (lease_addr != msg->yiaddr || lease_mask != *subnet_mask) {
        network_status |= XN_STATUS_DHCP_LEASE_CHANGED;
        return;
    }
    dhcp_server = *server;
    memcpy(dhcp_server_enet, ((XnEnetHeader *)packet->enet_header())->src,
           ENET_ADDR_SIZE);
    lease_tick = ticks;
    DWORD longest = params.dhcp_lease_days * SECONDS_PER_DAY;
    lease_seconds = NTOHL(*lease_time);
    lease_seconds = lease_seconds < longest ? lease_seconds : longest;
    // RFC 2131's defaults for T1 and T2
    lease_t1 = lease_seconds / 2;
    lease_t2 = lease_seconds * 7 / 8;
    if (addressing_state != ADDRESSING_DHCP_RENEWING &&
        addressing_state != ADDRESSING_DHCP_REBINDING) {
        // a DHCPDECLINE needs the request's transaction, so this takes back the
        // 1 that addressing_set_state adds
        dhcp_xid--;
        addressing_set_state(ADDRESSING_DHCP_PROBE_ACK, 0);
    } else {
        addressing_set_state(ADDRESSING_DHCP_BOUND, 0);
    }
}

// take a message of LCP or IPCP at packet's data. the addressing gives up when
// the peer ends the link
void XnStack::ppp_recv_control(XnPacket *packet, WORD protocol)
{
    XnPppHeader *header = (XnPppHeader *)packet->data;
    if (packet->size < sizeof(XnPppHeader)) {
        return;
    }
    UINT size = NTOHS(header->length);
    if (size < sizeof(XnPppHeader) || size > packet->size) {
        return;
    }
    packet->size = (WORD)size;
    if (addressing_state < ADDRESSING_PPP_LCP) {
        return;
    }
    if (header->code == PPP_CODE_TERMINATE_REQUEST ||
        header->code == PPP_CODE_CODE_REJECT ||
        header->code == PPP_CODE_PROTOCOL_REJECT) {
        addressing_give_up(XN_STATUS_TROUBLESHOOT | XN_STATUS_PPP_ENDED);
        return;
    }
    if (protocol == PPP_PROTO_LCP) {
        if (header->code == PPP_CODE_ECHO_REPLY ||
            header->code == PPP_CODE_DISCARD_REQUEST) {
            return;
        }
        if (header->code == PPP_CODE_ECHO_REQUEST) {
            // the reply is the request with the stack's magic number
            if (size >= sizeof(XnPppHeader) + sizeof(ppp_magic) &&
                lcp_state == PPP_STATE_OPENED) {
                ppp_send(PPP_PROTO_LCP, PPP_CODE_ECHO_REPLY, header->id,
                         &ppp_magic, sizeof(ppp_magic),
                         (BYTE *)(header + 1) + sizeof(ppp_magic),
                         size - (sizeof(XnPppHeader) + sizeof(ppp_magic)), 0, 0,
                         0, 0, 0, 0, 0);
            }
            return;
        }
    }
    if (header->code >= PPP_CODE_CONFIGURE_REQUEST &&
        header->code <= PPP_CODE_CONFIGURE_REJECT) {
        BYTE *negotiation =
            protocol == PPP_PROTO_LCP ? &lcp_state : &ipcp_state;
        if (*negotiation == PPP_STATE_CLOSED) {
            return;
        }
        BOOL reject = FALSE;
        BOOL nak = FALSE;
        BYTE *options = (BYTE *)(header + 1);
        BYTE *option = options;
        UINT left = size - sizeof(XnPppHeader);
        while (left > 0) {
            if (left < PPP_OPTION_HEAD_SIZE ||
                option[1] < PPP_OPTION_HEAD_SIZE || option[1] > left) {
                return;
            }
            UINT length = option[1];
            UINT answer =
                ppp_option_take(option, protocol, header->code, 0, FALSE);
            if (answer == PPP_OPTION_MALFORMED) {
                return;
            }
            if (answer == PPP_OPTION_REJECT) {
                reject = TRUE;
            } else if (answer == PPP_OPTION_NAK) {
                nak = TRUE;
            }
            option += length;
            left -= length;
        }
        if (header->code == PPP_CODE_CONFIGURE_REQUEST) {
            // the peer starts LCP over
            if (addressing_state == ADDRESSING_PPP_AUTH) {
                ppp_set_phase(ADDRESSING_PPP_LCP);
            }
            network_status |= XN_STATUS_PPP_REQUEST_RECEIVED;
            if (!reject && !nak) {
                option = options;
                left = size - sizeof(XnPppHeader);
                while (left > 0) {
                    BYTE length = option[1];
                    ppp_option_take(option, protocol, header->code, 0, TRUE);
                    option += length;
                    left -= length;
                }
                network_status |= XN_STATUS_PPP_ACK_SENT;
                ppp_send(protocol, PPP_CODE_CONFIGURE_ACK, header->id, options,
                         size - sizeof(XnPppHeader), 0, 0, 0, 0, 0, 0, 0, 0, 0);
                if (*negotiation == PPP_STATE_OPENED) {
                    return;
                }
                if (*negotiation == PPP_STATE_ACK_RCVD) {
                    *negotiation = PPP_STATE_OPENED;
                    ppp_set_phase(addressing_state == ADDRESSING_PPP_LCP
                                      ? ADDRESSING_PPP_AUTH
                                      : ADDRESSING_PPP_UP);
                } else {
                    *negotiation = PPP_STATE_ACK_SENT;
                }
                return;
            }
            if (*negotiation == PPP_STATE_OPENED) {
                return;
            }
            // a reject lists, in place, the options the stack doesn't take
            BYTE *out;
            if (reject) {
                option = options;
                left = size - sizeof(XnPppHeader);
                out = option;
                while (left > 0) {
                    BYTE length = option[1];
                    if (ppp_option_take(option, protocol, header->code, 0,
                                        FALSE) == PPP_OPTION_REJECT) {
                        memcpy(out, option, length);
                        out += length;
                    }
                    option += length;
                    left -= length;
                }
                network_status |= XN_STATUS_PPP_REJECT_SENT;
                ppp_send(protocol, PPP_CODE_CONFIGURE_REJECT, header->id,
                         options, (UINT)(out - options), 0, 0, 0, 0, 0, 0, 0, 0,
                         0);
                if (*negotiation == PPP_STATE_ACK_SENT) {
                    *negotiation = PPP_STATE_REQ_SENT;
                }
                return;
            }

            // a nak gives the value the stack asks for, once for each type
            BYTE asked[PPP_OPTIONS_SIZE];
            option = options;
            left = size - sizeof(XnPppHeader);
            out = asked;
            while (left > 0) {
                BYTE length = option[1];
                BOOL repeated = FALSE;
                for (BYTE *each = asked; each < out; each += each[1]) {
                    if (each[0] == option[0]) {
                        repeated = TRUE;
                        break;
                    }
                }
                if (!repeated) {
                    ppp_option_take(option, protocol, header->code, &out, TRUE);
                }
                option += length;
                left -= length;
            }
            network_status |= XN_STATUS_PPP_NAK_SENT;
            ppp_send(protocol, PPP_CODE_CONFIGURE_NAK, header->id, asked,
                     (UINT)(out - asked), 0, 0, 0, 0, 0, 0, 0, 0, 0);
            if (*negotiation == PPP_STATE_ACK_SENT) {
                *negotiation = PPP_STATE_REQ_SENT;
            }
            return;
        }
        // the answer to the stack's request. one with an option the stack
        // doesn't take is dropped
        if (header->id != ppp_id || *negotiation == PPP_STATE_OPENED ||
            reject || nak) {
            return;
        }
        ppp_id = ppp_id_next++;
        addressing_retries = 0;
        option = options;
        left = size - sizeof(XnPppHeader);
        while (left > 0) {
            BYTE length = option[1];
            ppp_option_take(option, protocol, header->code, 0, TRUE);
            option += length;
            left -= length;
        }
        if (header->code == PPP_CODE_CONFIGURE_ACK) {
            network_status |= XN_STATUS_PPP_ACK_RECEIVED;
            if (*negotiation == PPP_STATE_ACK_SENT) {
                *negotiation = PPP_STATE_OPENED;
                ppp_set_phase(addressing_state == ADDRESSING_PPP_LCP
                                  ? ADDRESSING_PPP_AUTH
                                  : ADDRESSING_PPP_UP);
                return;
            }
            if (*negotiation == PPP_STATE_REQ_SENT) {
                *negotiation = PPP_STATE_ACK_RCVD;
                return;
            }
            *negotiation = PPP_STATE_REQ_SENT;
        } else {
            network_status |= header->code == PPP_CODE_CONFIGURE_NAK
                                  ? XN_STATUS_PPP_NAK_RECEIVED
                                  : XN_STATUS_PPP_REJECT_RECEIVED;
            if (*negotiation == PPP_STATE_ACK_RCVD) {
                *negotiation = PPP_STATE_REQ_SENT;
            }
        }
        ppp_send_configure_request();
    } else if (addressing_state < ADDRESSING_PPP_UP) {
        ppp_send(protocol, PPP_CODE_CODE_REJECT, ppp_id_next++, header,
                 packet->size, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    }
}

// take PAP's answer, or CHAP's challenge or verdict, at packet's data. CHAP's
// messages are taken in IPCP's phase and once PPP is up too
void XnStack::ppp_recv_auth(XnPacket *packet, WORD protocol)
{
    XnPppHeader *header = (XnPppHeader *)packet->data;
    WORD received = packet->size;
    if (received < sizeof(XnPppHeader)) {
        network_status |= XN_STATUS_PPP_AUTH_MALFORMED;
        return;
    }
    UINT size = NTOHS(header->length);
    if (size < sizeof(XnPppHeader) || size > received) {
        network_status |= XN_STATUS_PPP_AUTH_MALFORMED;
        return;
    }
    packet->size = (WORD)size;
    BOOL pap = (ppp_flags & PPPF_AUTH_PAP) != 0;
    BOOL chap = (ppp_flags & PPPF_AUTH_CHAP) != 0;
    BYTE state = addressing_state;
    if (state < ADDRESSING_PPP_AUTH || (state > ADDRESSING_PPP_AUTH && !chap)) {
        return;
    }
    if (pap != (protocol == PPP_PROTO_PAP)) {
        return;
    }
    UINT user_length = strlen(ppp_user);
    UINT password_length = strlen(ppp_password);
    if (chap) {
        if (header->code == CHAP_CODE_SUCCESS) {
            goto success;
        }
        if (header->code == CHAP_CODE_FAILURE) {
            goto failure;
        }
        if (header->code != CHAP_CODE_CHALLENGE) {
            return;
        }
        // the value's size, then the value
        BYTE *challenge = (BYTE *)(header + 1);
        if (size < sizeof(XnPppHeader) + 1 ||
            size < sizeof(XnPppHeader) + 1 + challenge[0]) {
            network_status |= XN_STATUS_PPP_AUTH_MALFORMED;
            return;
        }
        XnMd5Context md5;
        xnet_md5_init(&md5);
        xnet_md5_update(&md5, &header->id, sizeof(header->id));
        if (password_length > 0) {
            xnet_md5_update(&md5, (BYTE *)ppp_password, password_length);
        }
        if (challenge[0] > 0) {
            xnet_md5_update(&md5, challenge + 1, challenge[0]);
        }
        xnet_md5_final(&md5);
        // @hack type: store the digest size in the last byte of bits_high,
        // just before digest, to make one buffer of both. a separate byte
        // could hold the size
        BYTE *value = (BYTE *)&md5.bits_high + sizeof(md5.bits_high) - 1;
        *value = sizeof(md5.digest);
        ppp_send(PPP_PROTO_CHAP, CHAP_CODE_RESPONSE, header->id, value,
                 1 + sizeof(md5.digest), ppp_user, user_length, 0, 0, 0, 0, 0,
                 0, 0);
        return;
    }
    if (header->code == PAP_CODE_ACK) {
    success:
        if (state == ADDRESSING_PPP_AUTH) {
            ppp_set_phase(ADDRESSING_PPP_IPCP);
        }
    } else if (header->code == PAP_CODE_NAK) {
    failure:
        addressing_give_up(XN_STATUS_TROUBLESHOOT | XN_STATUS_PPP_AUTH_FAILED);
    }
}

void XnStack::ppp_keepalive()
{
    if (addressing_state != ADDRESSING_PPP_UP) {
        return;
    }
    DWORD echo_ticks = params.ppp_echo_seconds * TICKS_PER_SECOND;
    DWORD now = ticks;
    if (ppp_recv_tick + echo_ticks >= now) {
        return;
    }
    if (ppp_recv_tick + params.ppp_timeout_tens * (10 * TICKS_PER_SECOND) <
        now) {
        addressing_give_up(0);
    } else if (ppp_echo_tick + echo_ticks < now) {
        ppp_send(PPP_PROTO_LCP, PPP_CODE_ECHO_REQUEST, ppp_id_next++,
                 &ppp_magic, sizeof(ppp_magic), 0, 0, 0, 0, 0, 0, 0, 0, 0);
        ppp_echo_tick = now;
    }
}

#define AUTOIP_MASK 0x0000ffff // 255.255.0.0, in network order

// the addressing's timer: send again in the state, or once its tries are
// spent, move on as the state says
void XnStack::addressing_timer_fire(XnTimer *timer)
{
    BYTE state = addressing_state;
    switch (state) {
    case ADDRESSING_STATIC:
        if (addressing_flags & ADDRESSING_EXPLICIT) {
            addressing_set_state(ADDRESSING_STATIC_PROBE, 0);
        } else if (addressing_flags & ADDRESSING_STATIC_DNS) {
            addressing_set_state(ADDRESSING_STATIC_DONE, 0);
        } else {
            addressing_set_state(ADDRESSING_STATIC_INFORM, 0);
        }
        break;
    case ADDRESSING_STATIC_PROBE:
        if (addressing_retries < params.arp_retries) {
            goto retry;
        }
        if (lease_gateways[0]) {
            addressing_set_state(ADDRESSING_STATIC_PROBE_GATEWAY, 0);
        } else if (addressing_flags & ADDRESSING_STATIC_DNS) {
            addressing_set_state(ADDRESSING_STATIC_DONE, 0);
        } else {
            addressing_set_state(ADDRESSING_STATIC_INFORM, 0);
        }
        break;
    case ADDRESSING_STATIC_PROBE_GATEWAY:
        if (addressing_retries < params.arp_retries) {
            goto retry;
        }
        network_status |=
            XN_STATUS_TROUBLESHOOT | XN_STATUS_STATIC_GATEWAY_SILENT;
        addressing_set_state((addressing_flags & ADDRESSING_STATIC_DNS)
                                 ? ADDRESSING_STATIC_DONE
                                 : ADDRESSING_STATIC_INFORM,
                             0);
        break;
    case ADDRESSING_STATIC_INFORM:
        if (addressing_retries < params.dhcp_inform_retries) {
            goto retry;
        }
        addressing_set_state(ADDRESSING_STATIC_DONE, 0);
        break;
    case ADDRESSING_DHCP:
        addressing_set_state((addressing_flags & ADDRESSING_SAVED_LEASE)
                                 ? ADDRESSING_DHCP_PROBE_LEASE
                                 : ADDRESSING_DHCP_DISCOVER,
                             0);
        break;
    case ADDRESSING_DHCP_INIT_REBOOT:
        if (addressing_retries < params.dhcp_init_retries) {
            goto retry;
        }
        addressing_set_state(ADDRESSING_DHCP_DISCOVER, 0);
        break;
    case ADDRESSING_DHCP_DISCOVER:
        if (addressing_retries < params.dhcp_discover_retries) {
            goto retry;
        }
        if (addressing_flags & ADDRESSING_SAVED_LEASE) {
            network_status |= XN_STATUS_LEASE_UNCONFIRMED;
            addressing_set_state(ADDRESSING_DHCP_BOUND, 0);
        } else if (params.startup.cfgFlags & XNET_STARTUP_AUTOIP_AFTER_DHCP) {
            addressing_set_state(ADDRESSING_AUTOIP, 0);
        } else {
            network_status |= XN_STATUS_TROUBLESHOOT | XN_STATUS_NO_ANSWER;
            addressing_set_state(ADDRESSING_NONE, 0);
        }
        break;
    case ADDRESSING_DHCP_REQUEST:
        if (addressing_retries >= params.dhcp_request_retries) {
            goto discover;
        }
    retry:
        addressing_set_state(addressing_state, 1);
        break;
    case ADDRESSING_DHCP_PROBE_LEASE:
        if ((addressing_flags & ADDRESSING_EXPLICIT) &&
            addressing_retries < params.arp_retries) {
            goto retry;
        }
        addressing_set_state(ADDRESSING_DHCP_INIT_REBOOT, 0);
        break;
    case ADDRESSING_DHCP_PROBE_ACK:
        if ((addressing_flags & ADDRESSING_EXPLICIT) &&
            addressing_retries < params.arp_retries) {
            goto retry;
        }
        addressing_set_state(ADDRESSING_DHCP_BOUND, 0);
        break;
    case ADDRESSING_DHCP_BOUND:
        addressing_set_state(ADDRESSING_DHCP_RENEWING, 0);
        break;
    case ADDRESSING_DHCP_RENEWING:
        if (ticks < lease_tick + lease_t2 * TICKS_PER_SECOND) {
            goto retry;
        }
        addressing_set_state(ADDRESSING_DHCP_REBINDING, 0);
        break;
    case ADDRESSING_DHCP_REBINDING:
        if (ticks < lease_tick + lease_seconds * TICKS_PER_SECOND) {
            goto retry;
        }
        addressing_give_up(0);
        break;
    case ADDRESSING_DHCP_DECLINE:
        addressing_flags &= ~ADDRESSING_SAVED_LEASE;
    discover:
        lease_addr = 0;
        dhcp_server = 0;
        addressing_set_state(ADDRESSING_DHCP_DISCOVER, 0);
        break;
    case ADDRESSING_PPPOE:
        ppp_set_phase(ADDRESSING_PPPOE_PADI);
        break;
    case ADDRESSING_PPPOE_PADI:
        if (addressing_retries < params.pppoe_discovery_retries) {
            goto retry;
        }
        // a scan ends with what it found
        if ((addressing_flags & ADDRESSING_PPPOE_SCAN) &&
            pppoe_discovery->ac_count) {
            addressing_set_state(ADDRESSING_NONE, 0);
        } else {
            addressing_give_up(XN_STATUS_TROUBLESHOOT | XN_STATUS_NO_ANSWER);
        }
        break;
    case ADDRESSING_PPPOE_PADR:
        if (addressing_retries < params.pppoe_request_retries) {
            goto retry;
        }
        addressing_set_state(ADDRESSING_PPPOE_PADI, 0);
        break;
    case ADDRESSING_PPP_LCP:
    case ADDRESSING_PPP_AUTH:
    case ADDRESSING_PPP_IPCP:
        if (addressing_retries >= params.ppp_retries) {
            addressing_give_up(XN_STATUS_TROUBLESHOOT | XN_STATUS_NO_ANSWER);
            break;
        }
        // RFC 1661 requires the peer to acknowledge the retransmitted request
        if (state == ADDRESSING_PPP_LCP) {
            if (lcp_state == PPP_STATE_ACK_RCVD) {
                lcp_state = PPP_STATE_REQ_SENT;
            }
        } else if (state == ADDRESSING_PPP_IPCP) {
            if (ipcp_state == PPP_STATE_ACK_RCVD) {
                ipcp_state = PPP_STATE_REQ_SENT;
            }
        }
        goto retry;
    case ADDRESSING_AUTOIP:
        lease_gateways[0] = 0;
        dhcp_server = 0;
        addressing_attempts = 0;
        lease_mask = AUTOIP_MASK;
        addressing_set_state(ADDRESSING_AUTOIP_PROBE, 0);
        break;
    case ADDRESSING_AUTOIP_PROBE:
        if (addressing_retries < params.autoip_probes) {
            goto retry;
        }
        addressing_set_state(ADDRESSING_AUTOIP_ANNOUNCE, 0);
        break;
    case ADDRESSING_AUTOIP_ANNOUNCE:
        // @hack spelling: reverse the test and put the retry after it. the test
        // could follow the AUTOIP_PROBE form
        if (addressing_retries >= params.autoip_probes) {
            addressing_set_state(ADDRESSING_AUTOIP_DONE, 0);
            break;
        }
        goto retry;
    case ADDRESSING_AUTOIP_WAIT:
        addressing_set_state(ADDRESSING_AUTOIP_PROBE, 0);
        break;
    }
}

void XnStack::pppoe_recv(XnPacket *packet, UINT type)
{
    if (addressing_state < ADDRESSING_PPPOE ||
        (packet->flags & PKTF_BROADCAST)) {
        return;
    }
    XnEnetHeader *enet = (XnEnetHeader *)packet->enet_header();
    XnPppoeHeader *pppoe = (XnPppoeHeader *)packet->data;
    UINT size = packet->size;
    if (type != ENET_TYPE_PPPOE_SESSION &&
        type != ENET_TYPE_PPPOE_SESSION_3COM) {
        BYTE code = pppoe->code;
        if (code != PPPOE_CODE_PADO && code != PPPOE_CODE_PADS) {
            if (code == PPPOE_CODE_PADT && pppoe_session &&
                pppoe_session == pppoe->session) {
                addressing_give_up(XN_STATUS_TROUBLESHOOT |
                                   XN_STATUS_PPPOE_PADT_RECEIVED);
            }
            return;
        }
        BOOL offer = code == PPPOE_CODE_PADO;
        if ((offer && addressing_state != ADDRESSING_PPPOE_PADI) ||
            (!offer && addressing_state != ADDRESSING_PPPOE_PADR)) {
            return;
        }
        if (offer && pppoe_saved_session &&
            !memcmp(pppoe_saved_ac, enet->src, ENET_ADDR_SIZE)) {
            // the session's Ethernet type is one above the discovery's
            pppoe_terminate(enet->src, HTONS((WORD)(NTOHS((WORD)type) + 1)),
                            pppoe_saved_session);
            pppoe_saved_session = 0;
        }
        network_status |= offer ? XN_STATUS_PPPOE_PADO_RECEIVED
                                : XN_STATUS_PPPOE_PADS_RECEIVED;
        if ((pppoe->code == PPPOE_CODE_PADO && pppoe->session) ||
            (pppoe->code == PPPOE_CODE_PADS && !pppoe->session)) {
            network_status |= XN_STATUS_PPPOE_BAD_SESSION;
            return;
        }
        BYTE *tags = (BYTE *)(pppoe + 1);
        BYTE *at = tags;
        UINT left = size - sizeof(*pppoe);
        XnPppoeTag *ac_name = 0;
        XnPppoeTag *service = 0;
        XnPppoeTag *host_uniq = 0;
        XnPppoeTag *cookie = 0;
        XnPppoeTag *relay = 0;
        UINT tag_length;
        UINT service_length = strlen(pppoe_service);
        while (left > 0) {
            if (left < PPPOE_TAG_HEADER_SIZE) {
                network_status |= XN_STATUS_PPPOE_BAD_TAGS;
                return;
            }
            XnPppoeTag *tag = (XnPppoeTag *)at;
            // @hack spelling: data is set before the tag length test. tag->data
            // could replace it at its use
            BYTE *data = at + PPPOE_TAG_HEADER_SIZE;
            tag_length = NTOHS(tag->length);
            left -= PPPOE_TAG_HEADER_SIZE;
            if (tag_length > left) {
                network_status |= XN_STATUS_PPPOE_BAD_TAGS;
                return;
            }
            left -= tag_length;
            if (tag->type == 0) {
                break;
            }
            if (tag->type == PPPOE_TAG_HOST_UNIQ) {
                if (tag_length != sizeof(dhcp_xid)) {
                    network_status |= XN_STATUS_PPPOE_BAD_TAGS;
                    return;
                }
                if (!host_uniq) {
                    host_uniq = tag;
                }
            } else if (offer) {
                // select the last tag matching the configured service. with no
                // service configured, take the first named tag or the last tag
                // if all names are empty
                if (tag->type == PPPOE_TAG_SERVICE_NAME) {
                    if ((!service_length &&
                         (!service || NTOHS(service->length) == 0)) ||
                        (service_length &&
                         pppoe_names_equal(pppoe_service, service_length,
                                           (const char *)data, tag_length))) {
                        service = tag;
                    }
                } else if (tag->type == PPPOE_TAG_AC_NAME) {
                    if (!ac_name) {
                        ac_name = tag;
                    }
                } else if (tag->type == PPPOE_TAG_AC_COOKIE) {
                    if (!cookie) {
                        cookie = tag;
                    }
                } else if (tag->type == PPPOE_TAG_RELAY_SESSION_ID) {
                    if (!relay) {
                        relay = tag;
                    }
                }
            }
            at = (BYTE *)tag + tag_length + PPPOE_TAG_HEADER_SIZE;
        }
        if (!host_uniq) {
            network_status |= XN_STATUS_PPPOE_NO_HOST_UNIQ;
            return;
        }
        if (*(DWORD *)host_uniq->data != dhcp_xid) {
            return;
        }
        if (offer) {
            if (!service) {
                network_status |= XN_STATUS_PPPOE_NO_SERVICE;
                return;
            }
            if (!ac_name) {
                network_status |= XN_STATUS_PPPOE_NO_AC_NAME;
                return;
            }
            const char *name = (const char *)ac_name->data;
            UINT name_length = NTOHS(ac_name->length);
            UINT wanted_length = strlen(pppoe_ac_name);
            if (wanted_length &&
                !pppoe_names_equal(pppoe_ac_name, wanted_length, name,
                                   name_length)) {
                network_status |= XN_STATUS_PPPOE_OTHER_AC;
                return;
            }
            if (addressing_flags & ADDRESSING_PPPOE_SCAN) {
                // a scan records each access concentrator once, with its
                // services, and asks none for a session
                XnPppoeAcInfo *info = (XnPppoeAcInfo *)pppoe_discovery->data;
                for (UINT count = pppoe_discovery->ac_count; count > 0;
                     count--, info++) {
                    if (pppoe_names_equal(name, name_length, info->name,
                                          strlen(info->name))) {
                        return;
                    }
                }
                memcpy(info->name, name,
                       name_length > sizeof(info->name) - 1
                           ? sizeof(info->name) - 1
                           : name_length);
                at = tags;
                left = size - sizeof(*pppoe);
                while (left > 0) {
                    if (left < PPPOE_TAG_HEADER_SIZE) {
                        break;
                    }
                    XnPppoeTag *tag = (XnPppoeTag *)at;
                    // @hack spelling: data is set before the tag length test.
                    // tag->data could replace it at its use
                    BYTE *data = at + PPPOE_TAG_HEADER_SIZE;
                    tag_length = NTOHS(tag->length);
                    left -= PPPOE_TAG_HEADER_SIZE;
                    if (tag_length > left) {
                        break;
                    }
                    left -= tag_length;
                    if (!tag->type) {
                        break;
                    }
                    if (tag->type == PPPOE_TAG_SERVICE_NAME) {
                        info->services[info->service_count] =
                            info->service_names[info->service_count];
                        memcpy(info->services[info->service_count], data,
                               tag_length > sizeof(info->service_names[0]) - 1
                                   ? sizeof(info->service_names[0]) - 1
                                   : tag_length);
                        if (++info->service_count ==
                            sizeof(info->services) /
                                sizeof(info->services[0])) {
                            break;
                        }
                    }
                    at = (BYTE *)tag + tag_length + PPPOE_TAG_HEADER_SIZE;
                }
                UINT found = pppoe_discovery->ac_count + 1;
                pppoe_discovery->ac_count = found;
                if (found == params.pppoe_ac_max) {
                    addressing_set_state(ADDRESSING_NONE, 0);
                }
                return;
            }
            // the PADR sends back these tags of the offer
            UINT service_size = NTOHS(service->length) + PPPOE_TAG_HEADER_SIZE;
            UINT cookie_size =
                cookie ? NTOHS(cookie->length) + PPPOE_TAG_HEADER_SIZE : 0;
            UINT relay_size =
                relay ? NTOHS(relay->length) + PPPOE_TAG_HEADER_SIZE : 0;
            UINT total = service_size + cookie_size + relay_size;
            pool_free(pppoe_discovery);
            pppoe_discovery = (XnPppoeDiscovery *)pool_alloc(
                total + offsetof(XnPppoeDiscovery, data), 'JTEN');
            if (!pppoe_discovery) {
                return;
            }
            pppoe_discovery->size = total;
            // @hack redundant: service_size tested, though it holds at least
            // the tag's header
            if (service_size > 0) {
                memcpy(pppoe_discovery->data, service, service_size);
            }
            if (cookie_size > 0) {
                memcpy(pppoe_discovery->data + service_size, cookie,
                       cookie_size);
            }
            if (relay_size > 0) {
                memcpy(pppoe_discovery->data + service_size + cookie_size,
                       relay, relay_size);
            }
            memcpy(pppoe_ac, enet->src, ENET_ADDR_SIZE);
            addressing_set_state(ADDRESSING_PPPOE_PADR, 0);
            return;
        }
        pppoe_session = pppoe->session;
        pppoe_type = (addressing_flags & ADDRESSING_PPPOE_3COM)
                         ? ENET_TYPE_PPPOE_SESSION_3COM
                         : ENET_TYPE_PPPOE_SESSION;
        addressing_flags |= ADDRESSING_UNSAVED;
        if (logon_event) {
            KeSetEvent(logon_event, EVENT_INCREMENT, FALSE);
        }
        pool_free(pppoe_discovery);
        pppoe_discovery = 0;
        ppp_set_phase(ADDRESSING_PPP_LCP);
        return;
    }
    if (pppoe->code != PPPOE_CODE_SESSION ||
        size < sizeof(XnPppoeSessionHeader)) {
        return;
    }
    // a frame of any other session is answered with that session's end
    if (!pppoe_session) {
        pppoe_terminate(enet->src, (WORD)type, pppoe->session);
        return;
    }
    if (memcmp(enet->src, pppoe_ac, ENET_ADDR_SIZE)) {
        pppoe_terminate(enet->src, (WORD)type, pppoe->session);
        return;
    }
    if (pppoe_type != (WORD)type) {
        pppoe_terminate(enet->src, (WORD)type, pppoe->session);
        return;
    }
    if (pppoe_session != pppoe->session) {
        pppoe_terminate(enet->src, (WORD)type, pppoe->session);
        return;
    }
    ppp_recv_tick = ticks;
    packet->flags |= PKTF_PPPOE;
    packet->size = (WORD)(size - sizeof(XnPppoeSessionHeader));
    packet->data = (BYTE *)pppoe + sizeof(XnPppoeSessionHeader);
    WORD *protocol = (WORD *)(pppoe + 1);
    if (*protocol == PPP_PROTO_IP) {
        if (addressing_state == ADDRESSING_PPP_UP) {
            packet->flags = (packet->flags & ~PKTF_TYPE_MASK) | PKTF_TYPE_IP;
            ip_recv(packet);
        }
    } else if (*protocol == PPP_PROTO_LCP || *protocol == PPP_PROTO_IPCP) {
        ppp_recv_control(packet, *protocol);
    } else if (*protocol == PPP_PROTO_PAP || *protocol == PPP_PROTO_CHAP) {
        ppp_recv_auth(packet, *protocol);
    } else if (lcp_state == PPP_STATE_OPENED) {
        ppp_send(PPP_PROTO_LCP, PPP_CODE_PROTOCOL_REJECT, ppp_id_next++,
                 protocol, sizeof(*protocol), packet->data, packet->size, 0, 0,
                 0, 0, 0, 0, 0);
    }
}

NTSTATUS XnStack::addressing_init()
{
    addressing_timer.init(&XnStack::addressing_timer_fire);
    dhcp_xid = random_dword();
    return STATUS_SUCCESS;
}
