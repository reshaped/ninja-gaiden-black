// endpoint scheduling, interrupts and USB frame numbers synchronized with the
// audio processor

#include <dos.h>
#include <windef.h>
#include <xboxkrnl.h>
#include "xpp/section.h"
#include "xpp/ohcd/controller.h"
#include "xpp/ohcd/descriptor.h"
#include "xpp/ohcd/ohci.h"
#include "xpp/ohcd/schedule.h"
#include "xpp/urb.h"
#include "xpp/usb.h"

// FrameNumber's bit 15, whose changes frame_high counts
#define FRAME_NUMBER_HALF 0x8000

ULONG ohcd_interrupt_count; // nothing reads it

#define FREE_TRANSFER_NEXT 0xffffffff // leads to no descriptor

void __stdcall ohcd_free_transfer(OhcdTransferDescriptor *descriptor)
{
    descriptor->next = FREE_TRANSFER_NEXT;
    descriptor->owner = OHCD_OWNER_FREE;
    descriptor->next_free = ohcd_pools.free_transfers;
    ohcd_pools.free_transfers = descriptor;
}

void __fastcall ohcd_link_endpoint(OhcdController *controller,
                                   OhcdEndpoint *endpoint)
{
    OhcdEndpoint **list;
    volatile ULONG *head;

    if (endpoint->type == USB_ENDPOINT_TYPE_CONTROL) {
        list = &controller->control_endpoints;
        head = &controller->registers->HcControlHeadED;
    } else {
        list = &controller->bulk_endpoints;
        head = &controller->registers->HcBulkHeadED;
    }
    endpoint->next_endpoint = *list;
    *list = endpoint;
    if (!endpoint->next_endpoint) {
        endpoint->next = 0;
    } else {
        endpoint->next = endpoint->next_endpoint->physical;
    }
    *head = endpoint->physical;
}

void __fastcall ohcd_unlink_endpoint(OhcdController *controller,
                                     OhcdEndpoint *endpoint)
{
    OhcdEndpoint **list;
    volatile ULONG *head;
    OhcdEndpoint *previous;
    OhcdEndpoint *current;

    if (endpoint->type == USB_ENDPOINT_TYPE_CONTROL) {
        list = &controller->control_endpoints;
        head = &controller->registers->HcControlHeadED;
    } else {
        list = &controller->bulk_endpoints;
        head = &controller->registers->HcBulkHeadED;
    }
    previous = 0;
    current = *list;
    // @hack redundant: the endpoint is already on the list, so the loop never
    // reaches the null terminator
    do {
        if (endpoint == current) {
            break;
        }
        previous = current;
        current = current->next_endpoint;
    } while (current);
    if (previous) {
        previous->next_endpoint = current->next_endpoint;
        previous->next = current->next;
    } else {
        *list = current->next_endpoint;
        *head = current->next;
    }
}

// reverse the requested number of low bits in value
ULONG __fastcall ohcd_reverse_bits(ULONG bits, ULONG value)
{
    ULONG reversed = 0;
    ULONG i;

    for (i = 0; i < bits; i++) {
        reversed = reversed * 2 + (value & 1);
        value >>= 1;
    }
    return reversed;
}

#define INTERRUPT_LIST_BITS 5 // frame number bits selecting the interrupt list

// redirect every frame list reaching node to the physical address next. on each
// branch, link the last endpoint of the first nonempty node to next. for an
// empty branch, update the leaf's InterruptTable entry directly
void __fastcall ohcd_link_node(OhcdController *controller, ULONG next,
                               UCHAR node)
{
    UCHAR child;
    UCHAR i;

    if (node >= OHCI_INTERRUPT_LISTS) {
        controller->schedule.hcca->InterruptTable[ohcd_reverse_bits(
            INTERRUPT_LIST_BITS, node - OHCI_INTERRUPT_LISTS)] = next;
    } else {
        child = (node << 1) + 1;
        for (i = 0; i < 2; i++) {
            OhcdScheduleNode *below = &controller->schedule.nodes[child];

            if (!below->first) {
                ohcd_link_node(controller, next, child);
            } else {
                below->last->next = next;
            }
            // node 0's second child would be itself
            child = node << 1;
            if (!child) {
                break;
            }
        }
    }
}

