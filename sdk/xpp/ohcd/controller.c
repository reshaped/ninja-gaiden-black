// host controller startup, shutdown, root hub ports and USB requests

#include <string.h>
#include <windef.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include "xboxkrnl/console.h"
#include "xboxkrnl/types.h"
#include "xpp/section.h"
#include "xpp/ohcd/completion.h"
#include "xpp/ohcd/controller.h"
#include "xpp/ohcd/descriptor.h"
#include "xpp/ohcd/isochronous.h"
#include "xpp/ohcd/ohcd.h"
#include "xpp/ohcd/ohci.h"
#include "xpp/ohcd/schedule.h"
#include "xpp/ohcd/start.h"
#include "xpp/ohcd/transfer.h"
#include "xpp/urb.h"
#include "xpp/usb.h"
#include "xpp/usbd/usbd.h"

// the interrupts enabled from the start. ohcd_root_hub_init and
// ohcd_pause_endpoint enable two more
#define STARTED_INTERRUPTS                                                     \
    (OHCI_INTERRUPT_MASTER_ENABLE | OHCI_INTERRUPT_FRAME_NUMBER_OVERFLOW |     \
     OHCI_INTERRUPT_UNRECOVERABLE_ERROR | OHCI_INTERRUPT_WRITEBACK_DONE_HEAD | \
     OHCI_INTERRUPT_SCHEDULING_OVERRUN)

// the root hub's ports, from bit 0 for port 1
typedef struct OhcdRootHubPorts {
    USHORT changed;
    USHORT connected;
} OhcdRootHubPorts;

// where the controller's registers lie, and its interrupt
typedef struct OhcdResources {
    UCHAR unk_0[0x10]; // nothing reads or sets it
    UCHAR unk_10; // set to 3. nothing reads it
    UCHAR pad_11[3];
    ULONG register_base;
    ULONG register_length; // in bytes
    ULONG interrupt_vector;
    UCHAR unk_20[4]; // nothing reads or sets it
    KIRQL interrupt_irql;
    UCHAR pad_25[3];
} OhcdResources;

void __fastcall ohcd_root_hub_change(OhcdController *controller,
                                     OhcdRootHubPorts *ports);
void __stdcall ohcd_reset_timeout_dpc(KDPC *dpc, OhcdController *controller,
                                      void *argument_1, void *argument_2);
OhcdEndpoint *ohcd_allocate_endpoint(void);
void __stdcall ohcd_shutdown(HAL_SHUTDOWN_REGISTRATION *registration);

OhcdPools ohcd_pools;

KINTERRUPT ohcd_interrupts[1]; // by the controller's number

// clear the root hub's changes, and tell the USB driver of each device on its
// ports as if it had just been connected
void __fastcall ohcd_root_hub_init(OhcdController *controller)
{
    OhciRegisters *registers = controller->registers;
    OhciRootHubStatus hub_status;
    OhcdRootHubPorts ports;
    USHORT bit;
    ULONG port;
    KIRQL irql;

    KeInitializeTimerEx(&controller->reset_timer, NotificationTimer);
    KeInitializeDpc(&controller->reset_dpc, ohcd_reset_timeout_dpc, controller);
    controller->port_count = OHCD_ROOT_PORTS;
    // a change is cleared by writing back the 1 read in its bit
    hub_status.value = registers->HcRhStatus;
    hub_status.state = 0;
    registers->HcRhStatus = hub_status.value;
    memset(&ports, 0, sizeof(ports));
    for (port = 0, bit = 1; port < controller->port_count; port++, bit <<= 1) {
        OhciRootHubStatus port_status;

        port_status.value = registers->HcRhPortStatus[port];
        if (port_status.state & OHCI_PORT_CONNECTED) {
            ports.connected |= bit;
            ports.changed |= bit;
        }
        port_status.state = 0;
        registers->HcRhPortStatus[port] = port_status.value;
    }
    registers->HcInterruptEnable = OHCI_INTERRUPT_ROOT_HUB_STATUS_CHANGE;
    irql = KeRaiseIrqlToDpcLevel();
    ohcd_root_hub_change(controller, &ports);
    KfLowerIrql(irql);
}

