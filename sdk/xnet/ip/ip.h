// IP's routes, and the datagrams it is putting together from fragments
#ifndef XNET_IP_IP_H
#define XNET_IP_IP_H
#include <windef.h>
#include <winnt.h>

#include "xnet/addr.h"
#include "xnet/base.h"
#include "xnet/timer.h"
#include "xnet/wire.h"

// a route to the addresses that match dst under mask, in the stack's pool
struct XnRoute {
    LIST_ENTRY link; // XnStack route list, ordered by route_add
    // the count of holders, the list included. the last to let go frees it
    LONG refs;
    WORD flags; // ROUTE_ flags
    WORD metric;
    XnIpAddr dst;
    XnIpAddr mask;
    XnIpAddr next_hop; // where a packet goes next, unless ROUTE_LOCAL is set
};

// it is off the list. a holder lets it go and looks its destination up again
#define ROUTE_DELETED 0x1
#define ROUTE_REDIRECT 0x2 // an ICMP redirect made it
// dst may be an address no single host has, as a default route's 0 is
#define ROUTE_ANY_DST 0x4
// the addresses are on the console's own network, so a packet goes straight to
// its destination
#define ROUTE_LOCAL 0x8

// the bytes from XnPacket::data to the datagram's own data in a reassembly. the
// datagram's IP header is copied to end there
#define REASSEMBLY_DATA_OFFSET (IP_HEADER_LENGTH_MASK * IP_HEADER_LENGTH_UNIT)

// a datagram being put together, on XnStack's reassemblies. its data is counted
// in units of 8 bytes, as a fragment's offset is
struct XnIpReassembly : XnPacket {
    XnTimer timer; // gives the datagram up
    XnIpAddr src;
    XnIpAddr dst;
    DWORD id_protocol; // the IP id in the high half, the protocol in the low
    // the IP header's size, 0 until the first fragment comes
    UINT header_size;
    UINT data_size; // the data's size, 0 until the last fragment comes
    UINT units_received; // the units that have come, each counted once
    // the units of data_size, 0 until the last fragment comes
    UINT units_total;
    UINT units_end; // one past the furthest unit that has come
    // a bit for each unit, set once it has come. packet_alloc makes room for
    // cfgIpFragMaxPacketDiv256 times 256 bytes' worth
    BYTE received[1];
};

#endif
