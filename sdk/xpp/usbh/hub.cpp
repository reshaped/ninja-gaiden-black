// the hub interrupt endpoint reports port changes. the driver adds or removes
// the affected devices in the USB tree

#include <string.h>
#include <windef.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include "xpp/section.h"
#include "xpp/urb.h"
#include "xpp/usb.h"
#include "xpp/usbd/class_driver.h"
#include "xpp/usbd/device.h"
#include "xpp/usbh/usbh.h"

// the driver serves a hub's first PORTS_MAX ports, which leaves a bit of
// ports_changed for the hub itself
#define PORTS_MAX 7

// the hub class's features, for the wValue of USB_REQUEST_CLEAR_FEATURE and
// USB_REQUEST_SET_FEATURE
#define C_HUB_LOCAL_POWER 0
#define C_HUB_OVER_CURRENT 1
#define PORT_ENABLE 1
#define PORT_RESET 4
#define PORT_POWER 8
#define C_PORT_CONNECTION 16
#define C_PORT_ENABLE 17
#define C_PORT_SUSPEND 18
#define C_PORT_OVER_CURRENT 19
#define C_PORT_RESET 20

// the bits of wPortStatus, wPortChange and wHubChange, as
// USB_REQUEST_GET_STATUS returns them
#define PORT_STATUS_CONNECTION 0x0001
#define PORT_STATUS_ENABLE 0x0002
#define PORT_STATUS_RESET 0x0010
#define PORT_STATUS_LOW_SPEED 0x0200
#define PORT_CHANGE_CONNECTION 0x0001
#define PORT_CHANGE_ENABLE 0x0002
#define PORT_CHANGE_SUSPEND 0x0004
#define PORT_CHANGE_OVER_CURRENT 0x0008
#define PORT_CHANGE_RESET 0x0010
#define HUB_CHANGE_LOCAL_POWER 0x0001
#define HUB_CHANGE_OVER_CURRENT 0x0002

#define HUB_DESCRIPTOR_TYPE 0x29

// the start of a hub descriptor
struct UsbHubDescriptor {
    UCHAR bDescLength;
    UCHAR bDescriptorType; // HUB_DESCRIPTOR_TYPE
    UCHAR bNbrPorts;
};

#define HUB_DESCRIPTOR_READ_LENGTH 8

// the bytes that USB_REQUEST_GET_STATUS returns: UsbHub's status and change
#define STATUS_LENGTH 4

// retries after a failed read or clear before enumerating the hub again
#define RETRIES 3

// usbh_timer_reason: what usbh_timeout does when the timer is due
#define TIMER_CONFIGURATION 0 // cancel a request of a hub's configuration
#define TIMER_RESET 1 // fail usbh_port_request's reset
#define TIMER_DISABLE 2 // fail usbh_port_request's disable
#define TIMER_POWER 3 // end usbh_powering_hub's busy status

// these are in milliseconds
#define CONFIGURATION_TIMEOUT 10000
#define POWER_WAIT 75
#define PORT_TIMEOUT 500

// a hub that the driver has taken, the extension of its UsbDevice
struct UsbHub {
    UCHAR in_use : 1;
    // the hub is gone. the next of its routines to test this closes it
    UCHAR removed : 1;
    UCHAR unk_0_2 : 1;
    // the hub failed and awaits a new enumeration, with no request under way
    UCHAR given_up : 1;
    UCHAR busy : 1; // it has called usbd_busy_begin
    UCHAR interrupt_address; // the interrupt endpoint's bEndpointAddress
    UCHAR port_count; // PORTS_MAX at most
    UCHAR port; // port number for urb, starting at 1. 0 selects the hub
    UCHAR ports_changed; // pending changes. bit 0 represents the hub
    UCHAR ports_connected; // connected ports, starting at bit 0 for port 1
    UCHAR retries; // retries so far on the current request
    UCHAR interrupt_max_packet; // STATUS_LENGTH at most
    Urb urb; // the hub's own request
    union {
        UCHAR change_bits; // the interrupt endpoint's report
        // hub or port status and change bits returned by USB_REQUEST_GET_STATUS
        struct {
            USHORT status;
            USHORT change;
        };
    };
    ULONG interrupt_endpoint; // its handle
};