void __stdcall ohcd_init_pools(OhcdPoolSizes *sizes)
{
    ohcd_create_pools(sizes);
}

#define MCP_REVISION_SKIPPED 0xa1
#define CONTROLLER_REGISTER_BASE 0xfed00000
#define CONTROLLER_REGISTER_LENGTH 0x1000 // in bytes
#define CONTROLLER_INTERRUPT_LEVEL 1 // on the bus

void __stdcall ohcd_start_controllers(void)
{
    OhcdResources resources;

    if (XboxHardwareInfo.McpRevision == MCP_REVISION_SKIPPED) {
        return;
    }
    resources.unk_10 = 3;
    resources.register_length = CONTROLLER_REGISTER_LENGTH;
    resources.register_base = CONTROLLER_REGISTER_BASE;
    resources.interrupt_vector = HalGetInterruptVector(
        CONTROLLER_INTERRUPT_LEVEL, &resources.interrupt_irql);
    usbd_add_host_controller(&resources, sizeof(OhcdController));
}

#define RESET_MICROSECONDS 10 // the most a reset takes, by OHCI
// the endpoints that carry nothing on the control list of a console without
// XBOX_HW_FLAG_INTERNAL_USB_HUB
#define EMPTY_ENDPOINTS 2
#define EMPTY_ENDPOINT_PACKET 8 // their largest packet, in bytes

NTSTATUS __stdcall ohcd_start_controller(void *extension, UCHAR number,
                                         struct OhcdResources *resources)
{
    OhcdController *controller = extension;
    OhciRegisters *registers;
    ULONG command;
    KIRQL irql;
    OhciFrameInterval interval;

    number--;
    controller->number = number;
    controller->register_length = resources->register_length;
    controller->registers = (OhciRegisters *)resources->register_base;
    ohcd_read_revision(controller);
    ohcd_take_ownership(controller);
    registers = controller->registers;
    registers->HcRhDescriptorA = OHCI_ROOT_HUB_NO_POWER_SWITCHING |
                                 OHCI_ROOT_HUB_NO_OVER_CURRENT_PROTECTION;
    registers->HcRhDescriptorB = 0;
    registers->HcRhStatus = OHCI_ROOT_HUB_CLEAR_REMOTE_WAKEUP_ENABLE;
    KeInitializeDpc(&controller->dpc, ohcd_dpc, controller);
    controller->schedule.hcca = ohcd_pools.hcca[number];
    command = registers->HcCommandStatus;
    irql = KeRaiseIrqlToDpcLevel();
    registers->HcCommandStatus = command | OHCI_COMMAND_RESET;
    KeStallExecutionProcessor(RESET_MICROSECONDS);
    ohcd_init_registers(controller);
    registers->HcControl =
        OHCI_CONTROL_BULK_RATIO_3 | OHCI_CONTROL_PERIODIC_ENABLE |
        OHCI_CONTROL_ISOCHRONOUS_ENABLE | OHCI_CONTROL_CONTROL_ENABLE |
        OHCI_CONTROL_BULK_ENABLE | OHCI_CONTROL_STATE(OHCI_STATE_OPERATIONAL);
    interval.value = registers->HcFmInterval;
    interval.bits.FrameInterval = OHCD_FRAME_INTERVAL;
    interval.bits.FSLargestDataPacket = OHCD_LARGEST_DATA_PACKET;
    interval.bits.FrameIntervalToggle ^= 1;
    registers->HcFmInterval = interval.value;
    if (!(XboxHardwareInfo.Flags & XBOX_HW_FLAG_INTERNAL_USB_HUB)) {
        ULONG count;

        // a head and a tail of 0 leave the controller nothing to carry out
        for (count = EMPTY_ENDPOINTS; count; count--) {
            OhcdEndpoint *endpoint = ohcd_allocate_endpoint();

            memset(endpoint, 0, sizeof(OhcdEndpoint));
            endpoint->physical = OHCD_PHYSICAL(endpoint);
            endpoint->type = USB_ENDPOINT_TYPE_CONTROL;
            endpoint->control.bits.max_packet = EMPTY_ENDPOINT_PACKET;
            ohcd_link_endpoint(controller, endpoint);
        }
    }
    KfLowerIrql(irql);
    KeInitializeInterrupt(&ohcd_interrupts[number], ohcd_interrupt, controller,
                          resources->interrupt_vector,
                          resources->interrupt_irql, LevelSensitive, FALSE);
    KeConnectInterrupt(&ohcd_interrupts[number]);
    controller->shutdown.NotificationRoutine = ohcd_shutdown;
    controller->shutdown.Priority = 1;
    InitializeListHead(&controller->shutdown.ListEntry);
    HalRegisterShutdownNotification(&controller->shutdown, TRUE);
    registers->HcInterruptEnable = STARTED_INTERRUPTS;
    ohcd_root_hub_init(controller);
    return STATUS_SUCCESS;
}

