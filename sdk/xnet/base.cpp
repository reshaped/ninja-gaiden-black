// what every layer of the stack builds on: its parameters, pool, random stream,
// clock and timers, packets and their queues, and the digests

#include <stddef.h>
#include <string.h>
#include <windef.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include "xnet/section.h"
#include "xnet/addr.h"
#include "xnet/base.h"
#include "xnet/ip/dh.h"
#include "xnet/ip/keyex.h"
#include "xnet/sock/socket.h"
#include "xnet/stack.h"
#include "xnet/time.h"
#include "xnet/timer.h"
#include "xnet/wire.h"
#include "xnet/xnet.h"

// the header of a block of the pool, padded to one unit, so that a header plus
// n is the header n units on. a busy block's bytes begin at link. the pool
// begins and ends with a busy block of one unit, so that every block between
// has a neighbour on either side
struct XnPoolHeader {
    BYTE slack; // its bytes past the size asked for. nothing reads it
    BYTE busy;
    WORD tag; // the high half of the last tag it was taken under
    WORD units; // the block's size
    WORD units_prev; // the size of the block before
    LIST_ENTRY link; // on its pool list while it is free
    BYTE pad_10[POOL_UNIT - 0x10];
};

// each list but the last holds free blocks of one size, its index plus 1 in
// units. the last holds every larger block
#define POOL_LIST_LAST (POOL_LISTS - 1)
#define POOL_EXACT_UNITS_MOST (POOL_LISTS - 1)

static __inline UINT pool_list(WORD units)
{
    return units <= POOL_EXACT_UNITS_MOST ? units - 1 : POOL_LIST_LAST;
}

extern "C" {
extern const XnParams xnet_params_default = {
#include "xnet/base/xnet_params_default.inc"
};
extern const XnParams xnet_params_min = {
#include "xnet/base/xnet_params_min.inc"
};
extern const XnParams xnet_params_max = {
#include "xnet/base/xnet_params_max.inc"
};
}

void XnPacketQueue::insert_head(XnPacket *packet)
{
    packet->next = head;
    if (packet->next == 0) {
        tail = packet;
    }
    head = packet;
}

void XnPacketQueue::insert_tail(XnPacket *packet)
{
    if (tail) {
        tail->next = packet;
    } else {
        head = packet;
    }
    tail = packet;
    packet->next = 0;
}

XnPacket *XnPacketQueue::remove_head()
{
    XnPacket *packet = head;
    head = packet->next;
    // @hack spelling: only the nonempty queue path clears next. the clear could
    // run on every path
    if (head == 0) {
        tail = 0;
    } else {
        packet->next = 0;
    }
    return packet;
}

void XnPacketQueue::remove(XnPacket *packet)
{
    XnPacket **link = &head;
    XnPacket *prev = 0;
    XnPacket *at;
    while ((at = *link) != 0) {
        if (at == packet) {
            *link = at->next;
            // @hack redundant: the separate reset of tail on an empty queue
            // duplicates the test below, where prev is null
            if (head == 0) {
                tail = 0;
            } else if (tail == at) {
                tail = prev;
            }
            break;
        }
        link = &at->next;
        prev = at;
    }
}

void XnStack::timer_set(XnTimer *timer, DWORD tick)
{
    if (timer->link.Flink) {
        RemoveEntryList(&timer->link);
        timer->link.Flink = 0;
    }
    timer->tick = tick;
    // @hack spelling: use tick < TIMER_INFINITE to exclude TIMER_INFINITE. !=
    // also excludes it
    if (tick < TIMER_INFINITE) {
        if (IsListEmpty(&timers) ||
            tick <= CONTAINING_RECORD(timers.Flink, XnTimer, link)->tick) {
            InsertHeadList(&timers, &timer->link);
        } else {
            // the timer goes after those that run out no later
            XnTimer *prev = CONTAINING_RECORD(timers.Blink, XnTimer, link);
            while (tick < prev->tick) {
                prev = CONTAINING_RECORD(prev->link.Blink, XnTimer, link);
            }
            timer->link.Flink = prev->link.Flink;
            timer->link.Blink = &prev->link;
            prev->link.Flink->Blink = &timer->link;
            prev->link.Flink = &timer->link;
        }
    }
}

