// controller connections, open handles and input and output reports

#include <stddef.h>
#include <string.h>
#include <winerror.h>
#include <winnt.h>
#include <xbox.h>
#include <xboxkrnl.h>
#include <xinput.h>
#include "xboxkrnl/types.h"
#include "xpp/section.h"
#include "xpp/urb.h"
#include "xpp/usb.h"
#include "xpp/usbd/class_driver.h"
#include "xpp/usbd/device.h"
#include "xpp/xid/xid.h"

#define HID_REQUEST_GET_REPORT 0x01
#define HID_REQUEST_SET_REPORT 0x09
#define HID_REQUEST_SET_IDLE 0x0a
#define HID_REQUEST_SET_PROTOCOL 0x0b
// HID_REQUEST_SET_IDLE's wValue, for a report only when the data changes
#define HID_IDLE_INDEFINITE 0

#define XID_REQUEST_GET_DESCRIPTOR 0x06 // a vendor request
#define XID_DESCRIPTOR_TYPE 0x42

struct XidDescriptor {
    UCHAR bLength;
    UCHAR bDescriptorType; // XID_DESCRIPTOR_TYPE
    USHORT bcdXid; // XID version. 0 means no descriptor
    UCHAR bType; // as XidTypeDescription.xid_type
    UCHAR bSubType;
    // maximum report sizes in bytes including the header
    UCHAR bMaxInputReportSize;
    UCHAR bMaxOutputReportSize;
    USHORT wAlternateProductIds[4];
};

void __stdcall xid_init(UsbInitContext *context);
void __stdcall xid_add_device(UsbDevice *device);
void __stdcall xid_remove_device(UsbDevice *device);

void __stdcall xid_input_halt_cleared(Urb *urb, void *context);

// definition order places the type table between its two markers
XidTypeDescription *xid_descriptions_begin = 0;

XidTypeDescription *xid_descriptions[2] = {
#include "xpp/xid/xid/xid_descriptions.inc"
};

XidTypeDescription *xid_descriptions_end = 0;

UsbClassDriver xid_class_driver = {
#include "xpp/xid/xid/xid_class_driver.inc"
};

UsbClassDriver xid_hid_class_driver = {
#include "xpp/xid/xid/xid_hid_class_driver.inc"
};

// resource requirements per controller. xid_init fills in the group and count
// for each group with available handles
UsbResources xid_resources = {
#include "xpp/xid/xid/xid_resources.inc"
};

ULONG xid_started = 0;

USHORT xid_node_count;

USHORT xid_nodes_used;

XidNode *xid_nodes;

XidHandle *xid_free_handles;

// the USB driver waits for add_complete before starting another controller, so
// only one device at a time uses the storage from xid_descriptor to xid_dpc
XidDescriptor xid_descriptor;

Urb xid_start_urb;

UCHAR xid_starting_index; // nothing reads it

KTIMER xid_timer;

KDPC xid_dpc;

#define XID_POOL_TAG '_DIX'
#define TYPES_MAX 20 // in the table. nothing tests for more
// node counts by the highest group with an available controller type
#define GROUP_0_NODES 4
#define GROUP_1_NODES 8
#define GROUP_2_NODES 12
// handle limit for each of groups 0 and 1
#define GROUP_HANDLES_MAX 4
#define GROUPS_1_2_HANDLES_MAX 8 // for groups 1 and 2 together

