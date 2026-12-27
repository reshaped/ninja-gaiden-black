// IPv4 addresses, ports and host to network byte order conversion
#ifndef XNET_ADDR_H
#define XNET_ADDR_H
#include <stdlib.h>
#include <windef.h>

// these are inline. Winsock's htons is a call
#define HTONS(w) _byteswap_ushort(w)
#define NTOHS(w) _byteswap_ushort(w)
#define HTONL(dw) _byteswap_ulong(dw)
#define NTOHL(dw) _byteswap_ulong(dw)

#define IPADDR_LOOPBACK 0x0100007f // 127.0.0.1
#define IPADDR_BROADCAST 0xffffffff
// system link packets use 0.0.0.1 as the source address and, except for
// broadcasts, as the destination
#define IPADDR_SYSTEM_LINK 0x01000000

// an IPv4 address in network order. value's lowest byte is the address's first,
// the 127 of 127.0.0.1
struct XnIpAddr {
    DWORD value;

    XnIpAddr()
    {
    }
    XnIpAddr(DWORD from)
    {
        value = from;
    }
    operator DWORD() const
    {
        return value;
    }
    // whether the address is 0.x.y.z but not 0.0.0.0. security associations
    // have such addresses, and IPADDR_SYSTEM_LINK is one
    BOOL is_secure() const
    {
        return value != 0 && (value & 0xff) == 0;
    }
    BOOL is_class_a() const
    {
        return (value & 0x80) == 0;
    }
    BOOL is_class_b() const
    {
        return (value & 0xc0) == 0x80;
    }
    BOOL is_class_c() const
    {
        return (value & 0xe0) == 0xc0;
    }
    BOOL is_multicast() const
    {
        return (value & 0xf0) == 0xe0;
    }
    BOOL is_loopback() const
    {
        return (value & 0xff) == 0x7f;
    }

    // its class's mask, which is 240.0.0.0 for multicast and 0 for class E
    XnIpAddr default_mask() const;
    // whether a single host can have the address: it isn't 0.x.y.z, loopback,
    // multicast or broadcast
    BOOL is_valid_unicast() const;
    // whether the address is a subnet mask, with every 1 bit ahead of every 0
    // bit. 0.0.0.0 counts as one
    BOOL is_valid_mask() const
    {
        DWORD inverse = ~NTOHL(value);
        return (inverse & (inverse + 1)) == 0;
    }
};

// a port in network order
struct XnIpPort {
    WORD value;

    XnIpPort()
    {
    }
    XnIpPort(WORD from)
    {
        value = from;
    }
    operator WORD() const
    {
        return value;
    }
};

#endif
