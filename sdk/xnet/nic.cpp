// nForce descriptor rings, interrupt handling, deferred calls, link status and
// shutdown. when the debugger owns the network, XNet uses its adapter

#include <string.h>
#include <windef.h>
#include <winnt.h>
#include <winsockx.h>
#include <xboxkrnl.h>
#include "xnet/section.h"
#include "xnet/addr.h"
#include "xnet/base.h"
#include "xnet/config.h"
#include "xnet/sock/socket.h"
#include "xnet/stack.h"
#include "xnet/wire.h"
#include "xnet/xnet.h"

struct XnNicRegisters {
    DWORD intr_status;
    DWORD intr_mask;
    DWORD unk_8; // written 0
    BYTE unk_c[0x80 - 0xc];
    DWORD misc;
    DWORD xmit_control;
    DWORD xmit_status;
    DWORD packet_filter;
    DWORD recv_frame_max;
    DWORD recv_control;
    DWORD recv_status;
    DWORD random_seed;
    DWORD xmit_deferral;
    DWORD recv_deferral;
    DWORD enet_addr_low;
    DWORD enet_addr_high;
    DWORD multicast_addr_low;
    DWORD multicast_addr_high;
    DWORD multicast_mask_low;
    DWORD multicast_mask_high;
    BYTE unk_c0[0x100 - 0xc0];
    DWORD xmit_ring;
    DWORD recv_ring;
    // each half stores a descriptor count minus one. the receive ring uses the
    // high half
    DWORD ring_sizes;
    DWORD xmit_poll;
    DWORD link_speed; // NIC_LINK_SPEED_, or 0 while the engines are stopped
    BYTE unk_114[0x13c - 0x114];
    DWORD xmit_watermark;
    DWORD unk_140; // written NIC_XMIT_WATERMARK too
    DWORD control; // NIC_CONTROL_ bits
    BYTE unk_148[0x180 - 0x148];
    DWORD mii_status;
    DWORD mii_mask;
    DWORD adapter_control;
    DWORD mii_speed;
    BYTE unk_190[0x200 - 0x190];
    DWORD wakeup_flags;
};

#define NIC_REGS ((volatile XnNicRegisters *)0xfef00000)

#define NIC_INTR_RECV_ERROR 0x01
#define NIC_INTR_RECV 0x02
#define NIC_INTR_RECV_NO_BUFFER 0x04
#define NIC_INTR_XMIT_ERROR 0x08
#define NIC_INTR_XMIT 0x10
#define NIC_INTR_LINK 0x40
// the interrupts the stack takes
#define NIC_INTRS                                                              \
    (NIC_INTR_RECV_ERROR | NIC_INTR_RECV | NIC_INTR_RECV_NO_BUFFER |           \
     NIC_INTR_XMIT_ERROR | NIC_INTR_XMIT | NIC_INTR_LINK)

#define NIC_MISC_HALF_DUPLEX 0x02
#define NIC_MISC_FORCED 0x3b0f3c

// the engine bit in xmit_control and recv_control, then the one in xmit_status
// and recv_status
#define NIC_ENGINE_ON 0x01
#define NIC_ENGINE_BUSY 0x01

#define NIC_FILTER_OWN_ADDR 0x20 // take the frames to enet_addr
#define NIC_FILTER_FORCED 0x7f0000

#define NIC_RECV_FRAME_MAX 1518 // with the check sequence
#define NIC_RANDOM_SEED_FORCED 0x7f00
#define NIC_XMIT_DEFERRAL 0x16070f
#define NIC_RECV_DEFERRAL 0x16
#define NIC_XMIT_WATERMARK 0x300010

// link_speed's codes, which XnStack's link_speed holds
#define NIC_LINK_SPEED_10MBPS 1000
#define NIC_LINK_SPEED_100MBPS 100
#define NIC_LINK_SPEED_ON 0x10000 // set while the engines run

