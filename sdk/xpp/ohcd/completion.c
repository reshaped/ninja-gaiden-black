// deferred request completion, isochronous endpoints and transfer descriptor
// allocation

#include <string.h>
#include <windef.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include "xboxkrnl/memory.h"
#include "xboxkrnl/thread.h"
#include "xpp/section.h"
#include "xpp/ohcd/completion.h"
#include "xpp/ohcd/controller.h"
#include "xpp/ohcd/descriptor.h"
#include "xpp/ohcd/isochronous.h"
#include "xpp/ohcd/ohci.h"
#include "xpp/ohcd/schedule.h"
#include "xpp/ohcd/transfer.h"
#include "xpp/urb.h"
#include "xpp/usb.h"
#include "xpp/usbd/usbd.h"

void __fastcall ohcd_finish_isochronous_close(OhcdController *controller,
                                              Urb *urb);
void __fastcall ohcd_isochronous_done(OhcdController *controller,
                                      OhcdIsochronousDescriptor *descriptor);

// finish one of the endpoint's pauses. the last lets it be served again
static __inline void ohcd_finish_pause(OhcdEndpoint *endpoint)
{
    if (!--endpoint->pauses) {
        endpoint->flags &= ~OHCD_ENDPOINT_PAUSING;
        endpoint->control.bits.skip = 0;
    }
}

// the bytes that a descriptor has moved. those left run from buffer to
// buffer_end, which may lie in the next page
static __forceinline ULONG ohcd_bytes_moved(OhcdTransferDescriptor *descriptor)
{
    ULONG moved;

    if (descriptor->buffer) {
        LONG current = descriptor->buffer & (PAGE_SIZE - 1);
        LONG end = descriptor->buffer_end & (PAGE_SIZE - 1);

        if (end >= current) {
            moved = descriptor->length - end + current;
        } else {
            moved = descriptor->length - end + current - PAGE_SIZE;
        }
        moved--;
    } else {
        moved = descriptor->length;
    }
    return moved;
}

// end a transfer that has left the controller, and drop any cancel of it
void __fastcall ohcd_complete_urb(OhcdController *controller,
                                  OhcdEndpoint *endpoint, Urb *urb)
{
    endpoint->queue.transfer.programmed--;
    if (urb->transfer.buffer) {
        MmLockUnlockBufferPages(urb->transfer.buffer,
                                urb->transfer.buffer_length, TRUE);
    }
    if (urb->transfer.state & URB_CANCELLING) {
        Urb *previous = 0;
        Urb *current;

        for (current = controller->cancelling; current;
             current = current->transfer.next) {
            if (urb == current) {
                break;
            }
            previous = current;
        }
        if (current) {
            if (!previous) {
                controller->cancelling = current->transfer.next;
            } else {
                previous->transfer.next = current->transfer.next;
            }
            current->transfer.next = 0;
            ohcd_finish_pause(endpoint);
        }
    }
    urb->transfer.state |= URB_DONE;
    usbd_complete_request(urb);
}

// release one descriptor from the control, bulk or interrupt budget and restart
// transfers waiting for space
void __fastcall ohcd_release_descriptor(OhcdController *controller,
                                        OhcdEndpoint *endpoint)
{
    switch (endpoint->type) {
    case USB_ENDPOINT_TYPE_CONTROL:
        ohcd_pools.control_descriptors_free++;
        ohcd_start_control_transfers(controller);
        break;
    case USB_ENDPOINT_TYPE_BULK:
        ohcd_pools.bulk_descriptors_free++;
        ohcd_start_bulk_transfers(controller);
        break;
    case USB_ENDPOINT_TYPE_INTERRUPT:
        endpoint->queue.transfer.interrupt_descriptors--;
        ohcd_start_interrupt_transfers(controller, endpoint);
        break;
    }
}