// both class drivers call xid_init. the first call allocates their shared
// device types, handles and nodes
void __stdcall xid_init(UsbInitContext *context)
{
    // the handles that each group's types allow
    ULONG group_0_opens = 0;
    ULONG group_1_opens = 0;
    ULONG group_2_opens = 0;
    ULONG type_count = 0;
    XPP_DEVICE_TYPE *device_types[TYPES_MAX];
    if (xid_started) {
        return;
    }
    xid_started = 1;
    int uses_defaults = context->uses_defaults();
    for (XidTypeDescription **entry = &xid_descriptions_begin + 1;
         entry < &xid_descriptions_end; entry++) {
        if (!*entry) {
            continue;
        }
        device_types[type_count++] = (*entry)->device_type;
        if (!uses_defaults) {
            (*entry)->available =
                (UCHAR)context->get_preallocation((*entry)->device_type);
        }
        if ((*entry)->start) {
            (*entry)->start();
        }
        if ((*entry)->flags & XID_TYPE_GROUP_1) {
            group_1_opens += (*entry)->available;
        } else if ((*entry)->flags & XID_TYPE_GROUP_2) {
            group_2_opens += (*entry)->available;
        } else {
            group_0_opens += (*entry)->available;
        }
    }
    if (group_2_opens) {
        xid_node_count = GROUP_2_NODES;
    } else if (group_1_opens) {
        xid_node_count = GROUP_1_NODES;
    } else {
        xid_node_count = GROUP_0_NODES;
    }
    if (group_0_opens > GROUP_HANDLES_MAX) {
        group_0_opens = GROUP_HANDLES_MAX;
    }
    if (group_1_opens > GROUP_HANDLES_MAX) {
        group_1_opens = GROUP_HANDLES_MAX;
    }
    ULONG handle_count = group_1_opens + group_2_opens;
    if (handle_count > GROUPS_1_2_HANDLES_MAX) {
        handle_count = GROUPS_1_2_HANDLES_MAX;
    }
    handle_count += group_0_opens;
    ULONG size = handle_count * sizeof(XidHandle) +
                 xid_node_count * sizeof(XidNode) +
                 type_count * sizeof(XPP_DEVICE_TYPE *);
    // @bug memory: a failed allocation passes a null destination to memcpy
    UCHAR *memory = (UCHAR *)usbd_allocate(size, XID_POOL_TAG);
    xid_class_driver.type_count = type_count;
    xid_hid_class_driver.type_count = type_count;
    xid_class_driver.types = (XPP_DEVICE_TYPE **)memory;
    xid_hid_class_driver.types = (XPP_DEVICE_TYPE **)memory;
    memcpy(memory, device_types, type_count * sizeof(XPP_DEVICE_TYPE *));
    XidHandle *handle =
        (XidHandle *)(memory + type_count * sizeof(XPP_DEVICE_TYPE *));
    xid_free_handles = 0;
    for (ULONG i = 0; i < handle_count; i++) {
        handle->next_free = xid_free_handles;
        xid_free_handles = handle;
        handle++;
    }
    xid_nodes = (XidNode *)handle;
    xid_nodes_used = 0;
    for (ULONG i = 0; i < xid_node_count; i++) {
        xid_nodes[i].used = 0;
    }
    if (group_0_opens) {
        xid_resources.group = 0;
        xid_resources.count = (UCHAR)group_0_opens;
        context->add_resources(&xid_resources);
    }
    if (group_2_opens) {
        xid_resources.group = 2;
        xid_resources.count = (UCHAR)group_2_opens;
        context->add_resources(&xid_resources);
    }
    if (group_1_opens) {
        xid_resources.group = 1;
        xid_resources.count = (UCHAR)group_1_opens;
        context->add_resources(&xid_resources);
    }
    KeInitializeTimerEx(&xid_timer, NotificationTimer);
}

// timeout in milliseconds for each startup request
#define START_REQUEST_TIMEOUT 5000

void xid_set_request_timer(void)
{
    LARGE_INTEGER due;
    due.QuadPart = MS_FROM_NOW(START_REQUEST_TIMEOUT);
    KeSetTimer(&xid_timer, due, &xid_dpc);
}

void __stdcall xid_request_timeout(KDPC *dpc, void *context, void *argument_1,
                                   void *argument_2)
{
    ((UsbDevice *)context)->cancel_request(&xid_start_urb);
}

// free the disconnected controller's node and signal removal completion
void __fastcall xid_remove_node(XidNode *node)
{
    node->device->set_extension(0);
    node->device->remove_complete();
    node->device = 0;
    node->used = 0;
    xid_nodes_used--;
}

// return the ready controller of type on port, or null
XidNode *__fastcall xid_find_node(XidTypeDescription *type, ULONG port)
{
    XidNode *found = 0;
    for (UCHAR i = 0; i < xid_node_count; i++) {
        if (xid_nodes[i].used && xid_nodes[i].device->get_port() == port &&
            xid_nodes[i].type == type && xid_nodes[i].ready &&
            !xid_nodes[i].removed) {
            found = &xid_nodes[i];
        }
    }
    return found;
}

// in bytes, whatever the endpoint's own wMaxPacketSize
#define INTERRUPT_MAX_PACKET 0x20

