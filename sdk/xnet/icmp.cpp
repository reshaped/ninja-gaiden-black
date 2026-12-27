// ICMP: the echo requests the console answers and the redirects it takes

#include <string.h>
#include <windef.h>
#include "xnet/section.h"
#include "xnet/addr.h"
#include "xnet/addressing/addressing.h"
#include "xnet/base.h"
#include "xnet/stack.h"
#include "xnet/wire.h"

#define ICMP_ECHO_REPLY 0
#define ICMP_REDIRECT 5
#define ICMP_ECHO 8

#define ICMP_REDIRECT_NET 0
#define ICMP_REDIRECT_HOST 1
#define ICMP_REDIRECT_TOSNET 2
#define ICMP_REDIRECT_TOSHOST 3

// bytes quoted by a redirect after the original IP header
#define ICMP_QUOTED_DATA_SIZE 8

#define ICMP_ECHO_DATA_MAX 64

struct XnIcmpHeader {
    BYTE type;
    BYTE code; // for a redirect, an ICMP_REDIRECT_ code
    WORD checksum;
    XnIpAddr gateway; // a redirect's. an echo has its id and sequence here
};

void XnStack::icmp_recv(XnPacket *packet, XnIpHeader *ip, BYTE *data, UINT size)
{
    XnIcmpHeader *icmp = (XnIcmpHeader *)data;
    if (size < sizeof(XnIcmpHeader)) {
        return;
    }
    if (xnet_checksum(0, icmp, size) != XNET_CHECKSUM_VALID) {
        return;
    }
    if (packet->flags & (PKTF_LOOPBACK | PKTF_BROADCAST)) {
        return;
    }
    if (icmp->type == ICMP_REDIRECT && addressing_state != ADDRESSING_PPP_UP &&
        (icmp->code == ICMP_REDIRECT_NET || icmp->code == ICMP_REDIRECT_HOST ||
         icmp->code == ICMP_REDIRECT_TOSNET ||
         icmp->code == ICMP_REDIRECT_TOSHOST)) {
        size -= sizeof(XnIcmpHeader);
        // @hack redundant: test size twice and quoted_header_size against 0.
        // one test each of size and version_length is enough
        if (size < sizeof(XnIpHeader)) {
            return;
        }
        XnIpHeader *quoted = (XnIpHeader *)(icmp + 1);
        UINT quoted_header_size =
            (quoted->version_length & IP_VERSION_MASK) == IP_VERSION_4
                ? (quoted->version_length & IP_HEADER_LENGTH_MASK) *
                      IP_HEADER_LENGTH_UNIT
                : 0;
        if (quoted_header_size == 0 ||
            size < quoted_header_size + ICMP_QUOTED_DATA_SIZE ||
            quoted_header_size != sizeof(XnIpHeader)) {
            return;
        }
        route_redirect(quoted->dst, ip->src, icmp->gateway);
        return;
    }
    if (icmp->type == ICMP_ECHO && (addressing_flags & ADDRESSING_ICMP_ECHO)) {
        if (!ip->src.is_valid_unicast()) {
            return;
        }
        UINT options_size = (ip->version_length & IP_HEADER_LENGTH_MASK) *
                                IP_HEADER_LENGTH_UNIT -
                            sizeof(XnIpHeader);
        if (options_size > 0) {
            return;
        }
        if (size > sizeof(XnIcmpHeader) + ICMP_ECHO_DATA_MAX) {
            return;
        }
        XnPacket *reply_packet =
            packet_alloc('kTEN', PKTF_INSECURE | PKTF_POOL_ALLOC | PKTF_TYPE_IP,
                         size, 0, 0, 0);
        if (reply_packet == 0) {
            return;
        }
        // @hack redundant: memcpy takes the request IP header along with the
        // message although only the message needs copying
        XnIpHeader *reply_ip = (XnIpHeader *)reply_packet->data;
        memcpy(reply_ip, ip, sizeof(XnIpHeader) + size);
        XnIcmpHeader *reply = (XnIcmpHeader *)(reply_ip + 1);
        reply->type = ICMP_ECHO_REPLY;
        reply->checksum = 0;
        reply->checksum = ~xnet_checksum(0, reply, size);
        ip_send(reply_packet, ip->src, IPPROTO_ICMP, 0);
    }
}