// finish a descriptor ended by an error or cancel, then the rest of its
// transfer, starting at the endpoint head. a short packet that the
// transfer allows counts as success, and a control transfer continues to
// its status stage
void __fastcall ohcd_finish_transfer_early(OhcdController *controller,
                                           OhcdTransferDescriptor *descriptor)
{
    Urb *urb = descriptor->urb;
    OhcdEndpoint *endpoint = descriptor->endpoint;
    BOOLEAN failed = TRUE;
    ULONG next;
    UCHAR last;

    if (descriptor->control.bits.condition_code == OHCI_CC_DATA_UNDERRUN &&
        urb->transfer.short_ok) {
        urb->transfer.length += ohcd_bytes_moved(descriptor);
        urb->status = USBD_STATUS_SUCCESS;
        failed = FALSE;
    } else {
        // @hack redundant: a store of the status that the next store gives a
        // cancelled transfer anyway
        if (descriptor->control.bits.condition_code == OHCI_CC_CANCELED) {
            urb->status = USBD_STATUS_CANCELED;
        }
        urb->status =
            descriptor->control.bits.condition_code | USBD_STATUS_HALTED;
    }
    next = endpoint->head & OHCI_ADDRESS_MASK;
    do {
        last = descriptor->flags & OHCD_TRANSFER_LAST;
        ohcd_free_transfer(descriptor);
        ohcd_release_descriptor(controller, endpoint);
        descriptor = (OhcdTransferDescriptor *)OHCD_VIRTUAL(next);
        next = descriptor->next;
        if (descriptor->kind == OHCD_TRANSFER_STATUS && !failed) {
            break;
        }
    } while (!last);
    endpoint->head = (endpoint->head & ~OHCI_ADDRESS_MASK) |
                     (descriptor->physical & OHCI_ADDRESS_MASK);
    if (last) {
        ohcd_complete_urb(controller, endpoint, urb);
    }
    if (endpoint->type == USB_ENDPOINT_TYPE_CONTROL || !failed) {
        endpoint->head &= ~OHCI_HEAD_HALTED;
    }
}

// end a descriptor that the controller is done with or that was cancelled. its
// transfer ends with its last descriptor
void __fastcall ohcd_finish_descriptor(OhcdController *controller,
                                       OhcdTransferDescriptor *descriptor)
{
    OhcdEndpoint *endpoint = descriptor->endpoint;
    Urb *urb = descriptor->urb;
    UCHAR last;

    // a setup stage's buffer is 0 once its packet has moved, so the descriptor
    // that held the packet is found from buffer_end
    if (descriptor->kind == OHCD_TRANSFER_SETUP) {
        ohcd_free_transfer((OhcdTransferDescriptor *)OHCD_VIRTUAL(
            descriptor->buffer_end - (sizeof(UsbSetupPacket) - 1)));
        ohcd_pools.control_descriptors_free++;
    }
    if (descriptor->control.bits.condition_code != OHCI_CC_NO_ERROR) {
        ohcd_finish_transfer_early(controller, descriptor);
        return;
    }
    urb->transfer.length += ohcd_bytes_moved(descriptor);
    last = descriptor->flags & OHCD_TRANSFER_LAST;
    ohcd_free_transfer(descriptor);
    ohcd_release_descriptor(controller, endpoint);
    if (last) {
        urb->status = USBD_STATUS_SUCCESS;
        ohcd_complete_urb(controller, endpoint, urb);
    }
}

// finish the cancels of paused endpoints, and return whether any still waits
BOOLEAN __fastcall ohcd_finish_cancels(OhcdController *controller, ULONG frame)
{
    Urb *waiting = 0;

    while (controller->cancelling) {
        Urb *urb = controller->cancelling;
        OhcdEndpoint *endpoint;

        controller->cancelling = urb->transfer.next;
        endpoint = urb->endpoint;
        if (frame < endpoint->pause_frame) {
            urb->transfer.next = waiting;
            waiting = urb;
        } else if (endpoint->flags & OHCD_ENDPOINT_PAUSE_LATE) {
            endpoint->pause_frame = frame + 1;
            endpoint->flags &= ~OHCD_ENDPOINT_PAUSE_LATE;
            urb->transfer.next = waiting;
            waiting = urb;
        } else {
            ULONG previous = 0;
            ULONG physical = endpoint->head & OHCI_ADDRESS_MASK;
            ULONG first = physical;
            OhcdTransferDescriptor *descriptor =
                (OhcdTransferDescriptor *)OHCD_VIRTUAL(physical);

            while (urb != descriptor->urb && physical != endpoint->tail) {
                previous = physical;
                physical = descriptor->next;
                descriptor = (OhcdTransferDescriptor *)OHCD_VIRTUAL(physical);
            }
            // ohcd_finish_transfer_early finds the rest of the transfer's
            // descriptors at the head, so the head is moved there. those before
            // the transfer are then linked past it, and the head is put back
            endpoint->head = (endpoint->head & ~OHCI_ADDRESS_MASK) |
                             (descriptor->next & OHCI_ADDRESS_MASK);
            descriptor->control.bits.condition_code = OHCI_CC_CANCELED;
            ohcd_finish_descriptor(controller, descriptor);
            if (previous) {
                ((OhcdTransferDescriptor *)OHCD_VIRTUAL(previous))->next =
                    endpoint->head & OHCI_ADDRESS_MASK;
                endpoint->head = (endpoint->head & ~OHCI_ADDRESS_MASK) |
                                 (first & OHCI_ADDRESS_MASK);
            }
            ohcd_finish_pause(endpoint);
        }
    }
    controller->cancelling = waiting;
    return waiting != 0;
}