// open endpoint 0 and the input endpoint. polling selects whether to open the
// output endpoint too. after a failure, the handle records which endpoints need
// closing
LONG __fastcall xid_open_endpoints(XidHandle *handle,
                                   XINPUT_POLLING_PARAMETERS *polling)
{
    XidNode *node = handle->node;
    handle->urb.complete = 0;
    handle->urb.size = URB_OPEN_ENDPOINT_SIZE;
    handle->urb.function = URB_FUNCTION_OPEN_DEFAULT_ENDPOINT;
    LONG status = node->device->submit_request(&handle->urb);
    if (USBD_ERROR(status)) {
        return status;
    }
    handle->default_open = 1;
    handle->urb.complete = 0;
    handle->urb.size = URB_OPEN_ENDPOINT_SIZE;
    handle->urb.function = URB_FUNCTION_OPEN_ENDPOINT;
    handle->urb.open.endpoint_address = node->in_endpoint;
    handle->urb.open.endpoint_type = USB_ENDPOINT_TYPE_INTERRUPT;
    handle->urb.open.interval = polling->bInputInterval;
    handle->urb.open.max_packet = INTERRUPT_MAX_PACKET;
    status = node->device->submit_request(&handle->urb);
    if (USBD_ERROR(status)) {
        return status;
    }
    handle->interrupt_in = handle->urb.endpoint_handle;
    if (polling->fInterruptOut && node->out_endpoint) {
        handle->urb.complete = 0;
        handle->urb.size = URB_OPEN_ENDPOINT_SIZE;
        handle->urb.function = URB_FUNCTION_OPEN_ENDPOINT;
        handle->urb.open.endpoint_address = node->out_endpoint;
        handle->urb.open.endpoint_type = USB_ENDPOINT_TYPE_INTERRUPT;
        handle->urb.open.interval = polling->bOutputInterval;
        handle->urb.open.max_packet = INTERRUPT_MAX_PACKET;
        status = node->device->submit_request(&handle->urb);
        if (USBD_ERROR(status)) {
            return status;
        }
        handle->interrupt_out = handle->urb.endpoint_handle;
    }
    return status;
}

// each endpoint close calls back here to close the next one. after the last
// close, detach the handle from its controller and finish removal or signal
// xid_close
void __stdcall xid_close_next_endpoint(Urb *urb, void *context)
{
    XidHandle *handle = (XidHandle *)context;
    XidNode *node = handle->node;
    UsbDevice *device = node->device;
    if (handle->default_open) {
        urb->size = URB_CLOSE_ENDPOINT_SIZE;
        urb->function = URB_FUNCTION_CLOSE_DEFAULT_ENDPOINT;
        urb->complete = xid_close_next_endpoint;
        urb->context = handle;
        handle->default_open = 0;
    } else if (handle->interrupt_in) {
        URB_BUILD_CLOSE_ENDPOINT(urb, handle->interrupt_in,
                                 xid_close_next_endpoint, handle);
        handle->interrupt_in = 0;
    } else if (handle->interrupt_out) {
        URB_BUILD_CLOSE_ENDPOINT(urb, handle->interrupt_out,
                                 xid_close_next_endpoint, handle);
        handle->interrupt_out = 0;
    } else {
        node->handle = 0;
        handle->node = 0;
        if (node->removed) {
            xid_remove_node(node);
        }
        if (handle->closing) {
            KeSetEvent(handle->close_event, IO_NO_INCREMENT, FALSE);
        }
        return;
    }
    device->submit_request(urb);
}

// consecutive read failures before the controller is enumerated again
#define FAILED_REPORTS_REENUMERATE 4

// process a completed input report and submit the next read if polling is
// automatic. on failure, clear the halt before retrying
void __stdcall xid_report_complete(Urb *urb, void *context)
{
    XidHandle *handle = (XidHandle *)context;
    XidNode *node = handle->node;
    if (handle->closing || node->removed) {
        return;
    }
    if (USBD_SUCCESS(urb->status)) {
        node->failed_reports = 0;
        node->type->report(handle);
        handle->new_report = 1;
        handle->packet_number++;
        handle->unk_4 = 0;
        // restore the requested size after the read returned its actual length
        urb->transfer.length = node->input_size;
        if (!handle->auto_poll) {
            return;
        }
    } else {
        URB_BUILD_CONTROL_TRANSFER(urb, 0, 0, 0, 0, FALSE,
                                   xid_input_halt_cleared, handle);
        URB_BUILD_SETUP_PACKET(&urb->transfer.setup, USB_RECIPIENT_ENDPOINT,
                               USB_REQUEST_CLEAR_FEATURE,
                               USB_FEATURE_ENDPOINT_HALT, node->in_endpoint, 0);
        if (++node->failed_reports == FAILED_REPORTS_REENUMERATE) {
            node->device->reenumerate();
            return;
        }
    }
    node->device->submit_request(urb);
}

