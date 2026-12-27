// XInput entry points and controller types

#include <string.h>
#include <winbase.h>
#include <winerror.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include <xinput.h>
#include "xpp/section.h"
#include "xpp/urb.h"
#include "xpp/usb.h"
#include "xpp/usbd/device.h"
#include "xpp/xid/xid.h"

XidTypeDescription *__fastcall
xid_find_device_type(XPP_DEVICE_TYPE *device_type);

XPP_DEVICE_TYPE XDEVICE_TYPE_GAMEPAD_TABLE = {0};

XINPUT_GAMEPAD xid_gamepad_input = {
#include "xpp/xid/xinput/xid_gamepad_input.inc"
};

XidDefaultReport xid_gamepad_input_report = {
#include "xpp/xid/xinput/xid_gamepad_input_report.inc"
};

XINPUT_RUMBLE xid_gamepad_output = {
#include "xpp/xid/xinput/xid_gamepad_output.inc"
};

XidDefaultReport xid_gamepad_output_report = {
#include "xpp/xid/xinput/xid_gamepad_output_report.inc"
};

XINPUT_POLLING_PARAMETERS xid_gamepad_polling = {
#include "xpp/xid/xinput/xid_gamepad_polling.inc"
};

XidTypeDescription xid_gamepad_description = {
#include "xpp/xid/xinput/xid_gamepad_description.inc"
};

XPP_DEVICE_TYPE XDEVICE_TYPE_IR_REMOTE_TABLE = {0};

UCHAR xid_remote_input[4] = {
#include "xpp/xid/xinput/xid_remote_input.inc"
};

XidDefaultReport xid_remote_input_report = {
#include "xpp/xid/xinput/xid_remote_input_report.inc"
};

XINPUT_POLLING_PARAMETERS xid_remote_polling = {
#include "xpp/xid/xinput/xid_remote_polling.inc"
};

// @bug memory: a remote takes no output report, but its type sets neither
// XID_TYPE_NO_CAPABILITIES nor XID_TYPE_NO_OUTPUT. XInputGetCapabilities and
// XInputSetState then read a null output_report. the game opens no remote
XidTypeDescription xid_remote_description = {
#include "xpp/xid/xinput/xid_remote_description.inc"
};

HANDLE __stdcall XInputOpen(XPP_DEVICE_TYPE *type, DWORD port, DWORD slot,
                            XINPUT_POLLING_PARAMETERS *polling)
{
    // @hack redundant: this null, since xid_open sets handle in any case
    XidHandle *handle = 0;
    XidTypeDescription *description = xid_find_device_type(type);
    if (!description) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    if (!polling) {
        polling = description->default_polling;
    }
    ULONG error = xid_open(
        description,
        slot == XDEVICE_BOTTOM_SLOT ? port + XPP_PORT_BOTTOM_SLOT : port,
        &handle, polling);
    if (!handle) {
        SetLastError(error);
    }
    return handle;
}

void __stdcall XInputClose(HANDLE device)
{
    xid_close((XidHandle *)device);
}

#define XID_REQUEST_GET_CAPABILITIES 0x01 // a vendor request