// cancel an endpoint's transfers and leave it no descriptor, not even a tail
void __fastcall ohcd_flush_endpoint(OhcdController *controller,
                                    OhcdEndpoint *endpoint)
{
    // @hack spelling: the done flag ends the loop in place of a break
    BOOLEAN done = FALSE;

    while (!done) {
        ULONG physical = endpoint->head & OHCI_ADDRESS_MASK;
        OhcdTransferDescriptor *descriptor;

        if (!physical) {
            break;
        }
        descriptor = (OhcdTransferDescriptor *)OHCD_VIRTUAL(physical);
        if (physical != endpoint->tail) {
            descriptor->control.bits.condition_code = OHCI_CC_CANCELED;
            endpoint->head = (endpoint->head & ~OHCI_ADDRESS_MASK) |
                             (descriptor->next & OHCI_ADDRESS_MASK);
            ohcd_finish_descriptor(controller, descriptor);
        } else {
            endpoint->tail = 0;
            endpoint->head &= ~OHCI_ADDRESS_MASK;
            ohcd_free_transfer(descriptor);
            done = TRUE;
        }
    }
}

// finish the aborts of paused endpoints, and return whether any still waits
BOOLEAN __fastcall ohcd_finish_aborts(OhcdController *controller, ULONG frame)
{
    Urb *waiting = 0;

    while (controller->aborting) {
        Urb *urb = controller->aborting;
        OhcdEndpoint *endpoint;

        // @bug memory: the aborts are linked through close.next, but the next
        // is read from transfer.next, which lies beyond the request's close
        // case. the walk goes on to whatever that word holds. nothing in the
        // game sends an abort
        controller->aborting = urb->transfer.next;
        endpoint = urb->endpoint;
        if (frame < endpoint->pause_frame) {
            urb->close.next = waiting;
            waiting = urb;
        } else if (endpoint->flags & OHCD_ENDPOINT_PAUSE_LATE) {
            endpoint->pause_frame = frame + 1;
            endpoint->flags &= ~OHCD_ENDPOINT_PAUSE_LATE;
            urb->close.next = waiting;
            waiting = urb;
        } else {
            ohcd_flush_endpoint(controller, endpoint);
            ohcd_finish_pause(endpoint);
            urb->status = USBD_STATUS_SUCCESS;
            usbd_complete_request(urb);
        }
    }
    controller->aborting = waiting;
    return waiting != 0;
}

