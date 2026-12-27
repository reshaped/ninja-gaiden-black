// shared foundation of every stack layer: packets and their queues, DPC level,
// the checksum, digests and checks of security messages
#ifndef XNET_BASE_H
#define XNET_BASE_H
#include <string.h>
#include <windef.h>
#include <xboxkrnl.h>

#include "xboxkrnl/memory.h"
#include "xboxkrnl/thread.h"
#include "xnet/wire.h"

// single inheritance keeps a pointer to a member of the stack to one word
class __single_inheritance XnStack;
struct XnPacket;
struct XnSecMsgHeader;

#define POOL_UNIT 32 // bytes. a block of the stack's pool is whole units
// the lists of the pool's free blocks, one for each size in units. the last
// also holds every larger block
#define POOL_LISTS 6

// called once a packet is sent or dropped. it frees the packet or keeps it
typedef void (XnStack::*XnPacketCompletionRoutine)(XnPacket *packet);

// a packet's kind, in the low 3 bits of its flags. it is 0 for a frame that is
// not IP's. the kinds from PKTF_TYPE_ESP on are the security's, and end in an
// ESP trailer
#define PKTF_TYPE_IP 1
#define PKTF_TYPE_TCP 2
#define PKTF_TYPE_UDP 3
#define PKTF_TYPE_ESP 4 // a control message
#define PKTF_TYPE_ESP_TCP 5
#define PKTF_TYPE_ESP_UDP 6
#define PKTF_TYPE_ESP_VDP 7 // encrypted data, then voice data as it is
#define PKTF_TYPE_MASK 7

#define PKTF_ALLOCATED 0x8 // set by packet_alloc. nothing tests it
#define PKTF_PAD_MASK 0x70 // the bytes of padding that end the ESP data
#define PKTF_PAD_SHIFT 4
// set for a VDP packet with both data and voice data. the byte just before its
// ESP trailer then holds the encrypted data's size, in units of
// ESP_BLOCK_SIZE
#define PKTF_VDP_LENGTH 0x80
// the size of the ESP data and its padding, in units of ESP_BLOCK_SIZE
#define PKTF_DATA_MASK 0xff00
#define PKTF_DATA_SHIFT 8
#define PKTF_PORTS_MASK 0x30000 // a PKT_PORTS_ mode
#define PKTF_PORTS_SHIFT 16
#define PKTF_POOL_ALLOC 0x40000 // from the stack's pool, not the kernel's
#define PKTF_PPPOE 0x80000 // a PPPoE session's header comes before data
#define PKTF_PPPOE_SHIFT 19
#define PKTF_IPOPT_MASK 0xf00000 // the IP options, in units of 4 bytes
#define PKTF_IPOPT_SHIFT 20
#define PKTF_BROADCAST 0x1000000 // it came to Ethernet's broadcast address
#define PKTF_BROADCAST_SHIFT 24
#define PKTF_LOOPBACK 0x2000000 // the console sent it to itself
#define PKTF_FRAME 0x4000000 // its Ethernet header is written
#define PKTF_XMIT_FIRST 0x8000000 // it goes ahead of the packets waiting
#define PKTF_INSECURE 0x10000000 // it may go outside the security
// it crosses a page, so the adapter sends it from two descriptors
#define PKTF_XMIT_SPLIT 0x20000000
#define PKTF_XMIT_SPLIT_SHIFT 29
// it is over the send rate. ip_xmit clears the flag and drops the packet
#define PKTF_DROP 0x80000000
// the flags of a sent packet that enet_xmit_pump puts back once IP has received
// it under PKTF_LOOPBACK
#define PKTF_LOOPBACK_SAVE 0x3fff7

// how a packet of the security carries its two ports. a mode's value is the
// bytes it gives each
#define PKT_PORTS_NONE 0 // both are PKT_PORTS_BASE
#define PKT_PORTS_BYTE 1 // each less PKT_PORTS_BASE, at most 255
#define PKT_PORTS_WORD 2 // each whole, in network order
#define PKT_PORTS_BASE 1000