// clearing the input halt resets the device's data toggle. reset the host
// controller's toggle too, then retry the read
void __stdcall xid_input_halt_cleared(Urb *urb, void *context)
{
    XidHandle *handle = (XidHandle *)context;
    XidNode *node = handle->node;
    if (node->removed || handle->closing) {
        return;
    }
    if (USBD_SUCCESS(urb->status)) {
        urb->size = URB_ENDPOINT_STATE_SIZE;
        urb->function = URB_FUNCTION_SET_ENDPOINT_STATE;
        urb->complete = 0;
        urb->endpoint_handle = handle->interrupt_in;
        urb->endpoint_state = URB_ENDPOINT_RESET_TOGGLE;
        node->device->submit_request(urb);
        URB_BUILD_BULK_OR_INTERRUPT_TRANSFER(&handle->urb, handle->interrupt_in,
                                             handle->buffer, node->input_size,
                                             URB_DIRECTION_IN, TRUE,
                                             xid_report_complete, handle);
        node->device->submit_request(urb);
    } else {
        node->device->reenumerate();
    }
}

#define ANALOG_BUTTON_MIN 0x20 // lower readings become 0
// these buttons or any analog button at or above the threshold reset the
// automatic power-down timer
#define POWER_DOWN_RESET_BUTTONS                                               \
    (XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_DOWN |                       \
     XINPUT_GAMEPAD_DPAD_LEFT | XINPUT_GAMEPAD_DPAD_RIGHT |                    \
     XINPUT_GAMEPAD_START | XINPUT_GAMEPAD_BACK)

void __fastcall xid_gamepad_report(XidHandle *handle)
{
    int pressed = 0;
    XINPUT_GAMEPAD *gamepad = (XINPUT_GAMEPAD *)handle->report;
    if (handle->urb.transfer.length < XID_REPORT_HEADER_SIZE) {
        return;
    }
    memcpy(gamepad, handle->buffer + XID_REPORT_HEADER_SIZE,
           handle->urb.transfer.length - XID_REPORT_HEADER_SIZE);
    for (ULONG i = 0; i < sizeof(gamepad->bAnalogButtons); i++) {
        if (gamepad->bAnalogButtons[i] < ANALOG_BUTTON_MIN) {
            gamepad->bAnalogButtons[i] = 0;
        } else {
            pressed = 1;
        }
    }
    if (pressed || (gamepad->wButtons & POWER_DOWN_RESET_BUTTONS)) {
        XAutoPowerDownResetTimer();
    }
}

void __fastcall xid_copy_report(XidHandle *handle)
{
    // @bug memory: a read short of a header wraps this length to nearly 4 GB
    memcpy(handle->report, handle->buffer + XID_REPORT_HEADER_SIZE,
           handle->urb.transfer.length - XID_REPORT_HEADER_SIZE);
    XAutoPowerDownResetTimer();
}

void __fastcall xid_feedback_complete(Urb *urb, XidFeedback *feedback)
{
    KEVENT *event = (KEVENT *)feedback->event_object;
    feedback->status = usbd_status_to_error(urb->status);
    if (event) {
        KeSetEvent(event, IO_NO_INCREMENT, FALSE);
        ObfDereferenceObject(event);
    }
}

// clearing the output halt resets the device's data toggle. reset the host
// controller's toggle too, then complete the stalled report
void __stdcall xid_output_halt_cleared(Urb *urb, void *context)
{
    XidFeedback *feedback = (XidFeedback *)context;
    XidHandle *handle = feedback->handle;
    XidNode *node = handle->node;
    if (handle->closing || node->removed) {
        urb->status = USBD_STATUS_DEVICE_GONE;
    } else {
        if (USBD_SUCCESS(urb->status)) {
            urb->size = URB_ENDPOINT_STATE_SIZE;
            urb->function = URB_FUNCTION_SET_ENDPOINT_STATE;
            urb->complete = 0;
            urb->endpoint_handle = handle->interrupt_out;
            urb->endpoint_state = URB_ENDPOINT_RESET_TOGGLE;
            node->device->submit_request(urb);
        }
        urb->status = USBD_STATUS_STALL;
    }
    xid_feedback_complete(urb, feedback);
}

void __stdcall usbd_signal_event(Urb *urb, void *context)
{
    KeSetEvent((KEVENT *)context, IO_NO_INCREMENT, FALSE);
}

#define REQUEST_TIMEOUT 50 // timeout in milliseconds for xid_wait_request