#define NIC_CONTROL_XMIT_KICK 0x01
#define NIC_CONTROL_RECV 0x02
#define NIC_CONTROL_STOP 0x04
#define NIC_CONTROL_STOPPED 0x08 // the answer to NIC_CONTROL_STOP
#define NIC_CONTROL_RESET 0x10

#define NIC_MII_LINK_CHANGE 0x08

#define NIC_ADAPTER_PHY_VALID 0x40000
#define NIC_ADAPTER_RUNNING 0x100000
#define NIC_ADAPTER_PHY_SHIFT 24
#define NIC_PHY_ADDR 1

#define NIC_MII_SPEED_BIT8 0x100
#define NIC_MII_SPEED_DELAY 5

// nic_engines_stop waits up to 5 ms for each of its two answers
#define NIC_STOP_STALLS 500
#define NIC_STOP_STALL_USEC 10

// a descriptor of either ring. the stack gives its buffer's length less 1, and
// the adapter writes back the length of the frame it received there
struct XnNicDescriptor {
    DWORD phys; // the buffer's physical address
    DWORD flags_length; // NIC_DESC_ flags, and the length in the low half
};

#define NIC_DESC_OWN 0x80000000 // the adapter has the descriptor
#define NIC_DESC_XMIT_LAST 0x00010000 // it holds the frame's last part
#define NIC_DESC_LENGTH_MASK 0xffff
// what the adapter writes back for a frame received
#define NIC_DESC_RECV_VALID 0x00010000
#define NIC_DESC_RECV_SUBTRACT1 0x00040000 // the length is 1 too many
#define NIC_DESC_RECV_ERRORS 0x3f800000
#define NIC_DESC_RECV_FRAMING_ERROR 0x20000000
#define NIC_DESC_RECV_ERROR 0x40000000 // with any of the errors
// a frame whose length the stack corrects
#define NIC_DESC_RECV_FRAMING_SUBTRACT1                                        \
    (NIC_DESC_RECV_ERROR | NIC_DESC_RECV_FRAMING_ERROR |                       \
     NIC_DESC_RECV_SUBTRACT1)

#define NIC_DESC_SPACE 0x800 // the bytes of each ring
#define NIC_DESC_MOST (NIC_DESC_SPACE / sizeof(XnNicDescriptor))

#define NIC_RECV_BUFFER_SIZE 0x800
// the adapter leaves these bytes, so that what follows the 14-byte Ethernet
// header lies on a multiple of 4
#define NIC_RECV_BUFFER_SKIP 2
// flags_length of a receive descriptor given to the adapter
#define NIC_RECV_FLAGS_LENGTH                                                  \
    (NIC_DESC_OWN | (NIC_RECV_BUFFER_SIZE - NIC_RECV_BUFFER_SKIP - 1))

// a debugger's adapter, which the processor's control block points at. nothing
// calls unk_0 or unk_10
class XnDebugNic
{
  public:
    virtual void unk_0(void);
    virtual NTSTATUS init(DWORD recv_count, DWORD xmit_count, BYTE *enet_addr,
                          BOOL *link_up);
    virtual void start(XnDebugNicCallbacks *callbacks);
    virtual void stop(void);
    virtual void unk_10(void);
    virtual void xmit(XnPacket *packet, BYTE *frame, UINT size);
    virtual BOOL xmit_ready(void);
    virtual void set_enet_addr(const BYTE *station, BYTE *current);
    virtual void flush(void);

    DWORD signature; // XNET_DEBUG_NIC_SIGNATURE
    DWORD table;
    DWORD version; // read only where table is XNET_DEBUG_NIC_TABLE
};

#define XNET_DEBUG_NIC_SIGNATURE 'XBD6'
#define XNET_DEBUG_NIC_TABLE 'XBDV'
// the first versions of the table with set_enet_addr and with flush
#define XNET_DEBUG_NIC_SET_ENET_ADDR_VERSION 1
#define XNET_DEBUG_NIC_FLUSH_VERSION 2

// the console's addresses, as get_addr gives them to a debugger's adapter
struct XnDebugNicAddr {
    WORD unk_0;
    BYTE enet_addr[ENET_ADDR_SIZE];
    XnIpAddr ip_addr;
};