#define FRAME_BIT_TIMES 12000 // at full speed, and more than any load

ULONG __fastcall ohcd_schedule_endpoint(OhcdController *controller,
                                        OhcdEndpoint *endpoint)
{
    UCHAR best;
    UCHAR index;
    UCHAR first;
    UCHAR last;
    USHORT least;
    OhcdScheduleNode *scheduled;
    OhcdEndpoint *above;
    OhcdSchedule *schedule = &controller->schedule;
    OhcdScheduleNode *nodes = schedule->nodes;

    if (endpoint->type == USB_ENDPOINT_TYPE_INTERRUPT) {
        UCHAR period = OHCI_INTERRUPT_LISTS;
        UCHAR node;
        UCHAR period_last;

        while (period > endpoint->interval) {
            period >>= 1;
        }
        period_last = period * 2 - 1;
        least = FRAME_BIT_TIMES;
        for (node = period; node <= period_last; node++) {
            USHORT load = schedule->nodes[node].bandwidth +
                          schedule->nodes[node].bandwidth_above +
                          schedule->nodes[node].busiest_below;

            if (load < least) {
                least = load;
                best = node;
            }
        }
    } else {
        least = schedule->nodes[0].busiest_below + schedule->nodes[0].bandwidth;
        best = 0;
    }
    if (endpoint->bandwidth + least > controller->limits.bandwidth) {
        return USBD_STATUS_NO_BANDWIDTH;
    }
    endpoint->node = best;
    scheduled = &schedule->nodes[best];
    scheduled->bandwidth += endpoint->bandwidth;
    // add this endpoint's bandwidth to bandwidth_above on every descendant
    if (best == 0) {
        first = last = 1;
    } else {
        first = best << 1;
        last = (best << 1) + 1;
    }
    // @hack spelling: last is always odd, so < and <= give the same result here
    while (last <= OHCD_SCHEDULE_NODES) {
        UCHAR node;

        for (node = first; node <= last; node++) {
            schedule->nodes[node].bandwidth_above += endpoint->bandwidth;
        }
        first <<= 1;
        last = last * 2 + 1;
    }
    // each parent records the larger of its children's total loads in
    // busiest_below. stop when the sibling already determines that maximum
    index = best;
    while (index > 1) {
        UCHAR sibling = index ^ 1;
        UCHAR parent;

        if (nodes[index].busiest_below + nodes[index].bandwidth <=
            nodes[sibling].busiest_below + nodes[sibling].bandwidth) {
            break;
        }
        parent = index >> 1;
        nodes[parent].busiest_below =
            nodes[index].busiest_below + nodes[index].bandwidth;
        index = parent;
    }
    if (index == 1) {
        nodes[0].busiest_below = nodes[1].busiest_below + nodes[1].bandwidth;
    }
    if (!scheduled->first) {
        UCHAR ancestor = best >> 1;

        while (!schedule->nodes[ancestor].first && ancestor) {
            ancestor >>= 1;
        }
        above = schedule->nodes[ancestor].first;
        if (above) {
            endpoint->next = above->physical;
        }
        scheduled->first = endpoint;
        scheduled->last = endpoint;
        endpoint->next_endpoint = 0;
    } else {
        endpoint->next_endpoint = scheduled->first;
        scheduled->first = endpoint;
        endpoint->next = endpoint->next_endpoint->physical;
    }
    ohcd_link_node(controller, endpoint->physical, best);
    return USBD_STATUS_SUCCESS;
}