// tell the USB driver of each device connected or removed. a port already
// connected has had its device replaced, and the old one is removed first
void __fastcall ohcd_root_hub_change(OhcdController *controller,
                                     OhcdRootHubPorts *ports)
{
    UCHAR bit = 1;
    UCHAR index;

    for (index = 0; index < controller->port_count; index++, bit <<= 1) {
        if (ports->changed & bit) {
            if (ports->connected & bit) {
                if (controller->ports_connected & bit) {
                    usbd_root_port_removed(controller, index + 1);
                } else {
                    controller->ports_connected |= bit;
                }
                usbd_root_port_connected(controller, index + 1);
            } else if (controller->ports_connected & bit) {
                controller->ports_connected &= ~bit;
                usbd_root_port_removed(controller, index + 1);
            }
        }
    }
}

#define PORT_RESET_TIMEOUT 100 // in milliseconds

void __stdcall ohcd_reset_root_port(void *extension, ULONG port,
                                    OhcdResetComplete complete, void *context)
{
    OhcdController *controller = extension;
    OhciRootHubStatus status;
    LARGE_INTEGER wait;

    controller->reset_complete = complete;
    controller->reset_context = context;
    status.state = OHCI_PORT_RESET;
    // @bug uninitialized: status.changes is never set. a chance 1 there clears
    // that change of the port before ohcd_root_hub_interrupt sees it
    controller->registers->HcRhPortStatus[port - 1] = status.value;
    wait.QuadPart = MS_FROM_NOW(PORT_RESET_TIMEOUT);
    KeSetTimer(&controller->reset_timer, wait, &controller->reset_dpc);
}

void __stdcall ohcd_disable_root_port(void *extension, ULONG port)
{
    OhcdController *controller = extension;
    OhciRootHubStatus status;

    status.state = OHCI_PORT_CONNECTED;
    // @bug uninitialized: status.changes is never set, as in
    // ohcd_reset_root_port
    controller->registers->HcRhPortStatus[port - 1] = status.value;
}

// the reset timer's routine
void __stdcall ohcd_reset_timeout_dpc(KDPC *dpc, OhcdController *controller,
                                      void *argument_1, void *argument_2)
{
    OhcdResetComplete complete = controller->reset_complete;
    void *context = controller->reset_context;

    if (complete) {
        controller->reset_complete = 0;
        controller->reset_context = 0;
        complete(USBD_STATUS_REQUEST_FAILED, context);
    }
}