// finish the closes of paused endpoints, and return whether any still waits
BOOLEAN __fastcall ohcd_finish_closes(OhcdController *controller, ULONG frame)
{
    Urb *waiting = 0;

    while (controller->closing) {
        Urb *urb = controller->closing;
        OhcdEndpoint *endpoint;

        controller->closing = urb->close.next;
        endpoint = urb->endpoint;
        if (frame < endpoint->pause_frame) {
            urb->close.next = waiting;
            waiting = urb;
        } else if (endpoint->flags & OHCD_ENDPOINT_PAUSE_LATE) {
            endpoint->flags &= ~OHCD_ENDPOINT_PAUSE_LATE;
            urb->close.next = waiting;
            waiting = urb;
        } else if (urb->function == URB_FUNCTION_CLOSE_ISOCHRONOUS_ENDPOINT) {
            ohcd_finish_isochronous_close(controller, urb);
        } else {
            ohcd_flush_endpoint(controller, endpoint);
            if (urb->close.toggles) {
                ULONG bit = 1 << endpoint->control.bits.endpoint_number;

                if (endpoint->control.bits.direction == OHCI_DIRECTION_IN) {
                    bit <<= URB_TOGGLES_IN_SHIFT;
                }
                if (endpoint->head & OHCI_HEAD_TOGGLE_CARRY) {
                    *urb->close.toggles |= bit;
                } else {
                    *urb->close.toggles &= ~bit;
                }
            }
            endpoint->next_endpoint = ohcd_pools.free_endpoints;
            ohcd_pools.free_endpoints = endpoint;
            urb->status = USBD_STATUS_SUCCESS;
            usbd_complete_request(urb);
        }
    }
    controller->closing = waiting;
    return waiting != 0;
}

void __stdcall ohcd_dpc(KDPC *dpc, OhcdController *controller, void *argument_1,
                        void *argument_2)
{
    OhciRegisters *registers = controller->registers;
    ULONG interrupts = controller->interrupts;
    BOOLEAN waiting = FALSE;
    ULONG frame;

    controller->interrupts = 0;
    ohcd_sync_frames(controller);
    if (interrupts & OHCI_INTERRUPT_WRITEBACK_DONE_HEAD) {
        ULONG physical =
            controller->schedule.hcca->DoneHead & OHCI_ADDRESS_MASK;

        controller->schedule.hcca->DoneHead = 0;
        if (physical) {
            OhcdTransferDescriptor *done = 0;
            OhcdTransferDescriptor *descriptor;

            // the done list runs newest first, so it is turned round. each next
            // becomes the driver's address of the descriptor done after it
            do {
                descriptor = (OhcdTransferDescriptor *)OHCD_VIRTUAL(physical);
                physical = descriptor->next;
                descriptor->next = (ULONG)done;
                done = descriptor;
            } while (physical);
            do {
                descriptor = done;
                done = (OhcdTransferDescriptor *)descriptor->next;
                if (descriptor->control.bits.isochronous) {
                    ohcd_isochronous_done(
                        controller, (OhcdIsochronousDescriptor *)descriptor);
                } else {
                    ohcd_finish_descriptor(controller, descriptor);
                }
            } while (done);
        }
        interrupts &= ~OHCI_INTERRUPT_WRITEBACK_DONE_HEAD;
        registers->HcInterruptStatus = OHCI_INTERRUPT_WRITEBACK_DONE_HEAD;
        controller->registers->HcCommandStatus =
            OHCI_COMMAND_CONTROL_LIST_FILLED | OHCI_COMMAND_BULK_LIST_FILLED;
    }
    if (interrupts & OHCI_INTERRUPT_START_OF_FRAME) {
        interrupts &= ~OHCI_INTERRUPT_START_OF_FRAME;
        registers->HcInterruptStatus = OHCI_INTERRUPT_START_OF_FRAME;
        registers->HcInterruptDisable = OHCI_INTERRUPT_START_OF_FRAME;
    }
    frame = ohcd_get_frame(controller);
    if (ohcd_finish_cancels(controller, frame)) {
        waiting = TRUE;
    }
    if (ohcd_finish_aborts(controller, frame)) {
        waiting = TRUE;
    }
    if (ohcd_finish_closes(controller, frame)) {
        waiting = TRUE;
    }
    if (waiting) {
        controller->registers->HcInterruptStatus =
            OHCI_INTERRUPT_START_OF_FRAME;
        controller->registers->HcInterruptEnable =
            OHCI_INTERRUPT_START_OF_FRAME;
    }
    if (interrupts & OHCI_INTERRUPT_ROOT_HUB_STATUS_CHANGE) {
        ohcd_root_hub_interrupt(controller);
        interrupts &= ~OHCI_INTERRUPT_ROOT_HUB_STATUS_CHANGE;
        registers->HcInterruptStatus = OHCI_INTERRUPT_ROOT_HUB_STATUS_CHANGE;
    }
    if (interrupts) {
        registers->HcInterruptStatus = interrupts;
    }
    registers->HcInterruptEnable = OHCI_INTERRUPT_MASTER_ENABLE;
}

