// Ethernet: the frames the stack sends, receives and captures, and ARP

#include <string.h>
#include <windef.h>
#include <xboxkrnl.h>
#include "xnet/section.h"
#include "xnet/addr.h"
#include "xnet/base.h"
#include "xnet/enet.h"
#include "xnet/stack.h"
#include "xnet/timer.h"
#include "xnet/wire.h"

// network order
#define ARP_HRD_ENET 0x0100
#define ARP_HRD_IEEE802 0x0600
#define ARP_PRO_IP 0x0008

// RFC 826 field names. packing puts spa at byte offset 14
#pragma pack(push, 1)
struct XnArpMsg {
    WORD hrd; // an ARP_HRD_
    WORD pro; // ARP_PRO_IP
    BYTE hln;
    BYTE pln;
    WORD op; // an ARP_OP_
    BYTE sha[ENET_ADDR_SIZE];
    XnIpAddr spa;
    BYTE tha[ENET_ADDR_SIZE];
    XnIpAddr tpa;
};
#pragma pack(pop)

// the capture's ring of records, which follows this header
struct XnCaptureRing {
    UINT size; // this header's bytes and the ring's
    BYTE *head; // the oldest record
    BYTE *tail; // where the next record goes
    UINT free; // the ring's bytes outside its records
};

// what goes ahead of each frame in the ring
struct XnCaptureRecord {
    UINT size; // the record's bytes and the frame's
    DWORD time; // in milliseconds from the start of the stack's clock
};

BYTE *XnStack::capture_copy(BYTE *ring, UINT size, BYTE *data, BOOL read)
{
    BYTE *start = (BYTE *)(capture + 1);
    BYTE *end = (BYTE *)capture + capture->size;
    while (size > 0) {
        UINT part = size < (UINT)(end - ring) ? size : end - ring;
        if (data) {
            if (read) {
                memcpy(data, ring, part);
            } else {
                memcpy(ring, data, part);
            }
            data += part;
        }
        ring += part;
        size -= part;
        if (ring == end) {
            ring = start;
        }
    }
    return ring;
}

void XnStack::arp_flush(BOOL discard)
{
    XnArpEntry *entry = arp_entries;
    for (int i = 0; i < ARP_ENTRIES; i++, entry++) {
        // @hack redundant: a test that complete and discard make themselves
        if (!entry->waiting.is_empty()) {
            if (discard) {
                entry->waiting.discard(this);
            } else {
                entry->waiting.complete(this);
            }
        }
    }
    arp_probe_addr = 0;
    arp_probe_target = FALSE;
    arp_last = arp_entries;
    memset(arp_entries, 0, sizeof(arp_entries));
    timer_set(&arp_timer, TIMER_INFINITE);
}

void XnStack::enet_stop()
{
    if ((flags & STACK_ENET_INIT) && !(flags & STACK_ENET_STOPPED)) {
        flags_set(STACK_ENET_STOPPED);
        KeRemoveQueueDpc(&enet_dpc);
    }
    nic_stop();
}

void XnStack::enet_queue_dpc()
{
    if (!(flags & STACK_ENET_STOPPED)) {
        KeInsertQueueDpc(&enet_dpc, 0, 0);
    }
}

void XnStack::capture_frame(XnPacket *packet, BOOL xmit)
{
    if (capture == 0) {
        return;
    }
    XnCaptureRing ring = *capture;
    BYTE *frame = packet->enet_header();
    UINT frame_size = packet->enet_length();
    UINT ring_size = ring.size - sizeof(XnCaptureRing);
    XnCaptureRecord record;
    record.time = ticks;
    record.size = frame_size + sizeof(XnCaptureRecord);
    record.time = (record.time - TICKS_START) * MSEC_PER_TICK +
                  (KeTickCount - kernel_ticks);
    // the oldest records go. ring is a copy, stored only once the frame fits
    while (ring.free < record.size && ring.free < ring_size) {
        UINT oldest_size;
        capture_copy(ring.head, sizeof(oldest_size), (BYTE *)&oldest_size,
                     TRUE);
        ring.free += oldest_size;
        ring.head = capture_copy(ring.head, oldest_size, 0, TRUE);
    }
    if (ring.free < record.size) {
        return;
    }
    ring.free -= record.size;
    ring.tail = capture_copy(ring.tail, sizeof(record), (BYTE *)&record, FALSE);
    ring.tail = capture_copy(ring.tail, frame_size, frame, FALSE);
    *capture = ring;
}