void __fastcall ohcd_root_hub_interrupt(OhcdController *controller)
{
    OhciRegisters *registers = controller->registers;
    ULONG count = controller->port_count;
    ULONG index;
    OhcdRootHubPorts ports;
    ULONG bit;
    OhciRootHubStatus status;

    // @hack redundant: a read of port 1's status that nothing uses
    (void)registers->HcRhPortStatus[0];
    memset(&ports, 0, sizeof(ports));
    for (index = 0, bit = 1; index < count; index++, bit <<= 1) {
        status.value = registers->HcRhPortStatus[index];
        if (status.changes & OHCI_PORT_CHANGED_RESET) {
            OhcdResetComplete complete = controller->reset_complete;
            void *context = controller->reset_context;

            if (complete) {
                KeCancelTimer(&controller->reset_timer);
                controller->reset_complete = 0;
                controller->reset_context = 0;
                complete(status.state & OHCI_PORT_LOW_SPEED
                             ? USBD_STATUS_LOW_SPEED
                             : USBD_STATUS_SUCCESS,
                         context);
            }
        }
        if (status.changes & OHCI_PORT_CHANGED_CONNECTION) {
            ports.changed |= bit;
            if (status.state & OHCI_PORT_CONNECTED) {
                ports.connected |= bit;
            }
        }
        status.state = 0;
        registers->HcRhPortStatus[index] = status.value;
    }
    ohcd_root_hub_change(controller, &ports);
}

OhcdEndpoint *ohcd_allocate_endpoint(void)
{
    OhcdEndpoint *endpoint = ohcd_pools.free_endpoints;

    if (endpoint) {
        ohcd_pools.free_endpoints = endpoint->next_endpoint;
    }
    return endpoint;
}

// open an endpoint, which is skipped until its first transfer
ULONG __fastcall ohcd_open_endpoint(OhcdController *controller, Urb *urb)
{
    ULONG status = USBD_STATUS_SUCCESS;
    KIRQL irql = KeRaiseIrqlToDpcLevel();
    OhcdEndpoint *endpoint = ohcd_allocate_endpoint();

    if (!endpoint) {
        status = USBD_STATUS_NO_MEMORY;
        goto done;
    }
    memset(endpoint, 0, sizeof(OhcdEndpoint));
    endpoint->physical = OHCD_PHYSICAL(endpoint);
    endpoint->type = urb->open.endpoint_type;
    endpoint->interval = urb->open.interval;
    endpoint->bandwidth = usbd_bandwidth(urb->open.max_packet, endpoint->type,
                                         urb->open.low_speed);
    endpoint->control.bits.function_address = urb->open.function_address;
    endpoint->control.bits.endpoint_number = urb->open.endpoint_address;
    // a control endpoint's descriptors give each stage's direction
    if (endpoint->type == USB_ENDPOINT_TYPE_CONTROL) {
        endpoint->control.bits.direction = OHCI_DIRECTION_FROM_DESCRIPTOR;
    } else {
        endpoint->control.bits.direction =
            urb->open.endpoint_address & USB_ENDPOINT_IN ? OHCI_DIRECTION_IN
                                                         : OHCI_DIRECTION_OUT;
    }
    endpoint->control.bits.low_speed = urb->open.low_speed;
    endpoint->control.bits.skip = 1;
    endpoint->control.bits.isochronous = 0;
    endpoint->control.bits.max_packet = urb->open.max_packet;
    // @hack redundant: next, head and tail, which the memset has cleared
    endpoint->next = 0;
    endpoint->head = 0;
    endpoint->tail = 0;
    if (urb->open.toggles) {
        ULONG bit = 1 << endpoint->control.bits.endpoint_number;

        if (endpoint->control.bits.direction == OHCI_DIRECTION_IN) {
            bit <<= URB_TOGGLES_IN_SHIFT;
        }
        if (*urb->open.toggles & bit) {
            endpoint->head = OHCI_HEAD_TOGGLE_CARRY;
        }
    }
    if (endpoint->type != USB_ENDPOINT_TYPE_CONTROL &&
        endpoint->type != USB_ENDPOINT_TYPE_BULK) {
        status = ohcd_schedule_endpoint(controller, endpoint);
    } else {
        ohcd_link_endpoint(controller, endpoint);
    }
    if (USBD_SUCCESS(status)) {
        urb->endpoint = endpoint;
    } else {
        urb->endpoint = 0;
        endpoint->next_endpoint = ohcd_pools.free_endpoints;
        ohcd_pools.free_endpoints = endpoint;
    }
done:
    urb->status = status;
    KfLowerIrql(irql);
    return status;
}