#define ESP_BLOCK_SIZE 8 // the cipher's block
#define ESP_PADDED_SIZE(size)                                                  \
    (((size) + ESP_BLOCK_SIZE - 1) & ~(ESP_BLOCK_SIZE - 1))
#define ESP_TRAILER_SIZE 12
// the bytes of XnTcpHeaderTail that a packet of the security carries, which
// stop at its checksum
#define ESP_TCP_CARRIED_SIZE 12

// a packet. XnStack::packet_alloc makes it, with room between this record and
// data for the Ethernet header and a PPPoE session's
struct XnPacket {
    // past the Ethernet header, and past a PPPoE session's under PKTF_PPPOE
    BYTE *data;
    WORD size; // the bytes from data on
    WORD esp_seq_high; // the half of the sequence the ESP trailer leaves out
    DWORD flags; // PKTF_ flags
    XnPacket *next; // in an XnPacketQueue
    XnPacketCompletionRoutine complete;

    UINT type()
    {
        return flags & PKTF_TYPE_MASK;
    }
    BOOL is_esp()
    {
        return type() >= PKTF_TYPE_ESP;
    }
    __forceinline BOOL is_tcp()
    {
        return type() == PKTF_TYPE_TCP || type() == PKTF_TYPE_ESP_TCP;
    }
    __forceinline BOOL is_udp()
    {
        return type() == PKTF_TYPE_UDP || type() == PKTF_TYPE_ESP_UDP;
    }
    // the bytes of the ESP data's padding
    UINT pad_length()
    {
        return (flags & PKTF_PAD_MASK) >> PKTF_PAD_SHIFT;
    }
    // the bytes of the ESP data, its padding included
    UINT data_length()
    {
        return (flags & PKTF_DATA_MASK) >> (PKTF_DATA_SHIFT - 3);
    }
    UINT port_mode()
    {
        return (flags & PKTF_PORTS_MASK) >> PKTF_PORTS_SHIFT;
    }
    UINT ip_options_length()
    {
        return (flags & PKTF_IPOPT_MASK) >> (PKTF_IPOPT_SHIFT - 2);
    }
    // the bytes of the whole frame
    UINT enet_length()
    {
        return size +
               ((flags >> PKTF_PPPOE_SHIFT) & 1) *
                   sizeof(XnPppoeSessionHeader) +
               ENET_HEADER_SIZE;
    }

    BYTE *enet_header(); // where the frame begins
    BYTE *ip_body(); // where the IP header and its options end
    // where the UDP, TCP or ESP header ends. TCP's options count as data
    BYTE *transport_body();
    // where a VDP packet's voice data begins
    BYTE *voice_data();
    // where TCP's header goes on past its ports. the security carries that part
    // just ahead of the ESP trailer
    BYTE *tcp_header_tail();
    // write the ports, in network order. a packet of the security carries them
    // as its port_mode says, which must be xnet_port_mode's for them
    void set_ports(WORD src_port, WORD dst_port);
    // measure the parts of a packet of the security, in the order they lie.
    // *data_size gets the size of the encrypted data, with the *pad_size bytes
    // of padding that end it. *carried gets the size of the ports and TCP's
    // header, whose first *overlap bytes lie in the padding. *vdp_size gets the
    // size of a VDP packet's voice data, PKTF_VDP_LENGTH's byte included, and 0
    // for any other packet. *next_header gets the SPI's first byte. *vdp_length
    // gets PKTF_VDP_LENGTH's byte where the packet has one. next_header and
    // vdp_length may be null
    void esp_layout(UINT *data_size, UINT *pad_size, UINT *overlap,
                    UINT *carried, UINT *vdp_size, BYTE *next_header,
                    BYTE *vdp_length);
};

// packets linked through their next. a packet is on one queue at most
struct XnPacketQueue {
    XnPacket *head; // null when the queue is empty
    XnPacket *tail;