void XnStack::enet_term()
{
    enet_stop();
    if (flags & STACK_ENET_INIT) {
        // @hack redundant: a test that discard makes itself
        if (!enet_xmit_queue.is_empty()) {
            enet_xmit_queue.discard(this);
        }
        arp_flush(TRUE);
    }
    flags_set(STACK_ENET_TERM);
    nic_term();
}

void XnStack::enet_xmit(XnPacket *packet, XnIpAddr next)
{
    // enet_xmit_pump reads next back before an Ethernet header overwrites it
    if (!(packet->flags & (PKTF_PPPOE | PKTF_FRAME))) {
        ((XnIpAddr *)packet->data)[-1] = next;
    }
    if (packet->flags & PKTF_XMIT_FIRST) {
        enet_xmit_queue.insert_head(packet);
    } else {
        enet_xmit_queue.insert_tail(packet);
    }
    enet_queue_dpc();
}

void XnStack::arp_send(WORD op, XnIpAddr spa, XnIpAddr tpa, const BYTE *tha)
{
    XnPacket *packet =
        packet_alloc('iTEN', PKTF_XMIT_FIRST | PKTF_FRAME | PKTF_POOL_ALLOC,
                     sizeof(XnArpMsg), 0, 0, 0);
    if (packet == 0) {
        return;
    }
    XnEnetHeader *header = (XnEnetHeader *)packet->enet_header();
    XnArpMsg *msg = (XnArpMsg *)packet->data;
    if (tha) {
        memcpy(header->dst, tha, ENET_ADDR_SIZE);
        memcpy(msg->tha, tha, ENET_ADDR_SIZE);
    } else {
        ENET_ADDR_SET_BROADCAST(header->dst);
        ENET_ADDR_SET_ZERO(msg->tha);
    }
    memcpy(header->src, enet_addr, ENET_ADDR_SIZE);
    header->type = ENET_TYPE_ARP;
    msg->op = op;
    msg->hrd = ARP_HRD_ENET;
    msg->pro = ARP_PRO_IP;
    msg->hln = ENET_ADDR_SIZE;
    msg->pln = sizeof(XnIpAddr);
    memcpy(msg->sha, enet_addr, ENET_ADDR_SIZE);
    msg->spa = spa;
    msg->tpa = tpa;
    enet_xmit(packet, 0);
}

XnArpEntry *XnStack::arp_lookup(XnIpAddr ip_addr, UINT mode)
{
    if (arp_last->addr == ip_addr) {
        return arp_last;
    }
    XnArpEntry *entry = &arp_entries[ip_addr % ARP_HASH];
    if (entry->addr == ip_addr) {
        goto found;
    }
    XnArpEntry *first = entry;
    XnArpEntry *end = first + ARP_ADDR_ENTRIES;
    for (entry = first + 1; entry < end; entry++) {
        if (entry->addr == ip_addr) {
            goto found;
        }
    }
    if (mode == ARP_FIND) {
        return 0;
    }
    entry = first;
    if (entry->state != ARP_STATE_FREE) {
        for (entry = first + 1; entry < end; entry++) {
            if (entry->state == ARP_STATE_FREE) {
                break;
            }
        }
        if (entry == end) {
            // @bug logic: the search for an entry that does not wait starts
            // past the first and never tests it. where the first is valid or
            // failed and the others wait, no entry is taken. the lookup then
            // returns null
            for (entry = first + 1; entry < end; entry++) {
                if (entry->state < ARP_STATE_PENDING) {
                    break;
                }
            }
            if (entry == end) {
                return 0;
            }
        }
    }
    entry->addr = ip_addr;
    if (mode == ARP_RESOLVE) {
        entry->state = ARP_STATE_PENDING + params.arp_retries;
        entry->tick = timer_set_within(&arp_timer, params.arp_retry_seconds *
                                                       TICKS_PER_SECOND);
        arp_send(ARP_OP_REQUEST, addr, ip_addr, 0);
    } else {
        entry->state = ARP_STATE_PENDING;
    }
found:
    arp_last = entry;
    return entry;
}