ULONG __fastcall ohcd_get_endpoint_state(OhcdController *controller, Urb *urb)
{
    OhcdEndpoint *endpoint = urb->endpoint;

    // OHCI_HEAD_HALTED and URB_ENDPOINT_HALTED are the same bit
    urb->endpoint_state = endpoint->head & OHCI_HEAD_HALTED;
    if (endpoint->queue.transfer.queued ||
        endpoint->queue.transfer.programmed) {
        urb->endpoint_state |= URB_ENDPOINT_BUSY;
    }
    return USBD_STATUS_SUCCESS;
}

ULONG __fastcall ohcd_set_endpoint_state(OhcdController *controller, Urb *urb)
{
    OhcdEndpoint *endpoint = urb->endpoint;
    ULONG state = urb->endpoint_state;

    if (state & URB_ENDPOINT_RESET_TOGGLE) {
        endpoint->head &= ~OHCI_HEAD_TOGGLE_CARRY;
    }
    if (state & URB_ENDPOINT_SET_TOGGLE) {
        endpoint->head |= OHCI_HEAD_TOGGLE_CARRY;
    }
    if (!(state & URB_ENDPOINT_HALTED) && (endpoint->head & OHCI_HEAD_HALTED)) {
        endpoint->head &= ~OHCI_HEAD_HALTED;
    }
    return USBD_STATUS_SUCCESS;
}

// take a transfer off the queue it waits on for descriptors
void __fastcall ohcd_unqueue_control_transfer(OhcdController *controller,
                                              Urb *urb)
{
    Urb *previous = 0;
    Urb *entry = controller->control_head;

    while (entry != urb) {
        previous = entry;
        entry = entry->transfer.next;
    }
    if (!previous) {
        controller->control_head = entry->transfer.next;
    } else {
        previous->transfer.next = entry->transfer.next;
    }
    if (urb == controller->control_tail) {
        controller->control_tail = previous;
    }
}

void __fastcall ohcd_unqueue_bulk_transfer(OhcdController *controller, Urb *urb)
{
    Urb *previous = 0;
    Urb *entry = controller->bulk_head;

    while (entry != urb) {
        previous = entry;
        entry = entry->transfer.next;
    }
    if (!previous) {
        controller->bulk_head = entry->transfer.next;
    } else {
        previous->transfer.next = entry->transfer.next;
    }
    if (urb == controller->bulk_tail) {
        controller->bulk_tail = previous;
    }
}

void __fastcall ohcd_unqueue_interrupt_transfer(OhcdEndpoint *endpoint,
                                                Urb *urb)
{
    Urb *previous = 0;
    Urb *entry = endpoint->queue.transfer.pending;

    while (entry != urb) {
        previous = entry;
        entry = entry->transfer.next;
    }
    if (!previous) {
        endpoint->queue.transfer.pending = entry->transfer.next;
    } else {
        previous->transfer.next = entry->transfer.next;
    }
    if (urb == endpoint->queue.transfer.pending_tail) {
        endpoint->queue.transfer.pending_tail = previous;
    }
}

// cancel the endpoint's transfers that wait for descriptors
void __fastcall ohcd_cancel_queued_transfers(OhcdController *controller,
                                             OhcdEndpoint *endpoint)
{
    Urb **link;
    Urb **tail;
    Urb *urb;
    Urb *previous;

    if (!endpoint->queue.transfer.queued) {
        return;
    }
    switch (endpoint->type) {
    case USB_ENDPOINT_TYPE_CONTROL:
        link = &controller->control_head;
        tail = &controller->control_tail;
        break;
    case USB_ENDPOINT_TYPE_BULK:
        link = &controller->bulk_head;
        tail = &controller->bulk_tail;
        break;
    case USB_ENDPOINT_TYPE_INTERRUPT:
        link = &endpoint->queue.transfer.pending;
        tail = &endpoint->queue.transfer.pending_tail;
        break;
    default:
        return;
    }
    do {
        urb = *link;
        if (urb->endpoint == endpoint) {
            *link = urb->transfer.next;
            urb->status = USBD_STATUS_CANCELED;
            endpoint->queue.transfer.queued--;
            usbd_complete_request(urb);
        } else {
            previous = urb;
            link = &urb->transfer.next;
        }
    } while (*tail != urb);
    // @bug uninitialized: when every transfer on the queue was the endpoint's,
    // previous is never set, and the tail is left to chance. only an interrupt
    // endpoint's queue tests its tail. the next transfer queued there after an
    // abort is stored through it and never starts. nothing in the game sends an
    // abort
    *tail = previous;
}