void __stdcall usbh_init(UsbInitContext *context);
void __stdcall usbh_add(UsbDevice *hub);
void __stdcall usbh_remove(UsbDevice *hub);
void __stdcall usbh_connected_port_disabled(Urb *urb, void *context);
void __stdcall usbh_port_change_cleared(Urb *urb, void *context);
void __stdcall usbh_change_bits_read(Urb *urb, void *context);
void __stdcall usbh_next_port(UsbDevice *hub);

// a hub is of no type that the title knows
XPP_DEVICE_TYPE *usbh_types[1] = {
#include "xpp/usbh/hub/usbh_types.inc"
};

UsbClassDriver usbh_class_driver = {
#include "xpp/usbh/hub/usbh_class_driver.inc"
};

// what is read from the hub being configured: its configuration, and then its
// hub descriptor
union UsbhDescriptor {
    UsbConfigurationDescriptor configuration;
    UsbHubDescriptor hub;
    UCHAR bytes[0x30];
} usbh_descriptor;

// all hubs share this URB, so only one port request can run at a time
Urb usbh_port_urb;

UsbDevice *usbh_port_device;

// every hub shares the timer, which has one wait at a time
KTIMER usbh_timer;

KDPC usbh_dpc;

ULONG usbh_timer_reason; // a TIMER_

// hub waiting for port power, or null. XGetDeviceEnumerationStatus stays busy
// until the hub reports a change or POWER_WAIT expires
UsbHub *usbh_powering_hub;

USHORT usbh_max_hubs;

USHORT usbh_hub_count;

UsbHub *usbh_hubs;

#define USBH_POOL_TAG 'HBSU'

#define HUBS_MAX 6
#define MANY_DEVICES_HUBS_MAX 14 // when xpp_many_devices is set

void __stdcall usbh_init(UsbInitContext *context)
{
    usbh_max_hubs = xpp_many_devices ? MANY_DEVICES_HUBS_MAX : HUBS_MAX;
    usbh_hub_count = 0;
    // @bug memory: a null here is not tested for, and is written through
    usbh_hubs =
        (UsbHub *)usbd_allocate(usbh_max_hubs * sizeof(UsbHub), USBH_POOL_TAG);
    memset(usbh_hubs, 0, usbh_max_hubs * sizeof(UsbHub));
    KeInitializeTimerEx(&usbh_timer, NotificationTimer);
    usbh_powering_hub = 0;
}

// a reset that was sent ends later, in usbh_handle_port_change
void __stdcall usbh_port_reset_sent(Urb *urb, void *context)
{
    UsbDevice *hub = (UsbDevice *)context;
    if (USBD_ERROR(urb->status)) {
        KeCancelTimer(&usbh_timer);
        hub->reset_complete(urb->status, usbh_port_device);
    }
}

void __stdcall usbh_port_disable_done(Urb *urb, void *context)
{
    UsbDevice *hub = (UsbDevice *)context;
    KeCancelTimer(&usbh_timer);
    hub->disable_complete(urb->status, usbh_port_device);
}

void __stdcall usbh_disable_connected_port(UsbDevice *hub)
{
    UsbHub *state = (UsbHub *)hub->get_extension();
    URB_BUILD_CONTROL_TRANSFER(&state->urb, 0, 0, 0, 0, FALSE,
                               usbh_connected_port_disabled, hub);
    URB_BUILD_SETUP_PACKET(
        &state->urb.transfer.setup, USB_TYPE_CLASS | USB_RECIPIENT_OTHER,
        USB_REQUEST_CLEAR_FEATURE, PORT_ENABLE, state->port, 0);
    hub->submit_request(&state->urb);
}

// update the busy count only when this hub changes state
void __stdcall usbh_set_busy(UsbHub *state, BOOL busy)
{
    if (state->busy && !busy) {
        usbd_busy_end();
        state->busy = 0;
    } else if (!state->busy && busy) {
        usbd_busy_begin();
        state->busy = 1;
    }
}

