// control, bulk and interrupt transfers from submission queues to endpoint
// descriptors

#include <windef.h>
#include <xboxkrnl.h>
#include "xboxkrnl/memory.h"
#include "xpp/section.h"
#include "xpp/ohcd/controller.h"
#include "xpp/ohcd/descriptor.h"
#include "xpp/ohcd/ohci.h"
#include "xpp/ohcd/transfer.h"
#include "xpp/urb.h"
#include "xpp/usb.h"

// one each for the setup stage, the setup packet and the status stage
#define CONTROL_STAGE_DESCRIPTORS 3

// return the number of descriptors charged to the transfer reserve. an endpoint
// without a tail also takes one descriptor directly from the pool
USHORT __fastcall ohcd_count_descriptors(Urb *urb, OhcdEndpoint *endpoint)
{
    USHORT max_packet = endpoint->control.bits.max_packet;
    ULONG count = 0;

    if (urb->transfer.length) {
        count = urb->transfer.length / max_packet;
        if (urb->transfer.length % max_packet) {
            count++;
        }
    }
    if (endpoint->type == USB_ENDPOINT_TYPE_CONTROL) {
        count += CONTROL_STAGE_DESCRIPTORS;
    }
    return (USHORT)count;
}

// return the physical address of *address, and in *taken the bytes from it to
// the end of its page, up to *length. *address and *length move past them
ULONG __fastcall ohcd_take_page(ULONG *address, ULONG *length, ULONG *taken)
{
    ULONG physical = MmGetPhysicalAddress((void *)*address);

    *taken = PAGE_SIZE - (*address & (PAGE_SIZE - 1));
    if (*taken > *length) {
        *taken = *length;
    }
    *length -= *taken;
    *address += *taken;
    return physical;
}