void __fastcall ohcd_pause_endpoint(OhcdController *controller,
                                    OhcdEndpoint *endpoint)
{
    endpoint->pauses++;
    if (endpoint->flags & OHCD_ENDPOINT_PAUSING) {
        return;
    }
    endpoint->control.bits.skip = 1;
    endpoint->pause_frame = ohcd_get_frame(controller) + 1;
    if (controller->interrupts) {
        endpoint->flags |= OHCD_ENDPOINT_PAUSE_LATE;
    }
    controller->registers->HcInterruptStatus = OHCI_INTERRUPT_START_OF_FRAME;
    controller->registers->HcInterruptEnable = OHCI_INTERRUPT_START_OF_FRAME;
    endpoint->flags |= OHCD_ENDPOINT_PAUSING;
}

void __stdcall ohcd_shutdown(HAL_SHUTDOWN_REGISTRATION *registration)
{
    OhcdController *controller =
        CONTAINING_RECORD(registration, OhcdController, shutdown);
    KIRQL irql = KfRaiseIrql(ohcd_interrupts[controller->number].Irql);

    controller->registers->HcInterruptDisable = STARTED_INTERRUPTS;
    controller->registers->HcControl =
        OHCI_CONTROL_BULK_RATIO_3 | OHCI_CONTROL_STATE(OHCI_STATE_RESET);
    KfLowerIrql(irql);
}

ULONG __stdcall ohcd_cancel_request(void *extension, Urb *urb)
{
    OhcdController *controller = extension;
    KIRQL irql;
    OhcdEndpoint *endpoint;
    ULONG status;

    if (urb->transfer.state & URB_CANCELLING) {
        return USBD_STATUS_CANCELING;
    }
    irql = KeRaiseIrqlToDpcLevel();
    endpoint = urb->endpoint;
    if (endpoint->flags & OHCD_ENDPOINT_CLOSING) {
        status = USBD_STATUS_CANCELING;
    } else if (urb->transfer.state & URB_QUEUED) {
        switch (endpoint->type) {
        case USB_ENDPOINT_TYPE_CONTROL:
            ohcd_unqueue_control_transfer(controller, urb);
            break;
        case USB_ENDPOINT_TYPE_BULK:
            ohcd_unqueue_bulk_transfer(controller, urb);
            break;
        case USB_ENDPOINT_TYPE_INTERRUPT:
            ohcd_unqueue_interrupt_transfer(endpoint, urb);
            break;
        default:
            status = USBD_STATUS_REQUEST_FAILED;
            goto done;
        }
        endpoint->queue.transfer.queued--;
        urb->transfer.state |= URB_CANCELLING;
        urb->status = USBD_STATUS_CANCELED;
        usbd_complete_request(urb);
        status = USBD_STATUS_SUCCESS;
    } else {
        // @bug logic: a transfer that has ended, URB_DONE, comes here too.
        // ohcd_finish_cancels finds none of its descriptors, and frees the
        // endpoint's tail in their place, which the endpoint still uses
        urb->transfer.state |= URB_CANCELLING;
        urb->transfer.next = controller->cancelling;
        controller->cancelling = urb;
        ohcd_pause_endpoint(controller, endpoint);
        status = USBD_STATUS_CANCELING;
    }
done:
    KfLowerIrql(irql);
    return status;
}