// context points to the last hub added. a different hub can own the reset or
// disable because neither completion handler uses its receiver
void __stdcall usbh_timeout(KDPC *dpc, void *context, void *argument_1,
                            void *argument_2)
{
    UsbDevice *hub = (UsbDevice *)context;
    UsbHub *state = (UsbHub *)hub->get_extension();
    switch (usbh_timer_reason) {
    case TIMER_CONFIGURATION:
        hub->cancel_request(&state->urb);
        break;
    // @bug memory: neither timeout cancels usbh_port_urb. a later request can
    // reuse the URB while it is still active, or completion can arrive after
    // the device is freed
    case TIMER_RESET:
        hub->reset_complete(USBD_STATUS_REQUEST_FAILED, usbh_port_device);
        break;
    case TIMER_DISABLE:
        hub->disable_complete(USBD_STATUS_REQUEST_FAILED, usbh_port_device);
        break;
    case TIMER_POWER:
        if (usbh_powering_hub) {
            usbh_set_busy(usbh_powering_hub, FALSE);
            usbh_powering_hub = 0;
        }
        break;
    }
}

// starting the shared timer ends any pending port power wait early
void __stdcall usbh_start_timer(ULONG reason)
{
    if (usbh_powering_hub) {
        KeCancelTimer(&usbh_timer);
        usbh_set_busy(usbh_powering_hub, FALSE);
        usbh_powering_hub = 0;
    }
    LARGE_INTEGER wait;
    if (reason == TIMER_CONFIGURATION) {
        wait.QuadPart = MS_FROM_NOW(CONFIGURATION_TIMEOUT);
    } else if (reason == TIMER_POWER) {
        wait.QuadPart = MS_FROM_NOW(POWER_WAIT);
    } else {
        wait.QuadPart = MS_FROM_NOW(PORT_TIMEOUT);
    }
    usbh_timer_reason = reason;
    KeSetTimer(&usbh_timer, wait, &usbh_dpc);
}

// handle one of the port's changes, and clear it at the hub.
// usbh_port_change_cleared then comes back for the next
void __stdcall usbh_handle_port_change(UsbDevice *hub)
{
    UsbHub *state = (UsbHub *)hub->get_extension();
    USHORT feature;
    if (state->change & PORT_CHANGE_RESET) {
        // a reset change on any port completes the pending reset, even for a
        // different port
        if (usbh_timer_reason == TIMER_RESET && usbh_port_device) {
            ULONG status = USBD_STATUS_SUCCESS;
            KeCancelTimer(&usbh_timer);
            if (!(state->status & PORT_STATUS_ENABLE) ||
                (state->status & PORT_STATUS_RESET)) {
                status = USBD_STATUS_REQUEST_FAILED;
            } else if (state->status & PORT_STATUS_LOW_SPEED) {
                status = USBD_STATUS_LOW_SPEED;
            }
            UsbDevice *device = usbh_port_device;
            usbh_port_device = 0;
            hub->reset_complete(status, device);
        }
        state->change &= ~PORT_CHANGE_RESET;
        feature = C_PORT_RESET;
    } else if (state->change & PORT_CHANGE_CONNECTION) {
        UCHAR port = state->port;
        UCHAR bit = 1 << (port - 1);
        if (state->status & PORT_STATUS_CONNECTION) {
            if (state->ports_connected & bit) {
                hub->remove_device(port);
            }
            // usbh_connected_port_disabled adds the device
            usbh_disable_connected_port(hub);
            return;
        }
        if (state->ports_connected & bit) {
            state->ports_connected &= ~bit;
            hub->remove_device(port);
        }
        state->change &= ~PORT_CHANGE_CONNECTION;
        feature = C_PORT_CONNECTION;
    } else if (state->change & PORT_CHANGE_ENABLE) {
        state->change &= ~PORT_CHANGE_ENABLE;
        feature = C_PORT_ENABLE;
    } else if (state->change & PORT_CHANGE_SUSPEND) {
        state->change &= ~PORT_CHANGE_SUSPEND;
        feature = C_PORT_SUSPEND;
    } else if (state->change & PORT_CHANGE_OVER_CURRENT) {
        state->change &= ~PORT_CHANGE_OVER_CURRENT;
        feature = C_PORT_OVER_CURRENT;
    } else {
        state->change = 0;
        usbh_port_change_cleared(&state->urb, hub);
        return;
    }
    URB_BUILD_CONTROL_TRANSFER(&state->urb, 0, 0, 0, 0, FALSE,
                               usbh_port_change_cleared, hub);
    URB_BUILD_SETUP_PACKET(&state->urb.transfer.setup,
                           USB_TYPE_CLASS | USB_RECIPIENT_OTHER,
                           USB_REQUEST_CLEAR_FEATURE, feature, state->port, 0);
    hub->submit_request(&state->urb);
}