void XnStack::arp_timer_fire(XnTimer *timer)
{
    DWORD next = TIMER_INFINITE;
    DWORD now = ticks;
    XnArpEntry *entry = arp_entries;
    for (int i = 0; i < ARP_ENTRIES; i++, entry++) {
        if (entry->state == ARP_STATE_FREE) {
            continue;
        }
        if (now >= entry->tick) {
            if (entry->state > ARP_STATE_PENDING) {
                entry->tick = now + params.arp_retry_seconds * TICKS_PER_SECOND;
                entry->state--;
                arp_send(ARP_OP_REQUEST, addr, entry->addr, 0);
            } else if (entry->state == ARP_STATE_PENDING) {
                entry->waiting.complete(this);
                entry->tick =
                    now + params.arp_negative_minutes * TICKS_PER_MINUTE;
                entry->state = ARP_STATE_FAILED;
            } else {
                entry->tick = TIMER_INFINITE;
                entry->state = ARP_STATE_FREE;
                entry->addr = 0;
            }
        }
        if (next > entry->tick) {
            next = entry->tick;
        }
    }
    timer_set(timer, next);
}

void XnStack::arp_recv(XnPacket *packet)
{
    // @hack redundant: a call of enet_header whose answer nothing reads
    packet->enet_header();
    XnArpMsg *msg = (XnArpMsg *)packet->data;
    if (packet->size >= sizeof(XnArpMsg)) {
        if (msg->hrd != ARP_HRD_ENET && msg->hrd != ARP_HRD_IEEE802) {
            return;
        }
        if (msg->pro != ARP_PRO_IP || msg->hln != ENET_ADDR_SIZE ||
            msg->pln != sizeof(XnIpAddr)) {
            return;
        }
        if (msg->op != ARP_OP_REQUEST && msg->op != ARP_OP_REPLY) {
            return;
        }
        if (msg->spa != 0 && !msg->spa.is_valid_unicast()) {
            return;
        }
        if ((msg->sha[0] & ENET_ADDR_GROUP) ||
            memcmp(msg->sha, enet_addr, ENET_ADDR_SIZE) == 0) {
            return;
        }
        if (msg->tpa != 0 && !msg->tpa.is_valid_unicast()) {
            return;
        }
        if (msg->spa == arp_probe_addr && arp_probe_addr != 0) {
            arp_probe_addr = 0;
            addressing_probe_answered(msg->sha);
        } else if (arp_probe_target && msg->tpa == arp_probe_addr &&
                   arp_probe_addr != 0) {
            arp_probe_addr = 0;
            addressing_probe_answered(msg->tha);
        } else if (addr != 0 && mask != 0) {
            // any sender's entry is brought up to date, but only a message to
            // this console adds one. an announcement, whose spa is its tpa,
            // does neither
            if (msg->spa != 0 && msg->spa != addr && msg->spa != msg->tpa) {
                XnArpEntry *entry =
                    arp_lookup(msg->spa, msg->tpa == addr ? ARP_ADD : ARP_FIND);
                if (entry) {
                    entry->state = ARP_STATE_VALID;
                    entry->tick = timer_set_within(&arp_timer,
                                                   params.arp_positive_minutes *
                                                       TICKS_PER_MINUTE);
                    memcpy(entry->enet_addr, msg->sha, ENET_ADDR_SIZE);
                    if (!entry->waiting.is_empty()) {
                        enet_xmit_queue.prepend(&entry->waiting);
                        enet_queue_dpc();
                    }
                }
            }
            if (msg->op == ARP_OP_REQUEST && msg->tpa == addr) {
                arp_send(ARP_OP_REPLY, addr, msg->spa, msg->sha);
            }
        }
    }
}

void XnStack::enet_xmit_frame(XnPacket *packet, const BYTE *dst)
{
    XnEnetHeader *header = (XnEnetHeader *)packet->enet_header();
    memcpy(header->dst, dst, ENET_ADDR_SIZE);
    memcpy(header->src, enet_addr, ENET_ADDR_SIZE);
    header->type = ENET_TYPE_IP;
    capture_frame(packet, TRUE);
    nic_xmit(packet);
}

void XnStack::arp_probe(XnIpAddr spa, XnIpAddr tpa, BOOL target)
{
    if (tpa == IPADDR_BROADCAST) {
        arp_send(ARP_OP_REPLY, addr, addr, 0);
        return;
    }
    arp_probe_target = target;
    arp_probe_addr = tpa;
    if (tpa != 0) {
        arp_send(ARP_OP_REQUEST, spa, tpa, 0);
    }
}