void __fastcall xid_wait_request(UsbDevice *device, Urb *urb, KEVENT *event)
{
    LARGE_INTEGER timeout;
    timeout.QuadPart = MS_FROM_NOW(REQUEST_TIMEOUT);
    if (KeWaitForSingleObject(event, Executive, KernelMode, FALSE, &timeout) ==
        STATUS_TIMEOUT) {
        // @bug memory: a request can finish between timeout and cancellation.
        // canceling the completed request frees the tail descriptor while the
        // endpoint still points to it
        device->cancel_request(urb);
        KeWaitForSingleObject(event, Executive, KernelMode, FALSE, 0);
    }
}

static __forceinline void xid_turn_away(XidNode *node)
{
    UsbDevice *device = node->device;
    node->used = 0;
    node->device = 0;
    xid_nodes_used--;
    device->set_extension(0);
    device->add_complete(USBD_STATUS_UNSUPPORTED_DEVICE);
}

// a keyboard's reports on the boot protocol, in bytes
#define KEYBOARD_INPUT_SIZE 8
#define KEYBOARD_OUTPUT_SIZE 1

// finish keyboard startup. xid_mouse_idle_complete handles mice. reject an
// unsupported type or a duplicate of the same type on this port
void __stdcall xid_keyboard_idle_complete(Urb *urb, void *context)
{
    XidNode *node = (XidNode *)context;
    KeCancelTimer(&xid_timer);
    XidTypeDescription *type = xid_find_type(XID_KEYBOARD, &node->type_index);
    if (type && !xid_find_node(type, node->device->get_port())) {
        node->subtype = 0;
        node->type = type;
        node->input_size = KEYBOARD_INPUT_SIZE;
        node->output_size = KEYBOARD_OUTPUT_SIZE;
        node->device->set_type_index(node->type_index);
        node->device->add_complete(USBD_STATUS_SUCCESS);
        node->ready = 1;
    } else {
        // @hack spelling: this branch clears node->device before node->used and
        // bypasses xid_turn_away
        UsbDevice *device = node->device;
        node->device = 0;
        node->used = 0;
        xid_nodes_used--;
        device->set_extension(0);
        device->add_complete(USBD_STATUS_UNSUPPORTED_DEVICE);
    }
}

void __stdcall xid_mouse_idle_complete(Urb *urb, void *context)
{
    XidNode *node = (XidNode *)context;
    KeCancelTimer(&xid_timer);
    XidTypeDescription *type = xid_find_type(XID_MOUSE, &node->type_index);
    if (type && !xid_find_node(type, node->device->get_port())) {
        node->type = type;
        node->subtype = 0;
        UCHAR length = type->input_report->length;
        if (node->in_max_packet < length) {
            node->input_size = node->in_max_packet;
        } else {
            node->input_size = length;
        }
        node->output_size = 0;
        node->device->set_type_index(node->type_index);
        node->device->add_complete(USBD_STATUS_SUCCESS);
        node->ready = 1;
    } else {
        xid_turn_away(node);
    }
}

// removal and xid_close can both request teardown. only the first starts it
void __fastcall xid_start_close(XidHandle *handle)
{
    if (handle->close_started) {
        return;
    }
    handle->close_started = 1;
    xid_close_next_endpoint((Urb *)&handle->close_urb, handle);
}

// complete an output report after clearing any stall on the interrupt-out
// endpoint. on endpoint 0, the next setup packet clears the stall
void __stdcall xid_output_complete(Urb *urb, void *context)
{
    XidFeedback *feedback = (XidFeedback *)context;
    XidHandle *handle = feedback->handle;
    XidNode *node = handle->node;
    if (handle->closing || node->removed) {
        urb->status = USBD_STATUS_DEVICE_GONE;
    }
    if (urb->status == USBD_STATUS_STALL &&
        urb->function == URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER) {
        URB_BUILD_CONTROL_TRANSFER(urb, 0, 0, 0, 0, FALSE,
                                   xid_output_halt_cleared, feedback);
        URB_BUILD_SETUP_PACKET(&urb->transfer.setup, USB_RECIPIENT_ENDPOINT,
                               USB_REQUEST_CLEAR_FEATURE,
                               USB_FEATURE_ENDPOINT_HALT, node->out_endpoint,
                               0);
        node->device->submit_request(urb);
    } else {
        xid_feedback_complete(urb, feedback);
    }
}