DWORD __stdcall XInputGetCapabilities(HANDLE device,
                                      XINPUT_CAPABILITIES *capabilities)
{
    XidHandle *handle = (XidHandle *)device;
    Urb urb;
    KEVENT event;
    ULONG error = 0;
    KIRQL irql = KeRaiseIrqlToDpcLevel();
    XidNode *node = handle->node;
    if (node && !node->removed) {
        memset(capabilities, 0, sizeof(XINPUT_CAPABILITIES));
        capabilities->SubType = node->subtype;
        if (node->type->flags & XID_TYPE_NO_CAPABILITIES) {
            error = ERROR_ACCESS_DENIED;
            goto done;
        }
        ULONG length = node->type->output_report->length;
        KeInitializeEvent(&event, NotificationEvent, FALSE);
        // each two-byte report header overlaps the preceding field. reading In
        // replaces the header written over its last bytes by the Out read.
        // clearing Reserved then removes the In header
        URB_BUILD_CONTROL_TRANSFER(
            &urb, 0, (UCHAR *)&capabilities->Out - XID_REPORT_HEADER_SIZE,
            length + XID_REPORT_HEADER_SIZE, URB_DIRECTION_IN, TRUE,
            usbd_signal_event, &event);
        URB_BUILD_SETUP_PACKET(
            &urb.transfer.setup,
            USB_DIRECTION_IN | USB_TYPE_VENDOR | USB_RECIPIENT_INTERFACE,
            XID_REQUEST_GET_CAPABILITIES, HID_REPORT_TYPE_OUTPUT << 8,
            node->interface_number, length + XID_REPORT_HEADER_SIZE);
        node->device->submit_request(&urb);
        KfLowerIrql(irql);
        xid_wait_request(node->device, &urb, &event);
        irql = KeRaiseIrqlToDpcLevel();
        if (!handle->node || node->removed) {
            error = ERROR_DEVICE_NOT_CONNECTED;
            goto done;
        }
        if (USBD_ERROR(urb.status)) {
            error = usbd_status_to_error(urb.status);
            goto done;
        }
        length = node->type->input_report->length;
        // @bug logic: an answer that ends short still succeeds, and leaves
        // Out's header in In's sThumbRY. the game reads only SubType
        URB_BUILD_CONTROL_TRANSFER(
            &urb, 0, (UCHAR *)&capabilities->In - XID_REPORT_HEADER_SIZE,
            length + XID_REPORT_HEADER_SIZE, URB_DIRECTION_IN, TRUE,
            usbd_signal_event, &event);
        URB_BUILD_SETUP_PACKET(
            &urb.transfer.setup,
            USB_DIRECTION_IN | USB_TYPE_VENDOR | USB_RECIPIENT_INTERFACE,
            XID_REQUEST_GET_CAPABILITIES, HID_REPORT_TYPE_INPUT << 8,
            node->interface_number, length + XID_REPORT_HEADER_SIZE);
        KeInitializeEvent(&event, NotificationEvent, FALSE);
        node->device->submit_request(&urb);
        KfLowerIrql(irql);
        xid_wait_request(node->device, &urb, &event);
        irql = KeRaiseIrqlToDpcLevel();
        if (!handle->node || node->removed) {
            error = ERROR_DEVICE_NOT_CONNECTED;
        } else if (USBD_ERROR(urb.status)) {
            error = usbd_status_to_error(urb.status);
        }
    } else {
        error = ERROR_DEVICE_NOT_CONNECTED;
    }
done:
    capabilities->Reserved = 0;
    KfLowerIrql(irql);
    return error;
}

DWORD __stdcall XInputGetState(HANDLE device, XINPUT_STATE *state)
{
    XidHandle *handle = (XidHandle *)device;
    ULONG error = 0;
    KIRQL irql = KeRaiseIrqlToDpcLevel();
    if (handle->type->flags & XID_TYPE_NO_STATE) {
        KfLowerIrql(irql);
        return ERROR_INVALID_PARAMETER;
    }
    if (!handle->node || handle->node->removed) {
        error = ERROR_DEVICE_NOT_CONNECTED;
    }
    state->dwPacketNumber = handle->packet_number;
    handle->new_report = 0;
    memcpy(&state->Gamepad, handle->report, handle->type->input_report->length);
    KfLowerIrql(irql);
    return error;
}

DWORD __stdcall XInputSetState(HANDLE device, XINPUT_FEEDBACK *feedback)
{
    XidHandle *handle = (XidHandle *)device;
    XidFeedback *xid_feedback = (XidFeedback *)feedback;
    if (handle->type->flags & XID_TYPE_NO_OUTPUT) {
        return ERROR_INVALID_PARAMETER;
    }
    xid_feedback->report_id = 0;
    xid_feedback->report_length =
        handle->type->output_report->length + XID_REPORT_HEADER_SIZE;
    return xid_set_state(handle, xid_feedback);
}

XidTypeDescription *__fastcall xid_find_type(UCHAR xid_type, UCHAR *index)
{
    *index = 0;
    UCHAR type_index = 0;
    for (XidTypeDescription **entry = &xid_descriptions_begin + 1;
         entry < &xid_descriptions_end; entry++) {
        if (!*entry) {
            continue;
        }
        if ((*entry)->xid_type == xid_type) {
            *index = type_index;
            return *entry;
        }
        type_index++;
    }
    return 0;
}

// return the table's type for device_type, or null
XidTypeDescription *__fastcall
xid_find_device_type(XPP_DEVICE_TYPE *device_type)
{
    for (XidTypeDescription **entry = &xid_descriptions_begin + 1;
         entry < &xid_descriptions_end; entry++) {
        if (*entry && (*entry)->device_type == device_type) {
            return *entry;
        }
    }
    return 0;
}
