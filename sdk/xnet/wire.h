// the headers of a frame as they lie on the wire: Ethernet, PPPoE, IP, UDP,
// TCP and the security's ESP. their words and addresses are in network order,
// and so are the constants for them
#ifndef XNET_WIRE_H
#define XNET_WIRE_H
#include <windef.h>

#include "xnet/addr.h"

#define ENET_ADDR_SIZE 6
#define ENET_HEADER_SIZE 14
// the 802.2 SNAP header follows the Ethernet header in an 802.3 frame. its
// final two bytes identify the frame type
#define ENET_SNAP_SIZE 8

#define ENET_TYPE_IP 0x0008
#define ENET_TYPE_ARP 0x0608
#define ENET_TYPE_PPPOE_DISCOVERY 0x6388
#define ENET_TYPE_PPPOE_SESSION 0x6488
// 3Com's older types for the same frames
#define ENET_TYPE_PPPOE_DISCOVERY_3COM 0x123c
#define ENET_TYPE_PPPOE_SESSION_3COM 0x133c

struct XnEnetHeader {
    BYTE dst[ENET_ADDR_SIZE];
    BYTE src[ENET_ADDR_SIZE];
    WORD type; // an ENET_TYPE_
};

// addr is a BYTE pointer to an Ethernet address
#define ENET_ADDR_IS_ZERO(addr)                                                \
    (*(DWORD *)(addr) == 0 && *(WORD *)((addr) + 4) == 0)
#define ENET_ADDR_IS_BROADCAST(addr)                                           \
    (*(DWORD *)(addr) == 0xffffffff && *(WORD *)((addr) + 4) == 0xffff)
// @hack spelling: each setter stores a DWORD and a WORD, as the tests read
// them. one memset could fill the address
#define ENET_ADDR_SET_ZERO(addr)                                               \
    (*(DWORD *)(addr) = 0, *(WORD *)((addr) + 4) = 0)
#define ENET_ADDR_SET_BROADCAST(addr)                                          \
    (*(DWORD *)(addr) = 0xffffffff, *(WORD *)((addr) + 4) = 0xffff)
// in the first byte of a multicast or broadcast address
#define ENET_ADDR_GROUP 0x01

#define PPPOE_VER_TYPE 0x11
#define PPPOE_CODE_SESSION 0x00
#define PPPOE_CODE_PADI 0x09
#define PPPOE_CODE_PADO 0x07
#define PPPOE_CODE_PADR 0x19
#define PPPOE_CODE_PADS 0x65
#define PPPOE_CODE_PADT 0xa7

struct XnPppoeHeader {
    BYTE ver_type; // PPPOE_VER_TYPE
    BYTE code; // a PPPOE_CODE_
    WORD session;
    WORD length; // of what follows the header
};

#define PPP_PROTO_IP 0x2100
#define PPP_PROTO_LCP 0x21c0
#define PPP_PROTO_PAP 0x23c0
#define PPP_PROTO_CHAP 0x23c2
#define PPP_PROTO_IPCP 0x2180

// a session frame header: the PPPoE header, then the PPP protocol
struct XnPppoeSessionHeader : XnPppoeHeader {
    WORD protocol; // a PPP_PROTO_
};

#define IPPROTO_ICMP 1

// XnIpHeader's version_length
#define IP_VERSION_MASK 0xf0
#define IP_HEADER_LENGTH_MASK 0x0f // in units of IP_HEADER_LENGTH_UNIT
#define IP_VERSION_4 0x40
#define IP_HEADER_LENGTH_UNIT 4 // bytes

// IPv4's header, without its options
struct XnIpHeader {
    BYTE version_length;
    BYTE tos;
    WORD length; // of the whole datagram
    WORD id;
    WORD fragment; // 3 bits of flags, then the offset in units of 8 bytes
    BYTE ttl;
    BYTE protocol; // an IPPROTO_
    WORD checksum;
    XnIpAddr src;
    XnIpAddr dst;

    // header_size counts the options
    const BYTE *payload(UINT header_size) const
    {
        return (const BYTE *)this + header_size;
    }
};

// what UDP's and TCP's checksums cover ahead of their own header
struct XnPseudoHeader {
    XnIpAddr src;
    XnIpAddr dst;
    BYTE zero;
    BYTE protocol;
    WORD length; // of the UDP or TCP header and its data
};

struct XnUdpHeader {
    XnIpPort src_port;
    XnIpPort dst_port;
    WORD length; // with the header
    WORD checksum; // 0 for none
};

// what follows the IP header in a packet of the security
struct XnEspHeader {
    XnUdpHeader udp;
    // the secure address by which the receiver knows the sender, or 0 in a
    // broadcast. a secure address begins with a 0 byte, so on the wire that
    // byte carries XnPacket::esp_layout's next_header instead. where all 4
    // bytes are 0, a message of the key exchange follows
    DWORD spi;
};

#define TCP_FIN 0x01
#define TCP_SYN 0x02
#define TCP_RST 0x04
#define TCP_PSH 0x08
#define TCP_ACK 0x10
#define TCP_URG 0x20
#define TCP_HEADER_SIZE 20
// the header_length for a TCP header of size bytes, which is rounded up to a
// multiple of 4
#define TCP_HEADER_LENGTH(size) ((((size) + 3) >> 2) << 4)
// the bytes of a TCP header whose header_length is length
#define TCP_HEADER_LENGTH_SIZE(length) (((length) >> 2) & 0x3c)

// TCP's header past its ports. a packet of the security carries its ports as
// XnPacket::port_mode says, then only the fields here ahead of checksum
struct XnTcpHeaderTail {
    DWORD seq;
    DWORD ack;
    BYTE header_length; // in units of 4 bytes, in the high 4 bits
    BYTE flags; // TCP_ flags
    WORD window;
    WORD checksum;
    WORD urgent;
};

// TCP's header, without its options
struct XnTcpHeader {
    WORD src_port;
    WORD dst_port;
    XnTcpHeaderTail tail;
};

#endif