OhcdIsochronousBuffer *ohcd_allocate_isochronous(void)
{
    OhcdIsochronousBuffer *buffer = ohcd_pools.free_isochronous;

    if (buffer) {
        ohcd_pools.free_isochronous = buffer->next_free;
    }
    return buffer;
}

ULONG __fastcall ohcd_open_isochronous(OhcdController *controller, Urb *urb)
{
    ULONG count = ohcd_pools.isochronous_descriptors;
    KIRQL irql = KeRaiseIrqlToDpcLevel();
    OhcdIsochronousBuffer *buffer = ohcd_allocate_isochronous();
    OhcdEndpoint *endpoint;
    ULONG status;
    UCHAR i;
    ULONG physical;

    if (!buffer) {
        status = USBD_STATUS_NO_MEMORY;
    } else {
        memset(buffer, 0,
               count * sizeof(OhcdIsochronousDescriptor) +
                   sizeof(OhcdEndpoint));
        endpoint = (OhcdEndpoint *)((UCHAR *)buffer +
                                    count * sizeof(OhcdIsochronousDescriptor));
        endpoint->queue.isochronous.descriptors =
            (OhcdIsochronousDescriptor *)buffer;
        endpoint->physical = OHCD_PHYSICAL(endpoint);
        endpoint->type = USB_ENDPOINT_TYPE_ISOCHRONOUS;
        endpoint->interval = 1;
        endpoint->bandwidth =
            usbd_bandwidth(urb->isochronous_open.max_packet,
                           USB_ENDPOINT_TYPE_ISOCHRONOUS, FALSE);
        endpoint->queue.isochronous.count = (UCHAR)count;
        endpoint->flags =
            urb->isochronous_open.flags & OHCD_ENDPOINT_CONTINUOUS;
        endpoint->control.bits.function_address =
            urb->isochronous_open.function_address;
        endpoint->control.bits.endpoint_number =
            urb->isochronous_open.endpoint_address;
        endpoint->control.bits.direction =
            urb->isochronous_open.endpoint_address & USB_ENDPOINT_IN
                ? OHCI_DIRECTION_IN
                : OHCI_DIRECTION_OUT;
        endpoint->control.bits.low_speed = 0;
        endpoint->control.bits.skip = 1;
        endpoint->control.bits.isochronous = 1;
        endpoint->control.bits.max_packet = urb->isochronous_open.max_packet;
        // a head that is the tail leaves the controller nothing to carry out
        physical = OHCD_PHYSICAL(endpoint->queue.isochronous.descriptors);
        // @hack redundant: the head's low bits, which the memset has cleared
        endpoint->head = (endpoint->head & ~OHCI_ADDRESS_MASK) |
                         (physical & OHCI_ADDRESS_MASK);
        endpoint->tail = physical;
        // previous circles the ring, but next ends at the last descriptor
        for (i = 0; i < count; i++) {
            ULONG next =
                OHCD_PHYSICAL(&endpoint->queue.isochronous.descriptors[i]) +
                sizeof(OhcdIsochronousDescriptor);

            endpoint->queue.isochronous.descriptors[i].previous = i - 1;
            endpoint->queue.isochronous.descriptors[i].index = i;
            endpoint->queue.isochronous.descriptors[i].endpoint = endpoint;
            // @hack redundant: context and complete, which the memset clears
            endpoint->queue.isochronous.descriptors[i].context = 0;
            endpoint->queue.isochronous.descriptors[i].complete = 0;
            endpoint->queue.isochronous.descriptors[i]
                .control.bits.isochronous = 1;
            endpoint->queue.isochronous.descriptors[i].next = next;
        }
        endpoint->queue.isochronous.descriptors[i - 1].next = 0;
        endpoint->queue.isochronous.descriptors[0].previous = i - 1;
        status = ohcd_schedule_endpoint(controller, endpoint);
        if (USBD_SUCCESS(status)) {
            urb->endpoint = endpoint;
        } else {
            urb->endpoint = 0;
            buffer->next_free = ohcd_pools.free_isochronous;
            ohcd_pools.free_isochronous = buffer;
        }
    }
    urb->status = status;
    KfLowerIrql(irql);
    return status;
}