// put a transfer on the controller, a packet to a descriptor. its descriptors
// must be reserved. it begins in the endpoint's tail, and leaves a new one
void __fastcall ohcd_program_transfer(OhcdController *controller,
                                      OhcdEndpoint *endpoint, Urb *urb)
{
    ULONG max_packet = endpoint->control.bits.max_packet;
    OhcdTransferDescriptor *descriptor;
    ULONG length = urb->transfer.length;
    ULONG taken = 0;
    UCHAR toggle = 0;
    // the start of a packet that began at a page's end and runs on into the
    // next: its physical address and its bytes
    ULONG partial_start = 0;
    ULONG partial = 0;
    OhcdTransferDescriptor *last = 0;
    UCHAR owner = controller->number;
    OhcdTransferDescriptor *setup_packet;
    OhcdTransferDescriptor *first;
    ULONG address;
    ULONG physical;

    endpoint->queue.transfer.queued--;
    endpoint->queue.transfer.programmed++;
    urb->transfer.state &= ~URB_QUEUED;
    urb->transfer.state |= URB_PROGRAMMED;
    // a new endpoint has no tail, and nor has one that an abort has flushed
    if (endpoint->tail) {
        descriptor = (OhcdTransferDescriptor *)OHCD_VIRTUAL(endpoint->tail);
    } else {
        descriptor = ohcd_allocate_transfer(owner);
        // @bug logic: an endpoint that an abort has flushed is not skipped, so
        // the controller may carry this descriptor out before it is written.
        // nothing in the game sends an abort
        endpoint->head = (endpoint->head & ~OHCI_ADDRESS_MASK) |
                         (descriptor->physical & OHCI_ADDRESS_MASK);
    }
    first = descriptor;
    // the setup packet is kept in a second descriptor's first eight bytes
    if (endpoint->type == USB_ENDPOINT_TYPE_CONTROL) {
        setup_packet = ohcd_allocate_transfer(OHCD_OWNER_SETUP - owner);
        setup_packet->control.value = urb->transfer.setup_words[0];
        setup_packet->buffer = urb->transfer.setup_words[1];
        descriptor = ohcd_allocate_transfer(owner);
        first->control.bits.buffer_rounding = 0;
        first->control.bits.direction = OHCI_DIRECTION_SETUP;
        first->control.bits.delay_interrupt = OHCI_NO_INTERRUPT;
        first->control.bits.data_toggle = OHCI_TOGGLE_DATA0;
        first->control.bits.error_count = 0;
        first->control.bits.condition_code = OHCI_CC_NOT_ACCESSED;
        // @hack spelling: toggle is set here, though it can be set
        // after the rest
        toggle = OHCI_TOGGLE_DATA0;
        first->buffer = setup_packet->physical;
        first->next = descriptor->physical;
        first->buffer_end = setup_packet->physical + sizeof(UsbSetupPacket) - 1;
        first->endpoint = endpoint;
        first->flags = 0;
        first->kind = OHCD_TRANSFER_SETUP;
        first->length = 0;
        first->urb = urb;
    }
    if (length) {
        MmLockUnlockBufferPages(urb->transfer.buffer, length, FALSE);
        address = (ULONG)urb->transfer.buffer;
    } else {
        // the status stage goes the other way, and is IN without data
        urb->transfer.direction = URB_DIRECTION_OUT;
    }
    while (length) {
        physical = ohcd_take_page(&address, &length, &taken);
        while (partial + taken >= max_packet || taken && !length) {
            if (partial) {
                ULONG fill = max_packet - partial;

                descriptor->buffer = partial_start;
                if (taken < fill) {
                    fill = taken;
                }
                physical += fill;
                descriptor->length = (UCHAR)(partial + fill);
                taken -= fill;
                partial = 0;
            } else {
                descriptor->buffer = physical;
                if (taken < max_packet) {
                    physical += taken;
                    descriptor->length = (UCHAR)taken;
                    taken = 0;
                } else {
                    physical += max_packet;
                    descriptor->length = (UCHAR)max_packet;
                    taken -= max_packet;
                }
            }
            descriptor->buffer_end = physical - 1;
            descriptor->control.bits.buffer_rounding = 0;
            descriptor->control.bits.condition_code = OHCI_CC_NOT_ACCESSED;
            // a control transfer's packets go from OHCI_TOGGLE_DATA1 to
            // OHCI_TOGGLE_DATA0 and back. the others' go between 1 and 0,
            // which both stand for the endpoint's own toggle
            toggle ^= 1;
            descriptor->control.bits.data_toggle = toggle;
            descriptor->control.bits.delay_interrupt = OHCI_NO_INTERRUPT;
            descriptor->endpoint = endpoint;
            descriptor->flags = 0;
            descriptor->kind = OHCD_TRANSFER_DATA;
            // @hack spelling: these two control bits are set after the driver
            // fields, though they can be set beside the others
            descriptor->control.bits.direction = urb->transfer.direction;
            descriptor->control.bits.error_count = 0;
            descriptor->urb = urb;
            last = descriptor;
            descriptor = ohcd_allocate_transfer(owner);
            last->next = descriptor->physical;
        }
        partial_start = physical;
        partial = taken;
    }
    if (last && urb->transfer.short_ok) {
        last->control.bits.buffer_rounding = 1;
    }
    if (endpoint->type == USB_ENDPOINT_TYPE_CONTROL) {
        descriptor->control.bits.buffer_rounding = 0;
        descriptor->control.bits.direction =
            urb->transfer.direction == URB_DIRECTION_IN ? OHCI_DIRECTION_OUT
                                                        : OHCI_DIRECTION_IN;
        descriptor->control.bits.delay_interrupt =
            urb->transfer.delay_interrupt;
        descriptor->control.bits.data_toggle = OHCI_TOGGLE_DATA1;
        descriptor->control.bits.error_count = 0;
        descriptor->control.bits.condition_code = OHCI_CC_NOT_ACCESSED;
        descriptor->buffer = 0;
        descriptor->buffer_end = 0;
        descriptor->endpoint = endpoint;
        descriptor->flags = OHCD_TRANSFER_LAST;
        descriptor->kind = OHCD_TRANSFER_STATUS;
        descriptor->urb = urb;
        descriptor->length = 0;
        last = descriptor;
        descriptor = ohcd_allocate_transfer(owner);
        last->next = descriptor->physical;
    } else {
        // @bug memory: a transfer of no bytes writes through a null last
        last->control.bits.delay_interrupt = urb->transfer.delay_interrupt;
        last->flags = OHCD_TRANSFER_LAST;
    }
    descriptor->kind = OHCD_TRANSFER_TAIL;
    urb->transfer.buffer_length = (USHORT)urb->transfer.length;
    urb->transfer.length = 0;
    // moving the tail hands the descriptors to the controller
    endpoint->tail = descriptor->physical;
    if (!endpoint->pauses) {
        endpoint->control.bits.skip = 0;
    }
    if (endpoint->type == USB_ENDPOINT_TYPE_CONTROL) {
        controller->registers->HcCommandStatus =
            OHCI_COMMAND_CONTROL_LIST_FILLED;
    } else if (endpoint->type == USB_ENDPOINT_TYPE_BULK) {
        controller->registers->HcCommandStatus = OHCI_COMMAND_BULK_LIST_FILLED;
    }
}