KINTERRUPT xnet_nic_interrupt;

void XnStack::nic_engines_start()
{
    NIC_REGS->link_speed = link_speed | NIC_LINK_SPEED_ON;
    NIC_REGS->xmit_control = NIC_ENGINE_ON;
    NIC_REGS->recv_control = NIC_ENGINE_ON;
    NIC_REGS->control = NIC_CONTROL_XMIT_KICK | NIC_CONTROL_RECV;
}

void XnStack::nic_engines_stop()
{
    NIC_REGS->link_speed = 0;
    NIC_REGS->recv_control = 0;
    NIC_REGS->xmit_control = 0;
    int stalls = NIC_STOP_STALLS;
    while (stalls-- && ((NIC_REGS->recv_status & NIC_ENGINE_BUSY) ||
                        (NIC_REGS->xmit_status & NIC_ENGINE_BUSY))) {
        KeStallExecutionProcessor(NIC_STOP_STALL_USEC);
    }
    NIC_REGS->control = NIC_CONTROL_STOP;
    stalls = NIC_STOP_STALLS;
    while (stalls-- && !(NIC_REGS->control & NIC_CONTROL_STOPPED)) {
        KeStallExecutionProcessor(NIC_STOP_STALL_USEC);
    }
    NIC_REGS->control = 0;
}

#define NIC_RESET_STALL_USEC 10

void XnStack::nic_reset()
{
    nic_engines_stop();
    volatile XnNicRegisters *regs = NIC_REGS;
    regs->control = NIC_CONTROL_RESET;
    KeStallExecutionProcessor(NIC_RESET_STALL_USEC);
    regs->control = 0;
    KeStallExecutionProcessor(NIC_RESET_STALL_USEC);
    regs->mii_mask = 0;
    regs->intr_mask = 0;
    regs->wakeup_flags = 0;
    regs->unk_8 = 0;
    regs->xmit_ring = 0;
    regs->recv_ring = 0;
    regs->xmit_poll = 0;
    regs->link_speed = 0;
    // a status is acknowledged by writing it back
    regs->xmit_status = regs->xmit_status;
    regs->recv_status = regs->recv_status;
    regs->mii_status = regs->mii_status;
    regs->intr_status = regs->intr_status;
}

BOOLEAN XnStack::nic_isr()
{
    // nic_dpc_run unmasks the interrupts
    NIC_REGS->intr_mask = 0;
    KeInsertQueueDpc(&nic_dpc, 0, 0);
    return TRUE;
}

void XnStack::nic_link_change(DWORD mii_status, BOOL first)
{
    (void)NIC_REGS->adapter_control;
    DWORD state = PhyGetLinkState(!first);
    if (!first) {
        if (state == link_state) {
            return;
        }
        nic_engines_stop();
    }
    link_speed = (state & XNET_ETHERNET_LINK_10MBPS) ? NIC_LINK_SPEED_10MBPS
                                                     : NIC_LINK_SPEED_100MBPS;
    if (state & XNET_ETHERNET_LINK_FULL_DUPLEX) {
        NIC_REGS->misc &= ~NIC_MISC_HALF_DUPLEX;
    } else {
        NIC_REGS->misc |= NIC_MISC_HALF_DUPLEX;
    }
    if (!first) {
        nic_engines_start();
    } else if (state & XNET_ETHERNET_LINK_ACTIVE) {
        flags_set(STACK_LINK_UP);
    }
    link_state = state;
}

BOOL XnStack::nic_xmit_ready_or_arm()
{
    if (debug_nic) {
        return debug_nic->xmit_ready();
    }
    BOOL ready = xmit_busy < xmit_max;
    if (!ready) {
        xmit_blocked = TRUE;
    }
    return ready;
}

void XnStack::nic_start()
{
    timer_start();
    if (debug_nic) {
        debug_nic->start(&debug_nic_callbacks);
    } else {
        flags_set(STACK_NIC_RECV);
    }
}