ULONG __fastcall ohcd_close_isochronous(OhcdController *controller, Urb *urb)
{
    OhcdEndpoint *endpoint = urb->endpoint;
    KIRQL irql = KeRaiseIrqlToDpcLevel();

    ohcd_unschedule_endpoint(controller, endpoint);
    ohcd_pause_endpoint(controller, endpoint);
    urb->close.next = controller->closing;
    controller->closing = urb;
    KfLowerIrql(irql);
    return USBD_STATUS_PENDING;
}

// unlock the pages that an isochronous endpoint's queued requests hold, free
// the endpoint, and end its close
void __fastcall ohcd_finish_isochronous_close(OhcdController *controller,
                                              Urb *urb)
{
    OhcdEndpoint *endpoint = urb->endpoint;
    // the oldest queued descriptor has ring index (next - programmed) modulo
    // count
    ULONG index = endpoint->queue.isochronous.next -
                  endpoint->queue.isochronous.programmed +
                  endpoint->queue.isochronous.count;
    OhcdIsochronousBuffer *buffer;

    while (endpoint->queue.isochronous.programmed--) {
        OhcdIsochronousDescriptor *descriptor;

        index %= endpoint->queue.isochronous.count;
        descriptor = &endpoint->queue.isochronous.descriptors[index++];
        MmLockUnlockPhysicalPage(descriptor->buffer, TRUE);
        if ((descriptor->buffer ^ descriptor->buffer_end) & ~(PAGE_SIZE - 1)) {
            MmLockUnlockPhysicalPage(descriptor->buffer_end, TRUE);
        }
    }
    buffer = (OhcdIsochronousBuffer *)((UCHAR *)endpoint -
                                       endpoint->queue.isochronous.count *
                                           sizeof(OhcdIsochronousDescriptor));
    buffer->next_free = ohcd_pools.free_isochronous;
    ohcd_pools.free_isochronous = buffer;
    urb->status = USBD_STATUS_SUCCESS;
    usbd_complete_request(urb);
}

ULONG __fastcall ohcd_queue_isochronous(OhcdController *controller, Urb *urb)
{
    ULONG status = USBD_STATUS_SUCCESS;
    OhcdEndpoint *endpoint = urb->endpoint;
    KIRQL irql = KeRaiseIrqlToDpcLevel();

    if (endpoint->queue.isochronous.count ==
        endpoint->queue.isochronous.programmed) {
        status = USBD_STATUS_RING_FULL;
    } else {
        OhcdIsochronousDescriptor *descriptor =
            &endpoint->queue.isochronous
                 .descriptors[endpoint->queue.isochronous.next];
        OhcdIsochronousRequest *request;
        ULONG frame;
        ULONG i;
        ULONG start;
        ULONG offset;
        ULONG length;

        request = urb->isochronous_queue.request;
        endpoint->queue.isochronous.next =
            (endpoint->queue.isochronous.next + 1) %
            endpoint->queue.isochronous.count;
        descriptor->complete = request->complete;
        descriptor->context = request->context;
        // @hack redundant: the endpoint, which ohcd_open_isochronous gave every
        // descriptor of the ring
        descriptor->endpoint = endpoint;
        descriptor->control.bits.delay_interrupt =
            urb->isochronous_queue.delay_interrupt;
        descriptor->control.bits.frame_count = request->frames - 1;
        offset = (ULONG)request->buffer & (PAGE_SIZE - 1);
        start = offset;
        for (i = 0; i < request->frames; i++) {
            descriptor->offsets[i] =
                (USHORT)(offset | OHCI_OFFSET_NOT_ACCESSED);
            offset += request->lengths[i];
        }
        length = offset - start;
        MmLockUnlockBufferPages(request->buffer, length, FALSE);
        descriptor->buffer = MmGetPhysicalAddress(request->buffer);
        descriptor->buffer_end =
            MmGetPhysicalAddress(request->buffer + length - 1);
        if (endpoint->flags & OHCD_ENDPOINT_CONTINUOUS) {
            memcpy(descriptor->saved_offsets, descriptor->offsets,
                   sizeof(descriptor->offsets));
        }
        // start after the frames already assigned, or on the next frame if
        // those frames have passed
        if (endpoint->flags & OHCD_ENDPOINT_STARTED) {
            frame = ohcd_get_frame(controller) + 1;
            if ((LONG)(endpoint->queue.isochronous.frame - frame) > 0) {
                frame = endpoint->queue.isochronous.frame;
            }
            descriptor->control.bits.starting_frame = frame;
            endpoint->queue.isochronous.frame = request->frames + frame;
        }
        // the descriptor that fills the ring stays the tail until another ends,
        // so the controller has at most count - 1 requests at once
        endpoint->queue.isochronous.programmed++;
        if (endpoint->queue.isochronous.programmed !=
            endpoint->queue.isochronous.count) {
            endpoint->tail = descriptor->next;
        }
    }
    KfLowerIrql(irql);
    urb->status = status;
    usbd_complete_request(urb);
    return status;
}