// the routine of the hub's last close. a hub that isn't removed failed to be
// configured
void __stdcall usbh_default_closed(Urb *urb, void *context)
{
    UsbDevice *hub = (UsbDevice *)context;
    UsbHub *state = (UsbHub *)hub->get_extension();
    hub->set_extension(0);
    state->in_use = 0;
    usbh_hub_count--;
    if (state->removed) {
        usbh_set_busy(state, FALSE);
        if (state == usbh_powering_hub) {
            KeCancelTimer(&usbh_timer);
            usbh_powering_hub = 0;
        }
        hub->remove_complete();
    } else {
        hub->add_complete(USBD_STATUS_NO_MEMORY);
    }
}

void __stdcall usbh_port_request(UsbDevice *hub, UCHAR port, UsbDevice *device,
                                 BOOLEAN disable)
{
    UsbHub *state = (UsbHub *)hub->get_extension();
    UCHAR request = USB_REQUEST_SET_FEATURE;
    USHORT feature = PORT_RESET;
    ULONG reason = TIMER_RESET;
    UrbComplete complete = usbh_port_reset_sent;
    if (!state || state->port_count < port) {
        // @bug logic: a failed disable calls reset_complete, which fails
        // enumeration and requests another disable. this repeats indefinitely
        // if usbh_connected_port_disabled left a device attached to a closed
        // hub
        hub->reset_complete(USBD_STATUS_NO_SUCH_PORT, device);
        return;
    }
    usbh_port_device = device;
    if (disable) {
        request = USB_REQUEST_CLEAR_FEATURE;
        feature = PORT_ENABLE;
        complete = usbh_port_disable_done;
        reason = TIMER_DISABLE;
    }
    URB_BUILD_CONTROL_TRANSFER(&usbh_port_urb, 0, 0, 0, 0, FALSE, complete,
                               hub);
    URB_BUILD_SETUP_PACKET(&usbh_port_urb.transfer.setup,
                           USB_TYPE_CLASS | USB_RECIPIENT_OTHER, request,
                           feature, port, 0);
    usbh_start_timer(reason);
    hub->submit_request(&usbh_port_urb);
}

// close endpoint 0 after the interrupt endpoint closes. call this directly if
// the interrupt endpoint never opened
void __stdcall usbh_interrupt_closed(Urb *urb, void *context)
{
    UsbDevice *hub = (UsbDevice *)context;
    urb->size = URB_CLOSE_ENDPOINT_SIZE;
    urb->function = URB_FUNCTION_CLOSE_DEFAULT_ENDPOINT;
    urb->complete = usbh_default_closed;
    urb->context = hub;
    hub->submit_request(urb);
}

// close the hub's endpoints, which ends in usbh_default_closed
void __stdcall usbh_close(UsbDevice *hub)
{
    UsbHub *state = (UsbHub *)hub->get_extension();
    URB_BUILD_CLOSE_ENDPOINT(&state->urb, state->interrupt_endpoint,
                             usbh_interrupt_closed, hub);
    hub->submit_request(&state->urb);
}