DWORD XnDebugNicCallbacks::get_addr(XnDebugNicAddr *addr)
{
    XNADDR xnaddr;
    DWORD status = CONTAINING_RECORD(this, XnStack, debug_nic_callbacks)
                       ->title_xnaddr_get(&xnaddr);
    memcpy(addr->enet_addr, xnaddr.abEnet, sizeof(xnaddr.abEnet));
    addr->ip_addr = xnaddr.ina.s_addr;
    return status;
}

// context is the stack
extern "C" BOOLEAN __stdcall xnet_nic_isr(KINTERRUPT *interrupt, void *context)
{
    return ((XnStack *)context)->nic_isr();
}

// an XnEnetHeader's type up to this is an 802.3 frame's length
#define ENET_LENGTH_MOST 1500
#define NIC_RECV_LEAST 42 // the shortest frame taken, with its header
// the SNAP header starts with 0xaa, 0xaa, 3 and the first byte of organization
// code zero. the other two bytes of that code precede the type
#define ENET_SNAP_LLC 0x0003aaaa

void XnStack::nic_recv()
{
    XnNicDescriptor *desc = recv_next;
    DWORD status;
    while (!((status = desc->flags_length) & NIC_DESC_OWN)) {
        if ((status & NIC_DESC_RECV_VALID) &&
            (!(status & NIC_DESC_RECV_ERROR) ||
             (status & NIC_DESC_RECV_ERRORS) == NIC_DESC_RECV_FRAMING_ERROR) &&
            (flags & STACK_NIC_RECV)) {
            BYTE *frame = (BYTE *)(desc->phys - phys_offset);
            XnEnetHeader *header = (XnEnetHeader *)frame;
            DWORD packet_flags = 0;
            UINT size = status & NIC_DESC_LENGTH_MASK;
            UINT type = header->type;
            if ((status & NIC_DESC_RECV_FRAMING_SUBTRACT1) ==
                    NIC_DESC_RECV_FRAMING_SUBTRACT1 &&
                size > 0) {
                size--;
            }
            if (size >= NIC_RECV_LEAST) {
                if (NTOHS(type) <= ENET_LENGTH_MOST) {
                    // the type is the SNAP header's, and the Ethernet header
                    // moves up over the SNAP header
                    const BYTE *original = frame;
                    if (*(DWORD *)(original + ENET_HEADER_SIZE) !=
                            ENET_SNAP_LLC ||
                        *(WORD *)(original + ENET_HEADER_SIZE +
                                  sizeof(DWORD)) != 0) {
                        goto next;
                    }
                    type = *(WORD *)(original + ENET_HEADER_SIZE +
                                     ENET_SNAP_SIZE - sizeof(WORD));
                    frame += ENET_SNAP_SIZE;
                    // @bug memory: memcpy moves the addresses up over bytes
                    // they overlap. its forward copy writes over the source
                    // address's last 4 bytes before it reads them, so the
                    // moved source ends with the destination's first 4
                    memcpy(frame, original, 2 * ENET_ADDR_SIZE);
                    size -= ENET_SNAP_SIZE;
                    header = (XnEnetHeader *)frame;
                    header->type = type;
                }
                frame += ENET_HEADER_SIZE;
                size -= ENET_HEADER_SIZE;
                if (ENET_ADDR_IS_BROADCAST(header->dst)) {
                    packet_flags = PKTF_BROADCAST;
                } else if (memcmp(header->dst, enet_addr, sizeof(enet_addr)) !=
                           0) {
                    goto next;
                }
                XnPacket packet;
                packet.data = frame;
                packet.size = size;
                packet.esp_seq_high = 0;
                packet.flags = packet_flags;
                packet.next = 0;
                packet.complete = 0;
                enet_recv(&packet, type);
            }
        }
    next:
        desc->flags_length = NIC_RECV_FLAGS_LENGTH;
        desc = (desc == recv_last) ? recv_first : desc + 1;
    }
    recv_next = desc;
}