// the most frames past the next that a start may name
#define START_FRAMES_AHEAD_MAX 1024

ULONG __fastcall ohcd_start_isochronous(OhcdController *controller, Urb *urb)
{
    ULONG status = USBD_STATUS_SUCCESS;
    OhcdEndpoint *endpoint = urb->endpoint;
    KIRQL irql = KeRaiseIrqlToDpcLevel();
    ULONG frame;
    ULONG start;
    UCHAR index;

    if (endpoint->flags & OHCD_ENDPOINT_STARTED) {
        status = USBD_STATUS_ALREADY_STARTED;
        goto done;
    }
    frame = ohcd_get_frame(controller);
    if (endpoint->flags & OHCD_ENDPOINT_STOPPING) {
        endpoint->flags &= ~OHCD_ENDPOINT_STOPPING;
        // @bug logic: only a start in pause_frame itself waits. a start in an
        // earlier frame goes on at once, and rewrites descriptors that the
        // controller may still be carrying out
        if (endpoint->pause_frame == frame) {
            LARGE_INTEGER interval;

            KfLowerIrql(irql);
            interval.QuadPart = MS_FROM_NOW(1);
            KeDelayExecutionThread(KernelMode, FALSE, &interval);
            irql = KeRaiseIrqlToDpcLevel();
        }
        frame = ohcd_get_frame(controller);
    }
    if ((endpoint->flags & OHCD_ENDPOINT_CONTINUOUS) &&
        endpoint->queue.isochronous.count !=
            endpoint->queue.isochronous.programmed) {
        status = USBD_STATUS_RING_NOT_FULL;
        goto done;
    }
    start = frame + 1;
    if (!(urb->isochronous_start.flags & URB_ISOCHRONOUS_START_NEXT_FRAME)) {
        LONG ahead = urb->isochronous_start.frame - start;

        if (ahead < 0 || ahead > START_FRAMES_AHEAD_MAX) {
            status = USBD_STATUS_BAD_START_FRAME;
            goto done;
        }
        start = urb->isochronous_start.frame;
    }
    // index of the oldest queued request, programmed places before next
    //
    // @bug arithmetic: index is a UCHAR, so on a ring of more than 128
    // descriptors the sum may lose its high bit before the modulo. the walk
    // then starts too early, and the queued requests start late by the frames
    // of the descriptors before them
    index = endpoint->queue.isochronous.count -
            endpoint->queue.isochronous.programmed +
            endpoint->queue.isochronous.next;
    index %= endpoint->queue.isochronous.count;
    // @bug logic: with no request queued, index starts at next, and the walk
    // gives every descriptor of the ring at least a frame. the first request
    // queued after that starts late by all of them
    do {
        endpoint->queue.isochronous.descriptors[index]
            .control.bits.starting_frame = start;
        start += endpoint->queue.isochronous.descriptors[index]
                     .control.bits.frame_count +
                 1;
        index = (index + 1) % endpoint->queue.isochronous.count;
    } while (index != endpoint->queue.isochronous.next);
    endpoint->control.bits.skip = 0;
    endpoint->flags |= OHCD_ENDPOINT_STARTED;
    endpoint->queue.isochronous.frame = start;
done:
    KfLowerIrql(irql);
    urb->status = status;
    usbd_complete_request(urb);
    return status;
}