// the interrupt endpoint's halt is cleared at the hub. clear it at the host
// controller too, and read the changes again
void __stdcall usbh_halt_cleared(Urb *urb, void *context)
{
    UsbDevice *hub = (UsbDevice *)context;
    UsbHub *state = (UsbHub *)hub->get_extension();
    if (state->removed) {
        usbh_close(hub);
        return;
    }
    if (USBD_ERROR(urb->status)) {
        state->given_up = 1;
        hub->reenumerate();
        return;
    }
    urb->size = URB_ENDPOINT_STATE_SIZE;
    urb->function = URB_FUNCTION_SET_ENDPOINT_STATE;
    urb->complete = 0;
    urb->endpoint_handle = state->interrupt_endpoint;
    urb->endpoint_state = URB_ENDPOINT_RESET_TOGGLE;
    hub->submit_request(urb);
    URB_BUILD_BULK_OR_INTERRUPT_TRANSFER(
        urb, state->interrupt_endpoint, &state->change_bits,
        state->interrupt_max_packet, URB_DIRECTION_IN, TRUE,
        usbh_change_bits_read, hub);
    hub->submit_request(urb);
}

void __stdcall usbh_port_status_read(Urb *urb, void *context)
{
    UsbDevice *hub = (UsbDevice *)context;
    UsbHub *state = (UsbHub *)hub->get_extension();
    if (state->removed) {
        usbh_close(hub);
        return;
    }
    if (USBD_SUCCESS(urb->status)) {
        state->retries = 0;
        usbh_handle_port_change(hub);
    } else if (++state->retries > RETRIES) {
        state->given_up = 1;
        hub->reenumerate();
    } else {
        // the failed read left its count of bytes in length
        urb->transfer.length = STATUS_LENGTH;
        hub->submit_request(urb);
    }
}

void __stdcall usbh_hub_change_cleared(Urb *urb, void *context)
{
    UsbDevice *hub = (UsbDevice *)context;
    UsbHub *state = (UsbHub *)hub->get_extension();
    if (state->removed) {
        usbh_close(hub);
        return;
    }
    if (USBD_ERROR(urb->status)) {
        if (++state->retries > RETRIES) {
            state->given_up = 1;
            hub->reenumerate();
        } else {
            // @bug memory: the clear has no data and no buffer, so this sends
            // the hub STATUS_LENGTH bytes from address 0
            urb->transfer.length = STATUS_LENGTH;
            hub->submit_request(urb);
        }
    } else {
        state->retries = 0;
        usbh_next_port(hub);
    }
}

void __stdcall usbh_remove(UsbDevice *hub)
{
    UsbHub *state = (UsbHub *)hub->get_extension();
    state->removed = 1;
    ULONG bit = 1;
    UCHAR port = 1;
    do {
        if (state->ports_connected & bit) {
            hub->remove_device(port);
            state->ports_connected &= ~bit;
        }
        bit <<= 1;
        port++;
    } while (port <= state->port_count);
    // any other hub is closed by the next of its routines to test removed
    if (state->given_up) {
        usbh_close(hub);
    }
}

// clear the endpoint halt after a failed read before submitting another read
void __stdcall usbh_change_bits_read(Urb *urb, void *context)
{
    UsbDevice *hub = (UsbDevice *)context;
    UsbHub *state = (UsbHub *)hub->get_extension();
    if (state->removed) {
        usbh_close(hub);
        return;
    }
    if (USBD_SUCCESS(urb->status)) {
        // the first report ends the wait for the ports' power. the hub is
        // busy until its changes are handled
        if (state == usbh_powering_hub) {
            KeCancelTimer(&usbh_timer);
            usbh_powering_hub = 0;
        }
        usbh_set_busy(state, TRUE);
        state->retries = 0;
        state->ports_changed =
            ((1 << (state->port_count + 1)) - 1) & state->change_bits;
        usbh_next_port(hub);
    } else if (++state->retries > RETRIES) {
        state->given_up = 1;
        hub->reenumerate();
    } else {
        URB_BUILD_CONTROL_TRANSFER(urb, 0, 0, 0, 0, FALSE, usbh_halt_cleared,
                                   hub);
        URB_BUILD_SETUP_PACKET(&urb->transfer.setup, USB_RECIPIENT_ENDPOINT,
                               USB_REQUEST_CLEAR_FEATURE,
                               USB_FEATURE_ENDPOINT_HALT,
                               state->interrupt_address, 0);
        hub->submit_request(urb);
    }
}