void XnStack::nic_xmit_done()
{
    XnPacket *packet;
    while ((packet = xmit_queue.first()) != 0) {
        XnNicDescriptor *desc = xmit_done;
        if (packet->flags & PKTF_XMIT_SPLIT) {
            desc = (desc == xmit_last) ? xmit_first : desc + 1;
        }
        if (desc->flags_length & NIC_DESC_OWN) {
            break;
        }
        xmit_queue.remove_head();
        xmit_done = (desc == xmit_last) ? xmit_first : desc + 1;
        xmit_busy -= ((packet->flags >> PKTF_XMIT_SPLIT_SHIFT) & 1) + 1;
        MmLockUnlockBufferPages(packet->enet_header(), packet->enet_length(),
                                TRUE);
        packet->flags &= ~PKTF_XMIT_SPLIT;
        (this->*packet->complete)(packet);
    }
    if (xmit_blocked && xmit_busy < xmit_max) {
        xmit_blocked = FALSE;
        enet_xmit_pump();
    }
}

void XnStack::nic_xmit(XnPacket *packet)
{
    if (debug_nic) {
        debug_nic->xmit(packet, packet->enet_header(), packet->enet_length());
        return;
    }
    BYTE *frame = packet->enet_header();
    UINT size = packet->enet_length();
    XnNicDescriptor *desc = xmit_next;
    xmit_queue.insert_tail(packet);
    MmLockUnlockBufferPages(frame, size, FALSE);
    desc->phys = MmGetPhysicalAddress(frame);
    UINT page_left = PAGE_SIZE - (desc->phys & (PAGE_SIZE - 1));
    if (size <= page_left) {
        packet->flags &= ~PKTF_XMIT_SPLIT;
        desc->flags_length = (size - 1) | NIC_DESC_OWN | NIC_DESC_XMIT_LAST;
    } else {
        // a descriptor for each page's part. the adapter gets the first once
        // the second is ready
        packet->flags |= PKTF_XMIT_SPLIT;
        XnNicDescriptor *first_desc = desc;
        desc = (desc == xmit_last) ? xmit_first : desc + 1;
        xmit_busy++;
        desc->phys = MmGetPhysicalAddress(frame + page_left);
        desc->flags_length =
            (size - page_left - 1) | NIC_DESC_OWN | NIC_DESC_XMIT_LAST;
        first_desc->flags_length = (page_left - 1) | NIC_DESC_OWN;
    }
    xmit_next = (desc == xmit_last) ? xmit_first : desc + 1;
    xmit_busy++;
    if (!(flags & STACK_NIC_STOP)) {
        NIC_REGS->control = NIC_CONTROL_XMIT_KICK;
    }
}

void XnStack::nic_timer()
{
    if (debug_nic) {
        return;
    }
    if (xmit_busy > 0) {
        NIC_REGS->control = NIC_CONTROL_XMIT_KICK;
    }
    if (!(recv_next->flags_length & NIC_DESC_OWN)) {
        nic_recv();
    }
}

void XnStack::nic_set_enet_addr(const BYTE *station)
{
    if (debug_nic) {
        if (debug_nic->table == XNET_DEBUG_NIC_TABLE &&
            debug_nic->version >= XNET_DEBUG_NIC_SET_ENET_ADDR_VERSION) {
            debug_nic->set_enet_addr(station, enet_addr);
        }
        return;
    }
    BYTE addr[ENET_ADDR_SIZE];
    BYTE *current = enet_addr;
    memcpy(addr, enet_addr_perm, sizeof(addr));
    if (station && !ENET_ADDR_IS_ZERO(station) &&
        !(station[0] & ENET_ADDR_GROUP)) {
        memcpy(addr, station, sizeof(addr));
    }
    if (memcmp(current, addr, sizeof(addr)) != 0) {
        nic_engines_stop();
        NIC_REGS->enet_addr_low = *(DWORD *)addr;
        NIC_REGS->enet_addr_high = *(WORD *)(addr + 4);
        memcpy(current, addr, sizeof(addr));
        nic_engines_start();
    }
}