#define STOP_PAUSE_FRAMES 2 // from a stop to its pause_frame

ULONG __fastcall ohcd_stop_isochronous(OhcdController *controller, Urb *urb)
{
    OhcdEndpoint *endpoint = urb->endpoint;
    ULONG status = USBD_STATUS_SUCCESS;
    KIRQL irql = KeRaiseIrqlToDpcLevel();

    if (endpoint->flags & OHCD_ENDPOINT_STARTED) {
        endpoint->control.bits.skip = 1;
        endpoint->pause_frame = ohcd_get_frame(controller) + STOP_PAUSE_FRAMES;
        endpoint->flags &= ~OHCD_ENDPOINT_STARTED;
        endpoint->flags |= OHCD_ENDPOINT_STOPPING;
    } else {
        status = USBD_STATUS_NOT_STARTED;
    }
    KfLowerIrql(irql);
    urb->status = status;
    usbd_complete_request(urb);
    return status;
}

// end an isochronous descriptor that the controller is done with, which becomes
// the last of the chain. a continuous endpoint queues it again at once
void __fastcall ohcd_isochronous_done(OhcdController *controller,
                                      OhcdIsochronousDescriptor *descriptor)
{
    OhcdEndpoint *endpoint = descriptor->endpoint;
    OhcdIsochronousStatus status;
    OhcdIsochronousComplete complete;
    void *context;
    ULONG physical;
    BOOLEAN becomes_tail;

    status.condition_code = descriptor->control.bits.condition_code;
    status.frames = descriptor->control.bits.frame_count + 1;
    memcpy(status.offsets, descriptor->offsets, sizeof(status.offsets));
    context = descriptor->context;
    complete = descriptor->complete;
    descriptor->next = 0;
    physical = OHCD_PHYSICAL(descriptor);
    endpoint->queue.isochronous.descriptors[descriptor->previous].next =
        physical;
    if (endpoint->flags & OHCD_ENDPOINT_CONTINUOUS) {
        ULONG frame = ohcd_get_frame(controller) + 1;

        if ((LONG)(endpoint->queue.isochronous.frame - frame) >= 0) {
            frame = endpoint->queue.isochronous.frame;
        }
        descriptor->control.bits.starting_frame = frame;
        endpoint->queue.isochronous.frame =
            frame + descriptor->control.bits.frame_count + 1;
        memcpy(descriptor->offsets, descriptor->saved_offsets,
               sizeof(descriptor->offsets));
        endpoint->queue.isochronous.next =
            (endpoint->queue.isochronous.next + 1) %
            endpoint->queue.isochronous.count;
        becomes_tail = TRUE;
    } else {
        MmLockUnlockPhysicalPage(descriptor->buffer, TRUE);
        if ((descriptor->buffer ^ descriptor->buffer_end) & ~(PAGE_SIZE - 1)) {
            MmLockUnlockPhysicalPage(descriptor->buffer_end, TRUE);
        }
        // on a full ring the tail held the newest request, which the controller
        // may carry out once this one is the tail
        becomes_tail = endpoint->queue.isochronous.programmed ==
                       endpoint->queue.isochronous.count;
        endpoint->queue.isochronous.programmed--;
    }
    if (becomes_tail) {
        endpoint->tail = physical;
    }
    complete(&status, context);
}

OhcdTransferDescriptor *__stdcall ohcd_allocate_transfer(UCHAR owner)
{
    OhcdTransferDescriptor *descriptor = ohcd_pools.free_transfers;

    if (descriptor) {
        ohcd_pools.free_transfers = descriptor->next_free;
    }
    // @bug memory: from an empty pool, descriptor is null here
    descriptor->control.bits.isochronous = 0;
    descriptor->owner = owner;
    return descriptor;
}

int __stdcall ohcd_reserve_control_descriptors(USHORT count)
{
    if (ohcd_pools.control_descriptors_free < count) {
        return 0;
    }
    ohcd_pools.control_descriptors_free -= count;
    return 1;
}

int __stdcall ohcd_reserve_bulk_descriptors(USHORT count)
{
    if (ohcd_pools.bulk_descriptors_free < count) {
        return 0;
    }
    ohcd_pools.bulk_descriptors_free -= count;
    return 1;
}