void __fastcall ohcd_unschedule_endpoint(OhcdController *controller,
                                         OhcdEndpoint *endpoint)
{
    OhcdSchedule *schedule = &controller->schedule;
    OhcdScheduleNode *nodes = schedule->nodes;
    USHORT bandwidth = endpoint->bandwidth;
    OhcdEndpoint *previous = 0;
    UCHAR index = endpoint->node;
    OhcdScheduleNode *scheduled = &schedule->nodes[index];
    OhcdEndpoint *current = scheduled->first;
    OhcdEndpoint *next;
    ULONG physical;
    UCHAR first;
    UCHAR last;

    // @hack redundant: the endpoint is already on the list, so the loop never
    // reaches the null terminator
    do {
        if (current == endpoint) {
            break;
        }
        previous = current;
        current = current->next_endpoint;
    } while (current);
    next = current->next_endpoint;
    if (!next) {
        scheduled->last = previous;
        physical = 0;
        if (index) {
            UCHAR ancestor = index >> 1;

            while (!schedule->nodes[ancestor].first && ancestor) {
                ancestor >>= 1;
            }
            next = schedule->nodes[ancestor].first;
        }
        if (next) {
            physical = next->physical;
        }
    } else {
        physical = next->physical;
    }
    if (!previous) {
        scheduled->first = current->next_endpoint;
        ohcd_link_node(controller, physical, index);
    } else {
        previous->next_endpoint = current->next_endpoint;
        previous->next = physical;
    }
    scheduled->bandwidth -= bandwidth;
    // remove this endpoint's bandwidth from bandwidth_above on every descendant
    first = last = index;
    if (index == 0) {
        first = last = 1;
    } else {
        first <<= 1;
        last = last * 2 + 1;
    }
    // @hack spelling: last is always odd, so the <= in the while test can be <
    while (last <= OHCD_SCHEDULE_NODES) {
        UCHAR node;

        for (node = first; node <= last; node++) {
            schedule->nodes[node].bandwidth_above -= endpoint->bandwidth;
        }
        first <<= 1;
        last = last * 2 + 1;
    }
    // recompute busiest_below up the tree until the sibling determines the
    // maximum
    while (index > 1) {
        UCHAR sibling = index ^ 1;
        UCHAR parent = index >> 1;

        if (nodes[index].busiest_below + nodes[index].bandwidth <=
            nodes[sibling].busiest_below + nodes[sibling].bandwidth) {
            if (nodes[sibling].busiest_below + nodes[sibling].bandwidth ==
                nodes[parent].busiest_below) {
                break;
            }
            index = sibling;
        }
        nodes[parent].busiest_below =
            nodes[index].busiest_below + nodes[index].bandwidth;
        index = parent;
    }
    if (index == 1) {
        nodes[0].busiest_below = nodes[1].busiest_below + nodes[1].bandwidth;
    }
}

BOOLEAN __stdcall ohcd_interrupt(void *interrupt, OhcdController *controller)
{
    OhciRegisters *registers = controller->registers;
    ULONG enabled;
    ULONG status;

    ohcd_interrupt_count++;
    enabled = registers->HcInterruptEnable;
    status = registers->HcInterruptStatus & enabled;
    if (!status || !(enabled & OHCI_INTERRUPT_MASTER_ENABLE)) {
        return FALSE;
    }
    registers->HcInterruptDisable = OHCI_INTERRUPT_MASTER_ENABLE;
    if (status & OHCI_INTERRUPT_SCHEDULING_OVERRUN) {
        registers->HcInterruptStatus = OHCI_INTERRUPT_SCHEDULING_OVERRUN;
        status &= ~OHCI_INTERRUPT_SCHEDULING_OVERRUN;
    }
    if (status & OHCI_INTERRUPT_FRAME_NUMBER_OVERFLOW) {
        controller->frame_high +=
            2 * FRAME_NUMBER_HALF -
            ((controller->schedule.hcca->FrameNumber ^ controller->frame_high) &
             FRAME_NUMBER_HALF);
        registers->HcInterruptStatus = OHCI_INTERRUPT_FRAME_NUMBER_OVERFLOW;
        status &= ~OHCI_INTERRUPT_FRAME_NUMBER_OVERFLOW;
    }
    if (status) {
        controller->interrupts = status;
        KeInsertQueueDpc(&controller->dpc, 0, 0);
    } else {
        controller->registers->HcInterruptEnable = OHCI_INTERRUPT_MASTER_ENABLE;
    }
    return TRUE;
}