DWORD XnStack::timer_set_within(XnTimer *timer, DWORD delay)
{
    DWORD tick = ticks + delay;
    if (tick < timer->tick) {
        timer_set(timer, tick);
    }
    return tick;
}

void __stdcall xnet_sha_digest(const BYTE *data1, UINT size1, const BYTE *data2,
                               UINT size2, const BYTE *data3, UINT size3,
                               BYTE *digest, UINT digest_size)
{
    BYTE context[XC_SHA_CONTEXT_SIZE];
    BYTE full[XC_SERVICE_DIGEST_SIZE];
    XcSHAInit(context);
    if (size1 > 0) {
        XcSHAUpdate(context, data1, size1);
    }
    if (size2 > 0) {
        XcSHAUpdate(context, data2, size2);
    }
    if (size3 > 0) {
        XcSHAUpdate(context, data3, size3);
    }
    XcSHAFinal(context, full);
    memcpy(digest, full, digest_size);
}

void __stdcall xnet_hmac_digest(const BYTE *key, UINT key_size,
                                const BYTE *data1, UINT size1,
                                const BYTE *data2, UINT size2, BYTE *digest,
                                UINT digest_size)
{
    BYTE full[XC_SERVICE_DIGEST_SIZE];
    XcHMAC(key, key_size, data1, size1, data2, size2, full);
    memcpy(digest, full, digest_size);
}

BOOL __stdcall xnet_hmac_verify(const BYTE *key, UINT key_size,
                                const BYTE *data1, UINT size1,
                                const BYTE *data2, UINT size2,
                                const BYTE *digest, UINT digest_size)
{
    BYTE full[XC_SERVICE_DIGEST_SIZE];
    XcHMAC(key, key_size, data1, size1, data2, size2, full);
    return memcmp(digest, full, digest_size) == 0;
}

BOOL __stdcall xnet_options_valid(const BYTE *options, UINT size)
{
    while (size > 0) {
        const XnSecMsgHeader *option = (const XnSecMsgHeader *)options;
        if (size < sizeof(*option) || option->length < sizeof(*option) ||
            size < option->length) {
            return FALSE;
        }
        size -= option->length;
        options += option->length;
    }
    return TRUE;
}

const XnSecMsgHeader *__stdcall xnet_options_find(const BYTE *options,
                                                  UINT size, WORD type)
{
    while (size > 0) {
        const XnSecMsgHeader *option = (const XnSecMsgHeader *)options;
        if (option->type == type) {
            return option;
        }
        size -= option->length;
        options += option->length;
    }
    return 0;
}

#define DH_WORDS (sizeof(xnet_dh_prime) / sizeof(DWORD))

BOOL __stdcall xnet_dh_value_is_bad(const BYTE *value)
{
    // the generator is 2, so its bytes past the first are zeros
    if (value[0] <= 1 && memcmp(value + 1, xnet_dh_generator + 1,
                                sizeof(xnet_dh_generator) - 1) == 0) {
        return TRUE;
    }
    const DWORD *prime = (const DWORD *)xnet_dh_prime + DH_WORDS - 1;
    const DWORD *word = (const DWORD *)value + DH_WORDS - 1;
    for (; prime > (const DWORD *)xnet_dh_prime; prime--, word--) {
        if (*prime != *word) {
            return *prime < *word;
        }
    }
    return *word >= *prime - 1;
}