void __stdcall xid_keyboard_protocol_complete(Urb *urb, void *context)
{
    XidNode *node = (XidNode *)context;
    KeCancelTimer(&xid_timer);
    URB_BUILD_CONTROL_TRANSFER(&xid_start_urb, 0, 0, 0, 0, TRUE,
                               xid_keyboard_idle_complete, node);
    URB_BUILD_SETUP_PACKET(
        &xid_start_urb.transfer.setup, USB_TYPE_CLASS | USB_RECIPIENT_INTERFACE,
        HID_REQUEST_SET_IDLE, HID_IDLE_INDEFINITE, node->interface_number, 0);
    xid_set_request_timer();
    node->device->submit_request(&xid_start_urb);
}

// the mouse keeps its current protocol
//
// @hack redundant: urb is unused. xid_hid_start armed a timer without issuing a
// request
void xid_mouse_set_idle(Urb *urb, XidNode *node)
{
    KeCancelTimer(&xid_timer);
    URB_BUILD_CONTROL_TRANSFER(&xid_start_urb, 0, 0, 0, 0, TRUE,
                               xid_mouse_idle_complete, node);
    URB_BUILD_SETUP_PACKET(
        &xid_start_urb.transfer.setup, USB_TYPE_CLASS | USB_RECIPIENT_INTERFACE,
        HID_REQUEST_SET_IDLE, HID_IDLE_INDEFINITE, node->interface_number, 0);
    xid_set_request_timer();
    node->device->submit_request(&xid_start_urb);
}

void __stdcall xid_remove_device(UsbDevice *device)
{
    XidNode *node = (XidNode *)device->get_extension();
    XidHandle *handle = node->handle;
    node->removed = 1;
    if (handle) {
        if (handle->type->remove) {
            handle->type->remove(handle);
        }
        xid_start_close(node->handle);
    } else {
        xid_remove_node(node);
    }
}

void __fastcall xid_close(XidHandle *handle)
{
    KEVENT event;
    KIRQL irql = KeRaiseIrqlToDpcLevel();
    if (handle->type->close) {
        handle->type->close(handle);
    }
    if (handle->node) {
        handle->closing = 1;
        KeInitializeEvent(&event, NotificationEvent, FALSE);
        handle->close_event = &event;
        xid_start_close(handle);
        KfLowerIrql(irql);
        KeWaitForSingleObject(&event, Executive, KernelMode, FALSE, 0);
    } else {
        KfLowerIrql(irql);
    }
    handle->type->available++;
    handle->next_free = xid_free_handles;
    xid_free_handles = handle;
}

ULONG __fastcall xid_set_state(XidHandle *handle, XidFeedback *feedback)
{
    XidNode *node = handle->node;
    KIRQL irql = KeRaiseIrqlToDpcLevel();
    if (!node || node->removed) {
        feedback->status = ERROR_DEVICE_NOT_CONNECTED;
    } else if (!node->output_size) {
        feedback->status = ERROR_NOT_SUPPORTED;
    } else {
        if (feedback->event) {
            if (!NT_SUCCESS(ObReferenceObjectByHandle(
                    feedback->event, ExEventObjectType,
                    &feedback->event_object))) {
                feedback->event = 0;
                feedback->event_object = 0;
            }
        } else {
            feedback->event_object = 0;
        }
        UCHAR *report = &feedback->report_id;
        if (!feedback->report_id &&
            node->output_size < feedback->report_length) {
            feedback->report_length = node->output_size;
        }
        if (node->type->flags & XID_TYPE_OUTPUT_NO_HEADER) {
            // @bug memory: report_length includes a two-byte header that this
            // path skips. the transfer extends two bytes past the report. no
            // type in the table sets this flag
            report = feedback->report;
        }
        if (handle->interrupt_out) {
            URB_BUILD_BULK_OR_INTERRUPT_TRANSFER(
                &feedback->urb, handle->interrupt_out, report,
                feedback->report_length, URB_DIRECTION_OUT, FALSE,
                xid_output_complete, feedback);
        } else {
            URB_BUILD_CONTROL_TRANSFER(
                &feedback->urb, 0, report, feedback->report_length,
                URB_DIRECTION_OUT, FALSE, xid_output_complete, feedback);
            URB_BUILD_SETUP_PACKET(
                &feedback->urb.transfer.setup,
                USB_TYPE_CLASS | USB_RECIPIENT_INTERFACE,
                HID_REQUEST_SET_REPORT,
                HID_REPORT_TYPE_OUTPUT << 8 | feedback->report_id,
                node->interface_number, feedback->report_length);
        }
        feedback->handle = handle;
        feedback->status =
            usbd_status_to_error(node->device->submit_request(&feedback->urb));
    }
    KfLowerIrql(irql);
    return feedback->status;
}