void __fastcall ohcd_start_interrupt_transfers(OhcdController *controller,
                                               OhcdEndpoint *endpoint)
{
    while (endpoint->queue.transfer.pending) {
        Urb *urb = endpoint->queue.transfer.pending;

        if (endpoint->queue.transfer.interrupt_descriptors +
                urb->transfer.descriptor_count >
            OHCD_INTERRUPT_DESCRIPTORS_MAX) {
            break;
        }
        endpoint->queue.transfer.pending = urb->transfer.next;
        if (!endpoint->queue.transfer.pending) {
            endpoint->queue.transfer.pending_tail = 0;
        }
        endpoint->queue.transfer.interrupt_descriptors +=
            urb->transfer.descriptor_count;
        ohcd_program_transfer(controller, endpoint, urb);
    }
}

void __fastcall ohcd_start_bulk_transfers(OhcdController *controller)
{
    while (controller->bulk_head) {
        Urb *urb = controller->bulk_head;

        // @hack type: cast the int to BOOLEAN before use
        if (!(BOOLEAN)ohcd_reserve_bulk_descriptors(
                urb->transfer.descriptor_count)) {
            break;
        }
        controller->bulk_head = urb->transfer.next;
        if (!controller->bulk_head) {
            controller->bulk_tail = 0;
        }
        ohcd_program_transfer(controller, urb->endpoint, urb);
    }
}

void __fastcall ohcd_start_control_transfers(OhcdController *controller)
{
    while (controller->control_head) {
        Urb *urb = controller->control_head;

        // @hack type: cast the int to BOOLEAN before use
        if (!(BOOLEAN)ohcd_reserve_control_descriptors(
                urb->transfer.descriptor_count)) {
            break;
        }
        controller->control_head = urb->transfer.next;
        if (!controller->control_head) {
            controller->control_tail = 0;
        }
        ohcd_program_transfer(controller, urb->endpoint, urb);
    }
}

ULONG __fastcall ohcd_queue_interrupt_transfer(OhcdController *controller,
                                               OhcdEndpoint *endpoint, Urb *urb)
{
    if (urb->transfer.descriptor_count > OHCD_INTERRUPT_DESCRIPTORS_MAX) {
        return USBD_STATUS_REQUEST_TOO_LARGE;
    }
    if (endpoint->queue.transfer.pending_tail) {
        endpoint->queue.transfer.pending_tail->transfer.next = urb;
    } else {
        endpoint->queue.transfer.pending = urb;
    }
    endpoint->queue.transfer.pending_tail = urb;
    ohcd_start_interrupt_transfers(controller, endpoint);
    return USBD_STATUS_PENDING;
}

ULONG __fastcall ohcd_queue_bulk_transfer(OhcdController *controller, Urb *urb)
{
    if (urb->transfer.descriptor_count > ohcd_pools.bulk_descriptors) {
        return USBD_STATUS_REQUEST_TOO_LARGE;
    }
    if (controller->bulk_head) {
        controller->bulk_tail->transfer.next = urb;
    } else {
        controller->bulk_head = urb;
    }
    controller->bulk_tail = urb;
    ohcd_start_bulk_transfers(controller);
    return USBD_STATUS_PENDING;
}

ULONG __fastcall ohcd_queue_control_transfer(OhcdController *controller,
                                             Urb *urb)
{
    if (urb->transfer.descriptor_count > ohcd_pools.control_descriptors) {
        return USBD_STATUS_REQUEST_TOO_LARGE;
    }
    if (controller->control_head) {
        controller->control_tail->transfer.next = urb;
    } else {
        controller->control_head = urb;
    }
    controller->control_tail = urb;
    ohcd_start_control_transfers(controller);
    return USBD_STATUS_PENDING;
}

ULONG __fastcall ohcd_queue_transfer(OhcdController *controller, Urb *urb)
{
    OhcdEndpoint *endpoint = urb->endpoint;
    ULONG status;
    KIRQL irql;

    urb->transfer.descriptor_count = ohcd_count_descriptors(urb, endpoint);
    irql = KeRaiseIrqlToDpcLevel();
    endpoint->queue.transfer.queued++;
    urb->transfer.next = 0;
    urb->transfer.state = URB_QUEUED;
    switch (endpoint->type) {
    case USB_ENDPOINT_TYPE_CONTROL:
        status = ohcd_queue_control_transfer(controller, urb);
        break;
    case USB_ENDPOINT_TYPE_BULK:
        status = ohcd_queue_bulk_transfer(controller, urb);
        break;
    case USB_ENDPOINT_TYPE_INTERRUPT:
        status = ohcd_queue_interrupt_transfer(controller, endpoint, urb);
        break;
    default:
        status = USBD_STATUS_REQUEST_FAILED;
        break;
    }
    if (USBD_ERROR(status)) {
        urb->transfer.state = 0;
        endpoint->queue.transfer.queued--;
    }
    KfLowerIrql(irql);
    return status;
}