void *XnStack::pool_alloc(UINT size, ULONG tag)
{
    UINT requested = size;
    size = (offsetof(XnPoolHeader, link) + size + POOL_UNIT - 1) / POOL_UNIT;
    XnDpcScope dpc;
    XnPoolHeader *block;
    void *mem;
    // @hack spelling: successful searches jump to found and a failed one goes
    // on to done. each loop could break, with a test after the loops
    if (size <= POOL_EXACT_UNITS_MOST) {
        for (UINT i = size - 1; i <= POOL_LIST_LAST; i++) {
            if (!IsListEmpty(&pool_lists[i])) {
                block =
                    CONTAINING_RECORD(pool_lists[i].Flink, XnPoolHeader, link);
                goto found;
            }
        }
    } else {
        LIST_ENTRY *last = &pool_lists[POOL_LIST_LAST];
        for (LIST_ENTRY *at = last->Flink; at != last; at = at->Flink) {
            block = CONTAINING_RECORD(at, XnPoolHeader, link);
            // @hack type: narrow size from UINT to WORD here and again when
            // advancing to rest
            if ((WORD)size <= block->units) {
                goto found;
            }
        }
    }
    mem = 0;
    goto done;
found:
    RemoveEntryList(&block->link);
    if (block->units > size) {
        XnPoolHeader *rest = block + (WORD)size;
        UINT rest_units = block->units - size;
        block->units = (WORD)size;
        rest->units = (WORD)rest_units;
        rest->units_prev = (WORD)size;
        rest->tag = block->tag;
        rest->busy = FALSE;
        InsertHeadList(&pool_lists[pool_list((WORD)rest_units)], &rest->link);
        (rest + rest->units)->units_prev = (WORD)rest_units;
    }
    block->busy = TRUE;
    block->tag = (WORD)(tag >> 16);
    block->slack = (BYTE)(size * POOL_UNIT - requested);
    mem = &block->link;
done:
    return mem;
}

void *XnStack::pool_alloc_zeroed(UINT size, ULONG tag)
{
    void *mem = pool_alloc(size, tag);
    if (mem) {
        memset(mem, 0, size);
    }
    return mem;
}

void XnStack::pool_free(void *mem)
{
    if (mem == 0) {
        return;
    }
    XnPoolHeader *block = CONTAINING_RECORD(mem, XnPoolHeader, link);
    XnDpcScope dpc;
    WORD units = block->units;
    XnPoolHeader *prev = block - block->units_prev;
    block->busy = FALSE;
    if (!prev->busy) {
        RemoveEntryList(&prev->link);
        prev->units += units;
        block = prev;
    }
    XnPoolHeader *next = block + block->units;
    if (!next->busy) {
        RemoveEntryList(&next->link);
        block->units += next->units;
    }
    if (block->units != units) {
        (block + block->units)->units_prev = block->units;
    }
    InsertHeadList(&pool_lists[pool_list(block->units)], &block->link);
}

#define RANDOM_DISCARDED 256 // RC4's first bytes, which are weak

void XnStack::random_init(XnInitParams *init)
{
    BYTE entropy[512];
    BYTE key[XC_SERVICE_DIGEST_SIZE];
    UINT size = xnet_entropy_gather(entropy, sizeof(entropy));
    xnet_sha_digest((BYTE *)&init->seed, sizeof(init->seed),
                    (BYTE *)&init->time, sizeof(init->time), entropy, size, key,
                    sizeof(key));
    XcRC4Key(random_state, sizeof(key), key);
    XcRC4Crypt(random_state, RANDOM_DISCARDED, entropy);
    XcRC4Crypt(random_state, sizeof(init->seed), (BYTE *)&init->seed);
}

void XnStack::random_bytes(BYTE *data, UINT size)
{
    XnDpcScope dpc;
    XcRC4Crypt(random_state, size, data);
}

DWORD XnStack::random_dword()
{
    DWORD value;
    random_bytes((BYTE *)&value, sizeof(value));
    return value;
}

void XnStack::packet_free(XnPacket *packet)
{
    if (packet->flags & PKTF_POOL_ALLOC) {
        pool_free(packet);
    } else {
        ExFreePool(packet);
    }
}