#define NIC_FLUSH_STALLS 10000
#define NIC_FLUSH_STALL_USEC 50

void XnStack::nic_flush()
{
    if (debug_nic) {
        if (debug_nic->table == XNET_DEBUG_NIC_TABLE &&
            debug_nic->version >= XNET_DEBUG_NIC_FLUSH_VERSION) {
            debug_nic->flush();
        }
        return;
    }
    if ((flags & STACK_NIC_INIT) && !(flags & STACK_NIC_STOP)) {
        enet_xmit_pump();
        for (int stalls = NIC_FLUSH_STALLS; stalls != 0; stalls--) {
            if (xmit_queue.is_empty()) {
                break;
            }
            NIC_REGS->control = NIC_CONTROL_XMIT_KICK;
            nic_xmit_done();
            KeStallExecutionProcessor(NIC_FLUSH_STALL_USEC);
        }
    }
}

void XnStack::nic_stop()
{
    if ((flags & STACK_NIC_INIT) && !(flags & STACK_NIC_STOP)) {
        if (flags & STACK_NIC_SHUTDOWN) {
            HalRegisterShutdownNotification(&nic_shutdown_registration, FALSE);
        }
        if (debug_nic == 0) {
            nic_reset();
            if (xnet_nic_interrupt.Connected) {
                KeDisconnectInterrupt(&xnet_nic_interrupt);
            }
            KeRemoveQueueDpc(&nic_dpc);
        }
        flags_set(STACK_NIC_STOP);
    }
    base_stop();
}

void XnStack::nic_term()
{
    nic_stop();
    flags_set(STACK_NIC_TERM);
    if (flags & STACK_NIC_INIT) {
        if (debug_nic) {
            debug_nic->stop();
        }
        while (!xmit_queue.is_empty()) {
            XnPacket *packet = xmit_queue.remove_head();
            MmLockUnlockBufferPages(packet->enet_header(),
                                    packet->enet_length(), TRUE);
            packet_free(packet);
        }
        if (xmit_first) {
            MmFreeContiguousMemory(xmit_first);
        }
    }
    base_term();
}

// the HAL calls this as the console shuts down
extern "C" void __stdcall
xnet_nic_shutdown(HAL_SHUTDOWN_REGISTRATION *registration)
{
    XnStack *stack =
        CONTAINING_RECORD(registration, XnStack, nic_shutdown_registration);
    xnet_settings_save_lease(TRUE, TRUE);
    KIRQL irql = KeRaiseIrqlToDpcLevel();
    stack->sec_send_delete_all(FALSE);
    stack->pppoe_terminate(0, 0, 0);
    stack->enet_xmit_pump();
    stack->nic_flush();
    stack->enet_stop();
    KfLowerIrql(irql);
}

void XnDebugNicCallbacks::packet_complete(XnPacket *packet)
{
    XnStack *stack = CONTAINING_RECORD(this, XnStack, debug_nic_callbacks);
    (stack->*packet->complete)(packet);
}

#define XNET_DEBUG_NIC_RECV_BROADCAST 0x1 // of recv's flags

void XnDebugNicCallbacks::recv(DWORD flags, BYTE *data, WORD size, UINT type)
{
    XnPacket packet;
    packet.data = data;
    packet.size = size;
    packet.esp_seq_high = 0;
    packet.flags = (flags & XNET_DEBUG_NIC_RECV_BROADCAST) ? PKTF_BROADCAST : 0;
    packet.next = 0;
    packet.complete = 0;
    CONTAINING_RECORD(this, XnStack, debug_nic_callbacks)
        ->enet_recv(&packet, type);
}

void XnDebugNicCallbacks::xmit_ready()
{
    CONTAINING_RECORD(this, XnStack, debug_nic_callbacks)->enet_xmit_pump();
}