    BOOL is_empty()
    {
        return head == 0;
    }
    XnPacket *first()
    {
        return head;
    }
    void insert_head(XnPacket *packet);
    void insert_tail(XnPacket *packet);
    XnPacket *remove_head(); // the queue must not be empty
    // take packet off, if it is on the queue
    void remove(XnPacket *packet);
    // move other's packets ahead of this queue's. other must not be empty, and
    // is left empty
    void prepend(XnPacketQueue *other);
    // empty the queue, calling each packet's completion routine
    void complete(XnStack *stack);
    // empty the queue, freeing each packet without its completion routine
    void discard(XnStack *stack);
};

// hold the processor at DPC level for a scope. the stack's timers and DPCs run
// at that level, so code below it holds a scope while it changes the stack
class XnDpcScope
{
    KIRQL irql; // the level to go back to

  public:
    XnDpcScope()
    {
        irql = KeRaiseIrqlToDpcLevel();
    }
    ~XnDpcScope()
    {
        KfLowerIrql(irql);
    }
};

// pass a variable for handle. the macro overwrites it with an event pointer and
// the caller must release the reference. a null handle or a handle to another
// object type returns null
// @hack link: replacing the macro with a __forceinline function taking the
// address of handle moves ip_recv_fragment
#define EVENT_FROM_HANDLE(handle)                                              \
    ((handle) != 0 && ObReferenceObjectByHandle((handle), ExEventObjectType,   \
                                                &(handle)) == 0                \
         ? (PKEVENT)(handle)                                                   \
         : 0)

// take size zeroed bytes from the kernel's pool. it returns null when the pool
// has no room
__forceinline void *sys_alloc_zeroed(UINT size, DWORD tag)
{
    void *mem = ExAllocatePoolWithTag(size, tag);
    if (mem) {
        memset(mem, 0, size);
    }
    return mem;
}

// @asm abi: read through fs. KeGetCurrentPrcb reads the same word with
// __readfsdword. inlining KeGetCurrentPrcb moves that read ahead of the
// register saves in the caller
__inline KPRCB *xnet_current_prcb(void)
{
    // clang-format off
    __asm mov eax, fs:[0x20]
    // clang-format on
}

extern "C" {

// add cb bytes at data to a ones' complement sum, which starts at 0. it returns
// the sum folded to 16 bits, in network order as the bytes are. a header's
// checksum is its sum inverted. only sum's low 16 bits count
DWORD __stdcall xnet_checksum(DWORD sum, const void *data, UINT cb);
// the sum over bytes that hold their own checksum, when it is right
#define XNET_CHECKSUM_VALID 0xffff

// these take buffers one after another as one message. a buffer of size 0 may
// be null. a digest is cut to its first digest_size bytes, at most
// XC_SERVICE_DIGEST_SIZE

void __stdcall xnet_sha_digest(const BYTE *data1, UINT size1, const BYTE *data2,
                               UINT size2, const BYTE *data3, UINT size3,
                               BYTE *digest, UINT digest_size);
void __stdcall xnet_hmac_digest(const BYTE *key, UINT key_size,
                                const BYTE *data1, UINT size1,
                                const BYTE *data2, UINT size2, BYTE *digest,
                                UINT digest_size);
// return whether digest is the buffers' HMAC
BOOL __stdcall xnet_hmac_verify(const BYTE *key, UINT key_size,
                                const BYTE *data1, UINT size1,
                                const BYTE *data2, UINT size2,
                                const BYTE *digest, UINT digest_size);

// whether size bytes of options are whole records, each at least as long as its
// header
BOOL __stdcall xnet_options_valid(const BYTE *options, UINT size);
// the first option of type, or null. options must pass xnet_options_valid
const XnSecMsgHeader *__stdcall xnet_options_find(const BYTE *options,
                                                  UINT size, WORD type);
// whether to refuse a peer's public Diffie-Hellman value, for one below 2 or
// above the prime less 2. value is DH_VALUE_SIZE bytes, the least significant
// first
BOOL __stdcall xnet_dh_value_is_bad(const BYTE *value);
// the PKT_PORTS_ mode for two ports in network order
DWORD __stdcall xnet_port_mode(WORD src_port, WORD dst_port);
}

#endif