BYTE *XnPacket::enet_header()
{
    return data -
           (((flags >> PKTF_PPPOE_SHIFT) & 1) ? sizeof(XnPppoeSessionHeader)
                                              : 0) -
           ENET_HEADER_SIZE;
}

BYTE *XnPacket::ip_body()
{
    return data + sizeof(XnIpHeader) + ip_options_length();
}

void XnPacket::set_ports(WORD src_port, WORD dst_port)
{
    BYTE *at = ip_body();
    if (is_esp()) {
        UINT mode = port_mode();
        if (mode == PKT_PORTS_NONE) {
            return;
        }
        // @hack spelling: read data_size first. data_length() could move
        // into the sum
        UINT data_size = data_length();
        UINT pad_size = pad_length();
        // the ports and TCP's bytes end with the padding. where the padding is
        // the shorter, they begin where it does
        UINT carried = (is_tcp() ? ESP_TCP_CARRIED_SIZE : 0) + mode * 2;
        UINT overlap = pad_size < carried ? pad_size : carried;
        at += sizeof(XnEspHeader) + data_size - overlap;
        if (mode == PKT_PORTS_BYTE) {
            at[0] = (BYTE)(NTOHS(src_port) - PKT_PORTS_BASE);
            at[1] = (BYTE)(NTOHS(dst_port) - PKT_PORTS_BASE);
            return;
        }
    }
    ((WORD *)at)[0] = src_port;
    ((WORD *)at)[1] = dst_port;
}

#define PKT_PORTS_BYTE_COUNT 0x100 // the ports PKT_PORTS_BYTE can carry

DWORD __stdcall xnet_port_mode(WORD src_port, WORD dst_port)
{
    if (src_port == HTONS(PKT_PORTS_BASE) &&
        dst_port == HTONS(PKT_PORTS_BASE)) {
        return PKT_PORTS_NONE;
    }
    if ((WORD)((NTOHS(src_port) - PKT_PORTS_BASE) |
               (NTOHS(dst_port) - PKT_PORTS_BASE)) < PKT_PORTS_BYTE_COUNT) {
        return PKT_PORTS_BYTE;
    }
    return PKT_PORTS_WORD;
}

BYTE *XnPacket::transport_body()
{
    BYTE *body = ip_body();
    if (is_esp()) {
        return body + sizeof(XnEspHeader);
    }
    if (is_udp()) {
        return body + sizeof(XnUdpHeader);
    }
    if (is_tcp()) {
        return body + sizeof(XnTcpHeader);
    }
    return body;
}

BYTE *XnPacket::voice_data()
{
    // @hack spelling: read data_size first. data_length() could move
    // into the sum
    UINT data_size = data_length();
    UINT pad_size = pad_length();
    UINT ports = port_mode() * 2;
    UINT overlap = pad_size < ports ? pad_size : ports;
    return ip_body() + sizeof(XnEspHeader) + data_size + ports - overlap;
}

void XnPacketQueue::prepend(XnPacketQueue *other)
{
    if (tail == 0) {
        tail = other->tail;
    }
    other->tail->next = head;
    head = other->head;
    other->head = 0;
    other->tail = 0;
}

void XnPacketQueue::complete(XnStack *stack)
{
    while (!is_empty()) {
        XnPacket *packet = remove_head();
        (stack->*packet->complete)(packet);
    }
}

void XnPacketQueue::discard(XnStack *stack)
{
    while (!is_empty()) {
        stack->packet_free(remove_head());
    }
}

XnIpAddr XnIpAddr::default_mask() const
{
    if (is_class_a()) {
        return XnIpAddr(0xff);
    }
    if (is_class_b()) {
        return XnIpAddr(0xffff);
    }
    if (is_class_c()) {
        return XnIpAddr(0xffffff);
    }
    if (is_multicast()) {
        return XnIpAddr(0xf0);
    }
    return XnIpAddr(0);
}