// close an endpoint. ohcd_finish_closes ends its transfers on the controller
ULONG __fastcall ohcd_close_endpoint(OhcdController *controller, Urb *urb)
{
    OhcdEndpoint *endpoint = urb->endpoint;
    KIRQL irql = KeRaiseIrqlToDpcLevel();

    endpoint->flags |= OHCD_ENDPOINT_CLOSING;
    ohcd_cancel_queued_transfers(controller, endpoint);
    if (endpoint->type != USB_ENDPOINT_TYPE_CONTROL &&
        endpoint->type != USB_ENDPOINT_TYPE_BULK) {
        ohcd_unschedule_endpoint(controller, endpoint);
    } else {
        ohcd_unlink_endpoint(controller, endpoint);
    }
    ohcd_pause_endpoint(controller, endpoint);
    urb->close.next = controller->closing;
    controller->closing = urb;
    KfLowerIrql(irql);
    return USBD_STATUS_PENDING;
}

// cancel an endpoint's transfers. those on the controller end in
// ohcd_finish_aborts
ULONG __fastcall ohcd_abort_endpoint(OhcdController *controller, Urb *urb)
{
    OhcdEndpoint *endpoint = urb->endpoint;
    ULONG status = USBD_STATUS_SUCCESS;
    KIRQL irql = KeRaiseIrqlToDpcLevel();

    ohcd_cancel_queued_transfers(controller, endpoint);
    if (endpoint->queue.transfer.programmed) {
        urb->close.next = controller->aborting;
        controller->aborting = urb;
        ohcd_pause_endpoint(controller, endpoint);
        status = USBD_STATUS_PENDING;
    }
    KfLowerIrql(irql);
    return status;
}

ULONG __stdcall ohcd_submit_request(void *extension, Urb *urb)
{
    OhcdController *controller = extension;
    ULONG status;

    switch (urb->function) {
    case URB_FUNCTION_OPEN_ENDPOINT:
        status = ohcd_open_endpoint(controller, urb);
        break;
    case URB_FUNCTION_GET_ENDPOINT_STATE:
        status = ohcd_get_endpoint_state(controller, urb);
        break;
    case URB_FUNCTION_SET_ENDPOINT_STATE:
        status = ohcd_set_endpoint_state(controller, urb);
        break;
    case URB_FUNCTION_GET_FRAME:
        urb->frame = ohcd_get_frame(controller);
        status = USBD_STATUS_SUCCESS;
        break;
    case URB_FUNCTION_OPEN_ISOCHRONOUS_ENDPOINT:
        status = ohcd_open_isochronous(controller, urb);
        break;
    // @bug logic: queue, start and stop complete their own requests. the check
    // after the switch completes each request again, calling its routine twice
    case URB_FUNCTION_QUEUE_ISOCHRONOUS:
        status = ohcd_queue_isochronous(controller, urb);
        break;
    case URB_FUNCTION_START_ISOCHRONOUS:
        status = ohcd_start_isochronous(controller, urb);
        break;
    case URB_FUNCTION_STOP_ISOCHRONOUS:
        status = ohcd_stop_isochronous(controller, urb);
        break;
    case URB_FUNCTION_CONTROL_TRANSFER:
    case URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER:
        status = ohcd_queue_transfer(controller, urb);
        break;
    case URB_FUNCTION_CLOSE_ENDPOINT:
        status = ohcd_close_endpoint(controller, urb);
        break;
    case URB_FUNCTION_ABORT_ENDPOINT:
        status = ohcd_abort_endpoint(controller, urb);
        break;
    case URB_FUNCTION_CLOSE_ISOCHRONOUS_ENDPOINT:
        status = ohcd_close_isochronous(controller, urb);
        break;
    default:
        status = USBD_STATUS_INVALID_PARAMETER;
        break;
    }
    if (!USBD_PENDING(status)) {
        urb->status = status;
        usbd_complete_request(urb);
    }
    return status;
}