void __stdcall usbh_hub_status_read(Urb *urb, void *context)
{
    UsbDevice *hub = (UsbDevice *)context;
    UsbHub *state = (UsbHub *)hub->get_extension();
    if (state->removed) {
        usbh_close(hub);
        return;
    }
    if (USBD_ERROR(urb->status)) {
        if (++state->retries > RETRIES) {
            state->given_up = 1;
            hub->reenumerate();
        } else {
            urb->transfer.length = STATUS_LENGTH;
            hub->submit_request(urb);
        }
        return;
    }
    state->retries = 0;
    USHORT feature;
    if (state->change & HUB_CHANGE_LOCAL_POWER) {
        feature = C_HUB_LOCAL_POWER;
        state->change &= ~HUB_CHANGE_LOCAL_POWER;
    } else if (state->change & HUB_CHANGE_OVER_CURRENT) {
        feature = C_HUB_OVER_CURRENT;
        state->change &= ~HUB_CHANGE_OVER_CURRENT;
    } else {
        usbh_next_port(hub);
        return;
    }
    URB_BUILD_CONTROL_TRANSFER(&state->urb, 0, 0, 0, 0, FALSE,
                               usbh_hub_change_cleared, hub);
    URB_BUILD_SETUP_PACKET(&state->urb.transfer.setup, USB_TYPE_CLASS,
                           USB_REQUEST_CLEAR_FEATURE, feature, 0, 0);
    hub->submit_request(&state->urb);
}

void __stdcall usbh_port_powered(Urb *urb, void *context)
{
    UsbDevice *hub = (UsbDevice *)context;
    UsbHub *state = (UsbHub *)hub->get_extension();
    // @bug logic: power requests start at port 1. a hub reporting zero ports
    // receives 256 requests before the byte counter wraps to zero
    if (state->port == state->port_count) {
        state->port = 0;
        URB_BUILD_BULK_OR_INTERRUPT_TRANSFER(
            &state->urb, state->interrupt_endpoint, &state->change_bits,
            state->interrupt_max_packet, URB_DIRECTION_IN, TRUE,
            usbh_change_bits_read, hub);
    } else {
        urb->transfer.setup.wIndex = ++state->port;
    }
    hub->submit_request(&state->urb);
}

// handle the next of ports_changed, or read the changes again after the last
void __stdcall usbh_next_port(UsbDevice *hub)
{
    UsbHub *state = (UsbHub *)hub->get_extension();
    UCHAR bit = 1;
    for (state->port = 0; state->port <= state->port_count;
         state->port++, bit <<= 1) {
        if (state->ports_changed & bit) {
            state->ports_changed &= ~bit;
            break;
        }
    }
    if (state->port > state->port_count) {
        URB_BUILD_BULK_OR_INTERRUPT_TRANSFER(
            &state->urb, state->interrupt_endpoint, &state->change_bits,
            state->interrupt_max_packet, URB_DIRECTION_IN, TRUE,
            usbh_change_bits_read, hub);
        usbh_set_busy(state, FALSE);
    } else if (state->port == 0) {
        URB_BUILD_CONTROL_TRANSFER(&state->urb, 0, &state->status,
                                   STATUS_LENGTH, URB_DIRECTION_IN, FALSE,
                                   usbh_hub_status_read, hub);
        URB_BUILD_SETUP_PACKET(&state->urb.transfer.setup,
                               USB_DIRECTION_IN | USB_TYPE_CLASS,
                               USB_REQUEST_GET_STATUS, 0, 0, STATUS_LENGTH);
    } else {
        URB_BUILD_CONTROL_TRANSFER(&state->urb, 0, &state->status,
                                   STATUS_LENGTH, URB_DIRECTION_IN, FALSE,
                                   usbh_port_status_read, hub);
        URB_BUILD_SETUP_PACKET(
            &state->urb.transfer.setup,
            USB_DIRECTION_IN | USB_TYPE_CLASS | USB_RECIPIENT_OTHER,
            USB_REQUEST_GET_STATUS, 0, state->port, STATUS_LENGTH);
    }
    hub->submit_request(&state->urb);
}