// bInterfaceProtocol, for USB_CLASS_HID
#define HID_INTERFACE_PROTOCOL_KEYBOARD 1
#define HID_INTERFACE_PROTOCOL_MOUSE 2
#define HID_PROTOCOL_BOOT 0 // HID_REQUEST_SET_PROTOCOL's wValue

// without a valid XID descriptor, accept only HID keyboards and mice
void xid_hid_start(Urb *urb, XidNode *node)
{
    UsbInterfaceDescriptor *descriptor =
        node->device->get_interface_descriptor();
    if (descriptor->bInterfaceClass == USB_CLASS_HID &&
        descriptor->bInterfaceProtocol == HID_INTERFACE_PROTOCOL_KEYBOARD) {
        URB_BUILD_CONTROL_TRANSFER(&xid_start_urb, 0, 0, 0, 0, TRUE,
                                   xid_keyboard_protocol_complete, node);
        URB_BUILD_SETUP_PACKET(&xid_start_urb.transfer.setup,
                               USB_TYPE_CLASS | USB_RECIPIENT_INTERFACE,
                               HID_REQUEST_SET_PROTOCOL, HID_PROTOCOL_BOOT,
                               node->interface_number, 0);
        xid_set_request_timer();
        node->device->submit_request(&xid_start_urb);
    } else if (descriptor->bInterfaceClass == USB_CLASS_HID &&
               descriptor->bInterfaceProtocol == HID_INTERFACE_PROTOCOL_MOUSE) {
        xid_set_request_timer();
        xid_mouse_set_idle(urb, node);
    } else {
        xid_turn_away(node);
    }
}

// nothing reads wAlternateProductIds
#define XID_DESCRIPTOR_SIZE_MIN offsetof(XidDescriptor, wAlternateProductIds)

void __stdcall xid_descriptor_complete(Urb *urb, void *context)
{
    XidNode *node = (XidNode *)context;
    KeCancelTimer(&xid_timer);
    if (USBD_ERROR(urb->status) ||
        urb->transfer.length < XID_DESCRIPTOR_SIZE_MIN ||
        xid_descriptor.bLength < XID_DESCRIPTOR_SIZE_MIN ||
        xid_descriptor.bDescriptorType != XID_DESCRIPTOR_TYPE ||
        !xid_descriptor.bcdXid) {
        xid_hid_start(urb, node);
        return;
    }
    node->type = xid_find_type(xid_descriptor.bType, &node->type_index);
    node->subtype = xid_descriptor.bSubType;
    node->input_size = xid_descriptor.bMaxInputReportSize;
    node->output_size = xid_descriptor.bMaxOutputReportSize;
    if (node->type &&
        xid_descriptor.bMaxInputReportSize >= XID_REPORT_HEADER_SIZE &&
        xid_descriptor.bMaxInputReportSize <= XID_INPUT_REPORT_SIZE_MAX &&
        node->input_size <= node->in_max_packet &&
        (!node->out_endpoint || node->output_size <= node->out_max_packet)) {
        node->device->set_type_index(node->type_index);
        node->device->add_complete(USBD_STATUS_SUCCESS);
        node->ready = 1;
    } else {
        xid_turn_away(node);
    }
}