void XnStack::nic_dpc_run()
{
    volatile XnNicRegisters *regs = NIC_REGS;
    for (;;) {
        DWORD mii_status = regs->mii_status;
        DWORD intr_status = regs->intr_status;
        if (intr_status == 0) {
            break;
        }
        if (intr_status & NIC_INTR_LINK) {
            nic_link_change(mii_status, FALSE);
        }
        regs->mii_status = mii_status;
        regs->intr_status = intr_status;
        nic_recv();
        nic_xmit_done();
        if (intr_status & NIC_INTR_RECV_NO_BUFFER) {
            regs->control = NIC_CONTROL_RECV;
        }
    }
    regs->intr_mask = NIC_INTRS;
}

// context is the stack
extern "C" void __stdcall xnet_nic_dpc(KDPC *dpc, void *context, void *arg1,
                                       void *arg2)
{
    ((XnStack *)context)->nic_dpc_run();
}

#define NIC_INTERRUPT_LEVEL 4 // the adapter's bus interrupt
#define NIC_INIT_STALL_USEC 50

NTSTATUS XnStack::nic_init(XnInitParams *init)
{
    NTSTATUS status = base_init(init);
    if (!NT_SUCCESS(status)) {
        return status;
    }

    nic_shutdown_registration.NotificationRoutine = xnet_nic_shutdown;
    debug_nic = (XnDebugNic *)xnet_current_prcb()->DmEnetFunc;
    if (debug_nic) {
        if (debug_nic->signature != XNET_DEBUG_NIC_SIGNATURE) {
            return XN_E_SYSCALLFAILURE;
        }
        HalRegisterShutdownNotification(&nic_shutdown_registration, TRUE);
        BOOL link_up = FALSE;
        status = debug_nic->init(params.startup.cfgEnetReceiveQueueLength,
                                 params.enet_xmit_queue_length, enet_addr_perm,
                                 &link_up);
        if (!NT_SUCCESS(status)) {
            HalRegisterShutdownNotification(&nic_shutdown_registration, FALSE);
            return status;
        }
        memcpy(enet_addr, enet_addr_perm, sizeof(enet_addr));
        flags_set(STACK_NIC_INIT | STACK_NIC_SHUTDOWN);
        if (link_up) {
            flags_set(STACK_LINK_UP);
        }
        return 0;
    }

    flags_set(STACK_NIC_INIT);
    nic_vector = HalGetInterruptVector(NIC_INTERRUPT_LEVEL, &nic_irql);
    KeInitializeDpc(&nic_dpc, xnet_nic_dpc, this);
    KeInitializeInterrupt(&xnet_nic_interrupt, xnet_nic_isr, this, nic_vector,
                          nic_irql, LevelSensitive, TRUE);
    nic_reset();

    recv_count = params.startup.cfgEnetReceiveQueueLength;
    if (recv_count > NIC_DESC_MOST) {
        recv_count = NIC_DESC_MOST;
    }
    INT xmit_count = params.enet_xmit_queue_length + 1;
    xmit_max = xmit_count;
    if (xmit_count > NIC_DESC_MOST) {
        xmit_max = NIC_DESC_MOST;
    }
    // the rings, then the receive buffers, in one block of contiguous memory
    UINT rings_size = 2 * NIC_DESC_SPACE + recv_count * NIC_RECV_BUFFER_SIZE;
    BYTE *rings = (BYTE *)MmAllocateContiguousMemoryEx(
        rings_size, 0, 0xffffffff, 0, PAGE_READWRITE);
    if (rings == 0) {
        return XN_E_NOBUFS;
    }
    memset(rings, 0, 2 * NIC_DESC_SPACE);
    phys_offset = MmGetPhysicalAddress(rings) - (DWORD)rings;
    xmit_last = (XnNicDescriptor *)rings + xmit_max - 1;
    xmit_first = (XnNicDescriptor *)rings;
    xmit_done = xmit_first;
    xmit_next = xmit_first;
    // the ring holds a descriptor more than xmit_max, for the second part of
    // a frame nic_xmit_ready_or_arm admits at the limit
    xmit_max--;
    recv_first = (XnNicDescriptor *)(rings + NIC_DESC_SPACE);
    recv_next = recv_first;
    recv_last = recv_first + recv_count - 1;
    DWORD phys =
        (DWORD)rings + phys_offset + 2 * NIC_DESC_SPACE + NIC_RECV_BUFFER_SKIP;
    for (XnNicDescriptor *desc = recv_first; desc <= recv_last; desc++) {
        desc->phys = phys;
        desc->flags_length = NIC_RECV_FLAGS_LENGTH;
        phys += NIC_RECV_BUFFER_SIZE;
    }

    ULONG type;
    ULONG size;
    // without the factory's address, the console takes one of Microsoft's,
    // 00:50:f2, with a random last byte. bytes 0, 3 and 4 stay as they were
    if (ExQueryNonVolatileSetting(XC_FACTORY_ETHERNET_ADDR, &type,
                                  enet_addr_perm, sizeof(enet_addr_perm),
                                  &size) < 0 ||
        size != sizeof(enet_addr_perm)) {
        BYTE random;
        random_bytes(&random, 1);
        enet_addr_perm[1] = 0x50;
        enet_addr_perm[2] = 0xf2;
        enet_addr_perm[5] = random & 0x3e;
    }

    link_speed = NIC_LINK_SPEED_100MBPS;
    volatile XnNicRegisters *regs = NIC_REGS;
    regs->enet_addr_low = *(DWORD *)enet_addr_perm;
    regs->enet_addr_high = *(WORD *)(enet_addr_perm + 4);
    regs->multicast_mask_low = 0xffffffff;
    regs->multicast_mask_high = 0xffff;
    regs->multicast_addr_low = 0xffffffff;
    regs->multicast_addr_high = 0xffff;
    memcpy(enet_addr, enet_addr_perm, sizeof(enet_addr));
    regs->recv_frame_max = NIC_RECV_FRAME_MAX;
    regs->packet_filter = NIC_FILTER_FORCED | NIC_FILTER_OWN_ADDR;
    regs->misc = NIC_MISC_FORCED | NIC_MISC_HALF_DUPLEX;
    BYTE seed;
    random_bytes(&seed, 1);
    seed += (seed == 0);
    regs->random_seed = seed | NIC_RANDOM_SEED_FORCED;
    regs->xmit_deferral = NIC_XMIT_DEFERRAL;
    regs->recv_deferral = NIC_RECV_DEFERRAL;
    regs->xmit_ring = (DWORD)xmit_first + phys_offset;
    regs->recv_ring = (DWORD)recv_first + phys_offset;
    regs->ring_sizes = ((recv_count - 1) << 16) | xmit_max;
    regs->unk_140 = NIC_XMIT_WATERMARK;
    regs->xmit_watermark = NIC_XMIT_WATERMARK;
    regs->adapter_control =
        NIC_PHY_ADDR << NIC_ADAPTER_PHY_SHIFT | NIC_ADAPTER_PHY_VALID;
    regs->mii_speed = NIC_MII_SPEED_BIT8 | NIC_MII_SPEED_DELAY;
    KeStallExecutionProcessor(NIC_INIT_STALL_USEC);
    status = PhyInitialize(FALSE, 0);
    if (!NT_SUCCESS(status)) {
        return status;
    }
    regs->adapter_control |= NIC_ADAPTER_RUNNING;
    KeStallExecutionProcessor(NIC_INIT_STALL_USEC);
    nic_link_change(0, TRUE);
    nic_engines_start();
    regs->mii_status = regs->mii_status;
    regs->intr_status = regs->intr_status;
    regs->mii_mask = NIC_MII_LINK_CHANGE;
    regs->intr_mask = NIC_INTRS;
    if (!KeConnectInterrupt(&xnet_nic_interrupt)) {
        return STATUS_BIOS_FAILED_TO_CONNECT_INTERRUPT;
    }
    HalRegisterShutdownNotification(&nic_shutdown_registration, TRUE);
    flags_set(STACK_NIC_SHUTDOWN);
    return 0;
}