void __stdcall usbh_port_change_cleared(Urb *urb, void *context)
{
    UsbDevice *hub = (UsbDevice *)context;
    UsbHub *state = (UsbHub *)hub->get_extension();
    if (state->removed) {
        usbh_close(hub);
    } else if (state->change) {
        usbh_handle_port_change(hub);
    } else {
        usbh_next_port(hub);
    }
}

void __stdcall usbh_connected_port_disabled(Urb *urb, void *context)
{
    UsbDevice *hub = (UsbDevice *)context;
    UsbHub *state = (UsbHub *)hub->get_extension();
    state->change &= ~PORT_CHANGE_CONNECTION;
    UCHAR bit = 1 << (state->port - 1);
    // @bug memory: if the hub was removed during the disable, this still links
    // a child to it. the hub node is freed before enumeration asks it to reset
    // the child's port
    hub->add_device(state->port, USBD_RETRIES);
    state->ports_connected |= bit;
    URB_BUILD_CONTROL_TRANSFER(&state->urb, 0, 0, 0, 0, FALSE,
                               usbh_port_change_cleared, hub);
    URB_BUILD_SETUP_PACKET(
        &state->urb.transfer.setup, USB_TYPE_CLASS | USB_RECIPIENT_OTHER,
        USB_REQUEST_CLEAR_FEATURE, C_PORT_CONNECTION, state->port, 0);
    hub->submit_request(&state->urb);
}

void __stdcall usbh_hub_descriptor_read(Urb *urb, void *context)
{
    UsbDevice *hub = (UsbDevice *)context;
    UsbHub *state = (UsbHub *)hub->get_extension();
    KeCancelTimer(&usbh_timer);
    if (USBD_ERROR(urb->status)) {
        usbh_close(hub);
        return;
    }
    // @bug logic: the read length goes unchecked. after a short read, bNbrPorts
    // can still contain a byte from the configuration's wTotalLength
    state->port_count = usbh_descriptor.hub.bNbrPorts;
    if (state->port_count > PORTS_MAX) {
        state->port_count = PORTS_MAX;
    }
    usbh_start_timer(TIMER_POWER);
    usbh_powering_hub = state;
    usbh_set_busy(state, TRUE);
    hub->add_complete(USBD_STATUS_SUCCESS);
    state->port = 1;
    URB_BUILD_CONTROL_TRANSFER(&state->urb, 0, 0, 0, 0, FALSE,
                               usbh_port_powered, hub);
    URB_BUILD_SETUP_PACKET(&state->urb.transfer.setup,
                           USB_TYPE_CLASS | USB_RECIPIENT_OTHER,
                           USB_REQUEST_SET_FEATURE, PORT_POWER, state->port, 0);
    hub->submit_request(&state->urb);
}

void __stdcall usbh_configured(Urb *urb, void *context)
{
    UsbDevice *hub = (UsbDevice *)context;
    KeCancelTimer(&usbh_timer);
    if (USBD_ERROR(urb->status)) {
        usbh_close(hub);
        return;
    }
    URB_BUILD_CONTROL_TRANSFER(urb, 0, &usbh_descriptor,
                               HUB_DESCRIPTOR_READ_LENGTH, URB_DIRECTION_IN,
                               TRUE, usbh_hub_descriptor_read, hub);
    URB_BUILD_SETUP_PACKET(&urb->transfer.setup,
                           USB_DIRECTION_IN | USB_TYPE_CLASS,
                           USB_REQUEST_GET_DESCRIPTOR, HUB_DESCRIPTOR_TYPE << 8,
                           0, HUB_DESCRIPTOR_READ_LENGTH);
    usbh_start_timer(TIMER_CONFIGURATION);
    hub->submit_request(urb);
}

// in milliseconds. the endpoint's own bInterval is not read
#define INTERRUPT_INTERVAL 16