void XnStack::enet_recv(XnPacket *packet, UINT type)
{
    xnet_current_prcb()->DebugDpcTime = 0;
    capture_frame(packet, FALSE);
    if (type == ENET_TYPE_IP) {
        packet->flags = (packet->flags & ~PKTF_TYPE_MASK) | PKTF_TYPE_IP;
        ip_recv(packet);
    } else if (type == ENET_TYPE_PPPOE_SESSION ||
               type == ENET_TYPE_PPPOE_SESSION_3COM ||
               type == ENET_TYPE_PPPOE_DISCOVERY ||
               type == ENET_TYPE_PPPOE_DISCOVERY_3COM) {
        UINT size = packet->size;
        if (size >= sizeof(XnPppoeHeader)) {
            XnPppoeHeader *header = (XnPppoeHeader *)packet->data;
            UINT pppoe_size = NTOHS(header->length) + sizeof(XnPppoeHeader);
            if (header->ver_type == PPPOE_VER_TYPE && pppoe_size <= size) {
                if (pppoe_size < size) {
                    packet->size = (WORD)pppoe_size;
                }
                pppoe_recv(packet, type);
            }
        }
    } else if (type == ENET_TYPE_ARP) {
        arp_recv(packet);
    } else if (enet_recv_routine) {
        enet_recv_routine(packet->enet_header(), packet->enet_length());
    }
}

void XnStack::enet_xmit_pump()
{
    while (!enet_xmit_queue.is_empty() && nic_xmit_ready_or_arm()) {
        XnPacket *packet = enet_xmit_queue.remove_head();
        if (!(flags & STACK_ENET_STOPPED)) {
            DWORD packet_flags = packet->flags;
            if (packet_flags & (PKTF_PPPOE | PKTF_FRAME)) {
                capture_frame(packet, TRUE);
                nic_xmit(packet);
                continue;
            }
            XnIpAddr next = ((XnIpAddr *)packet->data)[-1];
            if (next != 0 && (!next.is_loopback() || next == IPADDR_LOOPBACK)) {
                if (next == IPADDR_LOOPBACK || next == addr) {
                    packet->flags = (packet_flags & ~PKTF_LOOPBACK_SAVE) |
                                    PKTF_TYPE_IP | PKTF_LOOPBACK;
                    ip_recv(packet);
                    packet->flags = (packet->flags &
                                     ~(PKTF_LOOPBACK_SAVE | PKTF_LOOPBACK)) |
                                    (packet_flags & PKTF_LOOPBACK_SAVE);
                    (this->*packet->complete)(packet);
                    continue;
                }
                if (next == IPADDR_BROADCAST) {
                    BYTE broadcast[ENET_ADDR_SIZE];
                    ENET_ADDR_SET_BROADCAST(broadcast);
                    enet_xmit_frame(packet, broadcast);
                    continue;
                }
                if (next.is_multicast()) {
                    // RFC 1112's 01:00:5e, then the group's low 23 bits
                    BYTE *group = (BYTE *)&next;
                    BYTE multicast[ENET_ADDR_SIZE];
                    multicast[0] = 0x01;
                    multicast[1] = 0x00;
                    multicast[2] = 0x5e;
                    multicast[3] = group[1] & 0x7f;
                    multicast[4] = group[2];
                    multicast[5] = group[3];
                    enet_xmit_frame(packet, multicast);
                    continue;
                }
                XnArpEntry *entry = arp_lookup(next, ARP_RESOLVE);
                if (entry) {
                    if (entry->state == ARP_STATE_VALID) {
                        enet_xmit_frame(packet, entry->enet_addr);
                        continue;
                    }
                    if (entry->state != ARP_STATE_FAILED) {
                        entry->waiting.insert_tail(packet);
                        continue;
                    }
                }
            }
        }
        (this->*packet->complete)(packet);
    }
}

extern "C" void __stdcall xnet_enet_dpc(KDPC *dpc, void *context, void *arg1,
                                        void *arg2)
{
    ((XnStack *)context)->enet_xmit_pump();
}

NTSTATUS XnStack::enet_init(XnInitParams *init)
{
    NTSTATUS status = nic_init(init);
    if (!NT_SUCCESS(status)) {
        return status;
    }
    flags_set(STACK_ENET_INIT);
    KeInitializeDpc(&enet_dpc, xnet_enet_dpc, this);
    arp_last = arp_entries;
    arp_timer.init(&XnStack::arp_timer_fire);
    return 0;
}