ULONG __fastcall xid_open(XidTypeDescription *type, ULONG port,
                          XidHandle **opened,
                          XINPUT_POLLING_PARAMETERS *polling)
{
    ULONG error = 0;
    int taken = 0;
    XidHandle *handle;
    LONG status;
    XidHandle *close_handle;
    *opened = 0;
    KIRQL irql = KeRaiseIrqlToDpcLevel();
    XidNode *node = xid_find_node(type, port);
    if (!node) {
        error = ERROR_DEVICE_NOT_CONNECTED;
        goto done;
    }
    if (node->handle) {
        error = ERROR_SHARING_VIOLATION;
        goto done;
    }
    if (!type->available) {
        error = ERROR_OUTOFMEMORY;
        goto done;
    }
    type->available--;
    // @bug memory: the type table allows more simultaneous opens than
    // GROUP_HANDLES_MAX. nothing checks for an empty free list here
    handle = xid_free_handles;
    xid_free_handles = handle->next_free;
    // @hack redundant: a copy of handle for the close at the end
    close_handle = handle;
    memset(handle, 0, sizeof(XidHandle));
    handle->node = node;
    handle->type = type;
    handle->auto_poll = polling->fAutoPoll;
    handle->new_report = 0;
    node->handle = handle;
    taken = 1;
    status = xid_open_endpoints(handle, polling);
    if (USBD_SUCCESS(status) && type->open) {
        status =
            type->open(handle) ? USBD_STATUS_SUCCESS : USBD_STATUS_NO_MEMORY;
    }
    if (USBD_SUCCESS(status)) {
        // supply the default report until the first input arrives
        memcpy(handle->buffer + XID_REPORT_HEADER_SIZE,
               type->input_report->report, type->input_report->length);
        memcpy(handle->report, handle->buffer + XID_REPORT_HEADER_SIZE,
               sizeof(handle->report));
        if (!(type->flags & XID_TYPE_NO_INITIAL_REPORT)) {
            KEVENT event;
            KeInitializeEvent(&event, SynchronizationEvent, FALSE);
            ULONG input_size = node->input_size;
            URB_BUILD_CONTROL_TRANSFER(&handle->urb, 0, handle->buffer,
                                       input_size, URB_DIRECTION_IN, TRUE,
                                       usbd_signal_event, &event);
            URB_BUILD_SETUP_PACKET(
                &handle->urb.transfer.setup,
                USB_DIRECTION_IN | USB_TYPE_CLASS | USB_RECIPIENT_INTERFACE,
                HID_REQUEST_GET_REPORT, HID_REPORT_TYPE_INPUT << 8,
                node->interface_number, input_size);
            node->device->submit_request(&handle->urb);
            KfLowerIrql(irql);
            xid_wait_request(node->device, &handle->urb, &event);
            irql = KeRaiseIrqlToDpcLevel();
            if (!handle->node || node->removed) {
                error = ERROR_DEVICE_NOT_CONNECTED;
                goto done;
            }
            if (USBD_SUCCESS(handle->urb.status)) {
                type->report(handle);
            }
        }
        URB_BUILD_BULK_OR_INTERRUPT_TRANSFER(&handle->urb, handle->interrupt_in,
                                             handle->buffer, node->input_size,
                                             URB_DIRECTION_IN, TRUE,
                                             xid_report_complete, handle);
        node->failed_reports = 0;
        if (handle->auto_poll) {
            node->device->submit_request(&handle->urb);
        }
        *opened = handle;
        taken = 0;
    } else {
        error = usbd_status_to_error(status);
    }
done:
    KfLowerIrql(irql);
    if (taken) {
        xid_close(close_handle);
    }
    return error;
}

void __stdcall xid_add_device(UsbDevice *device)
{
    UCHAR index = 0;
    if (xid_nodes_used < xid_node_count) {
        while (xid_nodes[index].used) {
            index++;
        }
        xid_nodes_used++;
        XidNode *node = &xid_nodes[index];
        xid_starting_index = index;
        device->set_extension(node);
        node->device = device;
        node->removed = 0;
        node->unk_4_2 = 0;
        node->ready = 0;
        node->used = 1;
        node->interface_number = device->get_interface_number();
        node->handle = 0;
        // @bug memory: if the interface lacks an interrupt input endpoint, the
        // descriptor lookup returns null and the address read dereferences it
        UsbEndpointDescriptor *endpoint = device->find_endpoint_descriptor(
            USB_ENDPOINT_TYPE_INTERRUPT, TRUE, 0);
        node->in_endpoint = endpoint->bEndpointAddress;
        node->in_max_packet = (UCHAR)endpoint->wMaxPacketSize;
        endpoint = device->find_endpoint_descriptor(USB_ENDPOINT_TYPE_INTERRUPT,
                                                    FALSE, 0);
        if (endpoint) {
            node->out_endpoint = endpoint->bEndpointAddress;
            node->out_max_packet = (UCHAR)endpoint->wMaxPacketSize;
        } else {
            node->out_endpoint = 0;
            node->out_max_packet = 0;
        }
        URB_BUILD_CONTROL_TRANSFER(&xid_start_urb, 0, &xid_descriptor,
                                   sizeof(xid_descriptor), URB_DIRECTION_IN,
                                   TRUE, xid_descriptor_complete, node);
        URB_BUILD_SETUP_PACKET(
            &xid_start_urb.transfer.setup,
            USB_DIRECTION_IN | USB_TYPE_VENDOR | USB_RECIPIENT_INTERFACE,
            XID_REQUEST_GET_DESCRIPTOR, XID_DESCRIPTOR_TYPE << 8,
            node->interface_number, sizeof(xid_descriptor));
        KeInitializeDpc(&xid_dpc, xid_request_timeout, device);
        xid_set_request_timer();
        device->submit_request(&xid_start_urb);
    } else {
        device->add_complete(USBD_STATUS_NO_MEMORY);
    }
}