void XnStack::timer_tick()
{
    kernel_ticks = KeTickCount;
    DWORD now = ++ticks;
    LIST_ENTRY *first;
    while ((first = timers.Flink) != &timers) {
        XnTimer *timer = CONTAINING_RECORD(first, XnTimer, link);
        if (now < timer->tick) {
            break;
        }
        RemoveEntryList(&timer->link);
        timer->link.Flink = 0;
        timer->tick = TIMER_INFINITE;
        (this->*timer->routine)(timer);
    }
    nic_timer();
    sec_assoc_sweep();
    ppp_keepalive();
}

void XnStack::timer_start()
{
    LARGE_INTEGER due;
    due.QuadPart = MS_FROM_NOW(MSEC_PER_TICK);
    KeSetTimerEx(&timer, due, MSEC_PER_TICK, &timer_dpc);
}

void XnStack::base_stop()
{
    if (!(flags & STACK_TIMER_STOPPED)) {
        if (flags & STACK_TIMER) {
            KeCancelTimer(&timer);
            KeRemoveQueueDpc(&timer_dpc);
        }
        flags_set(STACK_TIMER_STOPPED);
    }
}

void XnStack::base_term()
{
    base_stop();
    if (flags & STACK_POOL) {
        // @hack redundant: a test of pool, which STACK_POOL says isn't null
        if (pool) {
            ExFreePool(pool);
        }
        pool = 0;
        pool_end = 0;
    }
    flags_set(STACK_BASE_TERM);
}

// rounding the record to an 8-byte boundary leaves 4 spare bytes. together with
// HEADER_SPACE_DEFAULT they fit the Ethernet and PPPoE session headers
#define HEADER_SPACE_DEFAULT 20

XnPacket *XnStack::packet_alloc(ULONG tag, DWORD flags, UINT data_size,
                                UINT vdp_size, UINT header_space,
                                XnPacketCompletionRoutine complete)
{
    UINT type = flags & PKTF_TYPE_MASK;
    if (header_space == 0) {
        header_space = HEADER_SPACE_DEFAULT;
    }
    UINT size;
    UINT data_offset = size = header_space + ((sizeof(XnPacket) + 7) & ~7);
    if (type >= PKTF_TYPE_IP) {
        size += sizeof(XnIpHeader);
        if (type >= PKTF_TYPE_ESP) {
            UINT pad = ESP_PADDED_SIZE(data_size) - data_size;
            size += sizeof(XnEspHeader) + ESP_TRAILER_SIZE;
            flags |= pad << PKTF_PAD_SHIFT;
            data_size += pad;
            if (type > PKTF_TYPE_ESP) {
                UINT carried =
                    ((flags & PKTF_PORTS_MASK) >> PKTF_PORTS_SHIFT) * 2;
                if (type == PKTF_TYPE_ESP_TCP) {
                    carried += ESP_TCP_CARRIED_SIZE;
                }
                if (carried > pad) {
                    size += carried - pad;
                }
                if (type == PKTF_TYPE_ESP_VDP && vdp_size > 0) {
                    size += vdp_size;
                    if (data_size > 0) {
                        flags |= PKTF_VDP_LENGTH;
                        size++;
                    }
                }
            }
            flags |= (data_size / ESP_BLOCK_SIZE) << PKTF_DATA_SHIFT;
        } else if (type == PKTF_TYPE_UDP) {
            size += sizeof(XnUdpHeader);
        } else if (type == PKTF_TYPE_TCP) {
            size += sizeof(XnTcpHeader);
        }
    }
    size += data_size;
    XnPacket *packet;
    if (flags & PKTF_POOL_ALLOC) {
        packet = (XnPacket *)pool_alloc(size, tag);
    } else {
        packet = (XnPacket *)ExAllocatePoolWithTag(size, tag);
    }
    if (packet) {
        if (complete == 0) {
            complete = &XnStack::packet_free;
        }
        packet->data = (BYTE *)packet + data_offset;
        packet->size = (WORD)(size - data_offset);
        packet->esp_seq_high = 0;
        packet->flags = flags | PKTF_ALLOCATED;
        packet->next = 0;
        packet->complete = complete;
    }
    return packet;
}

