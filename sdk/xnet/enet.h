// the ARP cache's entries, and the routine for frames of other types
#ifndef XNET_ENET_H
#define XNET_ENET_H
#include <windef.h>

#include "xnet/addr.h"
#include "xnet/base.h"

#define ARP_ENTRIES 64
// each address has ARP_ADDR_ENTRIES consecutive slots starting at the address
// modulo ARP_HASH. the final cache slot is unused
#define ARP_ADDR_ENTRIES 5
#define ARP_HASH (ARP_ENTRIES - ARP_ADDR_ENTRIES)

// an entry's states
#define ARP_STATE_FREE 0
#define ARP_STATE_VALID 1
#define ARP_STATE_FAILED 2 // no station answered
// it waits for an answer. ARP_STATE_PENDING + n has n more requests to send
#define ARP_STATE_PENDING 3

// what XnStack::arp_lookup does for an address not in the cache
#define ARP_FIND 0 // return null
#define ARP_ADD 1 // add an entry for the caller to fill
#define ARP_RESOLVE 2 // add an entry, and send its first request

#define ARP_OP_REQUEST 0x0100 // network order
#define ARP_OP_REPLY 0x0200 // network order

// an IP address and its station
struct XnArpEntry {
    XnIpAddr addr; // 0 in a free entry
    // the tick at which the entry's state times out. a pending entry then sends
    // again or fails, and any other is freed
    DWORD tick;
    XnPacketQueue waiting; // packets to send once a station answers
    BYTE enet_addr[ENET_ADDR_SIZE];
    WORD state; // an ARP_STATE_
};

// it takes a frame of a type the stack doesn't, from its Ethernet header on
typedef void(__stdcall *XnEnetRecvRoutine)(BYTE *frame, UINT size);

#endif