// a hub's one endpoint is its interrupt endpoint, which is opened here, before
// the hub is configured
void __stdcall usbh_configuration_read(Urb *urb, void *context)
{
    UsbDevice *hub = (UsbDevice *)context;
    UsbHub *state = (UsbHub *)hub->get_extension();
    KeCancelTimer(&usbh_timer);
    if (USBD_ERROR(urb->status)) {
        usbh_interrupt_closed(urb, hub);
        return;
    }
    ULONG offset = 0;
    UsbEndpointDescriptor *descriptor =
        (UsbEndpointDescriptor *)&usbh_descriptor;
    if (usbh_descriptor.configuration.wTotalLength > sizeof(usbh_descriptor)) {
        usbh_interrupt_closed(urb, hub);
        return;
    }
    ULONG length = usbh_descriptor.configuration.wTotalLength;
    if (urb->transfer.length < length) {
        usbh_interrupt_closed(urb, hub);
        return;
    }
    // @bug memory: only the start of each descriptor is checked. the endpoint
    // descriptor can extend past usbh_descriptor
    do {
        offset += descriptor->bLength;
        if (!descriptor->bLength || offset >= length) {
            usbh_interrupt_closed(urb, hub);
            return;
        }
        descriptor = (UsbEndpointDescriptor *)&usbh_descriptor.bytes[offset];
    } while (descriptor->bDescriptorType != USB_ENDPOINT_DESCRIPTOR_TYPE);
    // the reports are read over status and change
    if (descriptor->wMaxPacketSize <= STATUS_LENGTH) {
        state->interrupt_max_packet = descriptor->wMaxPacketSize;
    } else {
        state->interrupt_max_packet = STATUS_LENGTH;
    }
    state->interrupt_address = descriptor->bEndpointAddress;
    urb->size = URB_OPEN_ENDPOINT_SIZE;
    urb->function = URB_FUNCTION_OPEN_ENDPOINT;
    urb->complete = 0;
    urb->open.endpoint_address = descriptor->bEndpointAddress;
    urb->open.endpoint_type = descriptor->bmAttributes & USB_ENDPOINT_TYPE_MASK;
    urb->open.interval = INTERRUPT_INTERVAL;
    urb->open.max_packet = state->interrupt_max_packet;
    if (USBD_ERROR(hub->submit_request(urb))) {
        usbh_interrupt_closed(urb, hub);
        return;
    }
    state->interrupt_endpoint = urb->endpoint_handle;
    URB_BUILD_CONTROL_TRANSFER(urb, 0, 0, 0, 0, FALSE, usbh_configured, hub);
    URB_BUILD_SETUP_PACKET(
        &urb->transfer.setup, 0, USB_REQUEST_SET_CONFIGURATION,
        usbh_descriptor.configuration.bConfigurationValue, 0, 0);
    usbh_start_timer(TIMER_CONFIGURATION);
    hub->submit_request(urb);
}

void __stdcall usbh_add(UsbDevice *hub)
{
    ULONG index = 0;
    if (usbh_hub_count < usbh_max_hubs) {
        while (usbh_hubs[index].in_use) {
            index++;
        }
        usbh_hub_count++;
        UsbHub *state = &usbh_hubs[index];
        hub->set_extension(state);
        state->in_use = 1;
        state->removed = 0;
        state->given_up = 0;
        state->ports_connected = 0;
        state->retries = 0;
        state->urb.size = URB_OPEN_ENDPOINT_SIZE;
        state->urb.function = URB_FUNCTION_OPEN_DEFAULT_ENDPOINT;
        state->urb.complete = 0;
        // @bug memory: when no endpoint is free, the open fails untested, and
        // the read below goes through a null default_endpoint
        hub->submit_request(&state->urb);
        URB_BUILD_CONTROL_TRANSFER(&state->urb, 0, &usbh_descriptor,
                                   sizeof(usbh_descriptor), URB_DIRECTION_IN,
                                   TRUE, usbh_configuration_read, hub);
        URB_BUILD_SETUP_PACKET(&state->urb.transfer.setup, USB_DIRECTION_IN,
                               USB_REQUEST_GET_DESCRIPTOR,
                               USB_CONFIGURATION_DESCRIPTOR_TYPE << 8, 0,
                               sizeof(usbh_descriptor));
        KeInitializeDpc(&usbh_dpc, usbh_timeout, hub);
        usbh_start_timer(TIMER_CONFIGURATION);
        hub->submit_request(&state->urb);
    } else {
        hub->add_complete(USBD_STATUS_NO_MEMORY);
    }
}