BYTE *XnPacket::tcp_header_tail()
{
    if (is_esp()) {
        return data + size - (ESP_TCP_CARRIED_SIZE + ESP_TRAILER_SIZE);
    }
    return ip_body() + offsetof(XnTcpHeader, tail);
}

BOOL XnIpAddr::is_valid_unicast() const
{
    if (value == 0 || (value & 0xff) == 0 || value == IPADDR_BROADCAST ||
        is_multicast() || is_loopback()) {
        return FALSE;
    }
    return TRUE;
}

// the clock's DPC. context is the stack
extern "C" void __stdcall xnet_timer_dpc(KDPC *dpc, void *context, void *arg1,
                                         void *arg2)
{
    ((XnStack *)context)->timer_tick();
}

NTSTATUS XnStack::base_init(XnInitParams *init)
{
    flags_set(STACK_RANDOM);
    XnParams *settings = &params;
    *settings = xnet_params_default;
    if (init->startup &&
        (init->startup->cfgSizeOfStruct == sizeof(XNetStartupParams) ||
         init->startup->cfgSizeOfStruct == sizeof(XnParams))) {
        const BYTE *given = (const BYTE *)init->startup;
        BYTE *taken = (BYTE *)settings;
        int after = init->startup->cfgSizeOfStruct - 1;
        // @hack redundant: both valid structure sizes guarantee after >= 11
        if (after >= 0) {
            // @hack spelling: after counts down as taken advances. origin is
            // the negated address of settings, so origin + (UINT)taken gives
            // the byte offset. one increasing index could replace this
            // calculation and the countdown
            UINT origin = 0U - (UINT)settings;
            for (; after >= 0; after--, given++, taken++) {
                UINT offset = origin + (UINT)taken;
                BYTE value = *given;
                if (value == 0) {
                    *taken = ((const BYTE *)&xnet_params_default)[offset];
                } else if (value < ((const BYTE *)&xnet_params_min)[offset]) {
                    *taken = ((const BYTE *)&xnet_params_min)[offset];
                } else if (value > ((const BYTE *)&xnet_params_max)[offset]) {
                    *taken = ((const BYTE *)&xnet_params_max)[offset];
                } else {
                    *taken = value;
                }
            }
        }
    }
    random_init(init);
    InitializeListHead(&timers);
    KeInitializeDpc(&timer_dpc, xnet_timer_dpc, this);
    KeInitializeTimerEx(&timer, NotificationTimer);
    ticks = TICKS_START;
    kernel_ticks = KeTickCount;
    flags_set(STACK_TIMER);
    UINT pool_size = settings->startup.cfgPrivatePoolSizeInPages * PAGE_SIZE;
    XnPoolHeader *block =
        (XnPoolHeader *)ExAllocatePoolWithTag(pool_size, 'eTEN');
    if (block == 0) {
        return XN_E_NOBUFS;
    }
    pool = (BYTE *)block;
    pool_end = (BYTE *)block + pool_size;
    flags_set(STACK_POOL);
    for (int i = 0; i < POOL_LISTS; i++) {
        InitializeListHead(&pool_lists[i]);
    }
    // @hack spelling: each of the three blocks stores its fields in a different
    // order. all three could share one order
    block->units_prev = 0;
    block->busy = TRUE;
    block->tag = 'fT';
    block->slack = POOL_UNIT;
    block->units = 1;
    block++;
    WORD units = (WORD)(pool_size / POOL_UNIT - 2);
    block->tag = 0;
    block->busy = FALSE;
    block->units_prev = 1;
    block->units = units;
    InsertHeadList(&pool_lists[pool_list(units)], &block->link);
    block += block->units;
    block->busy = TRUE;
    block->tag = 'gT';
    block->slack = POOL_UNIT;
    block->units_prev = units;
    block->units = 1;
    return 0;
}