ULONG __fastcall ohcd_get_frame(OhcdController *controller)
{
    ULONG high = controller->frame_high;
    ULONG number = controller->schedule.hcca->FrameNumber;

    return ((number & (FRAME_NUMBER_HALF - 1)) | high) +
           ((number ^ high) & FRAME_NUMBER_HALF);
}

#define APU_SAMPLE_COUNT (*(volatile ULONG *)0xfe80200c)
#define FRAME_SAMPLES 48 // audio samples per USB frame at 48 kHz
#define SYNC_WAIT_FRAMES 20 // minimum frames between measurements
#define SYNC_HOLD_FRAMES 25000 // frames to tolerate steady drift
#define SYNC_DRIFT_JUMP 3 // reset after a larger change in frames

void __fastcall ohcd_sync_frames(OhcdController *controller)
{
    ULONG high = controller->frame_high;
    ULONG number;
    ULONG samples;
    ULONG frame;
    ULONG elapsed;
    LONG lead;
    LONG drift;
    LONG previous;
    LONG change;
    OhciRegisters *registers;
    OhciFrameInterval interval;

    // the two counts must be read together
    _disable();
    number = controller->schedule.hcca->FrameNumber;
    samples = APU_SAMPLE_COUNT;
    _enable();
    frame = ((number & (FRAME_NUMBER_HALF - 1)) | high) +
            ((number ^ high) & FRAME_NUMBER_HALF);
    elapsed = frame - controller->sync_frame;
    if (elapsed < SYNC_WAIT_FRAMES) {
        return;
    }
    lead = frame * FRAME_SAMPLES - samples;
    // @bug logic: an initial lead of zero leaves sync_offset at its sentinel
    // value. the next measurement starts over
    if (!controller->sync_offset) {
        controller->sync_drift = 0;
        controller->sync_offset = lead;
        controller->sync_frame = frame;
        return;
    }
    drift = lead - controller->sync_offset;
    // @bug arithmetic: division truncates toward zero. adding 47 to negative
    // drift moves the one-frame threshold to -95 samples. positive drift
    // reaches one frame at 48 samples
    if (drift < 0) {
        drift += FRAME_SAMPLES - 1;
    }
    drift /= FRAME_SAMPLES;
    previous = controller->sync_drift;
    change = drift - previous;
    if (!change) {
        if (!drift || elapsed <= SYNC_HOLD_FRAMES) {
            return;
        }
        controller->sync_frame = frame;
    } else {
        controller->sync_drift = drift;
        controller->sync_frame = frame;
        if (change > SYNC_DRIFT_JUMP) {
            controller->sync_drift = 0;
            controller->sync_offset = lead;
            controller->sync_frame = frame;
            return;
        }
        if (change < -SYNC_DRIFT_JUMP) {
            controller->sync_drift = 0;
            controller->sync_offset = lead;
            controller->sync_frame = frame;
            return;
        }
        // no adjustment if the drift moves toward zero or crosses it
        if (!drift ||
            !(change > 0 && previous >= 0 || change < 0 && previous <= 0)) {
            return;
        }
    }
    registers = controller->registers;
    interval.value = registers->HcFmInterval;
    if (drift > 0) {
        if (interval.bits.FrameInterval < OHCD_FRAME_INTERVAL_MAX) {
            interval.bits.FrameInterval++;
        }
    } else if (interval.bits.FrameInterval > OHCD_FRAME_INTERVAL_MIN) {
        interval.bits.FrameInterval--;
    }
    interval.bits.FrameIntervalToggle ^= 1;
    registers->HcFmInterval = interval.value;
}
