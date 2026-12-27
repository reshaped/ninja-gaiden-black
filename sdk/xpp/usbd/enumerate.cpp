// USB enumeration starts with port reset and ends when a class driver claims
// the device. no driver in this game requests individual interfaces, so the
// composite device paths below go unused

#include <windef.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include <xinput.h>
#include "xpp/devices.h"
#include "xpp/ohcd/ohcd.h"
#include "xpp/section.h"
#include "xpp/urb.h"
#include "xpp/usb.h"
#include "xpp/usbd/class_driver.h"
#include "xpp/usbd/device.h"
#include "xpp/usbd/tree.h"
#include "xpp/usbd/usbd.h"
#include "xpp/usbh/usbh.h"

DWORD __stdcall XGetDeviceEnumerationStatus(void)
{
    DWORD status = XDEVICE_ENUMERATION_IDLE;
    KIRQL irql = KeRaiseIrqlToDpcLevel();
    if (usbd_device_tree.busy_hubs || usbd_device_tree.enumerating) {
        status = XDEVICE_ENUMERATION_BUSY;
    }
    KfLowerIrql(irql);
    return status;
}

void __stdcall usbd_root_port_connected(void *controller, UCHAR port)
{
    CONTAINING_RECORD(controller, UsbHostController, controller)
        ->root_hub->add_device(port, USBD_RETRIES);
}

void __stdcall usbd_reset_port(void)
{
    UsbDevice *device = usbd_device_tree.current;
    void *controller = device->host_controller->controller;
    if (usbd_device_tree.current_removed) {
        usbd_fail_enumeration(0, device);
        return;
    }
    usbd_device_tree.stage = USBD_STAGE_RESETTING;
    UsbDevice *hub = device->get_parent();
    if (hub->kind == USBD_NODE_ROOT_HUB) {
        ohcd_reset_root_port(controller, device->hub_port & USBD_PORT_MASK,
                             usbd_reset_complete, device);
    } else {
        usbh_port_request(hub, device->hub_port & USBD_PORT_MASK, device,
                          FALSE);
    }
}

void UsbDevice::reset_complete(ULONG status, UsbDevice *device)
{
    usbd_reset_complete(status, device);
}

void UsbDevice::remove_complete()
{
    if (type_index != USBD_NO_TYPE) {
        XPP_DEVICE_TYPE *type = driver->types[type_index];
        if (type) {
            xpp_set_device_connected(type, port, FALSE);
        }
    }
    if (kind == USBD_NODE_INTERFACE) {
        UsbDevice *device = get_parent();
        if (!device->remove_child(this)) {
            usbd_free_address(device->host_controller, device->address);
            usbd_device_tree.free_node(device);
        }
    } else if (address) {
        usbd_free_address(host_controller, address);
    }
    usbd_device_tree.free_node(this);
}

// a node that no driver took is freed at once
void __stdcall usbd_remove_device(UsbDevice *device)
{
    if (device->kind == USBD_NODE_COMPOSITE) {
        UsbDevice *child = device->get_first_child();
        while (child) {
            UsbDevice *next = child->get_next_sibling();
            // @bug memory: before a driver claims this child, its node may
            // still point to the previous device's driver. that driver then
            // gets a removal call for a device it never claimed
            if (child->driver) {
                child->driver->remove(child);
            } else {
                child->remove_complete();
            }
            child = next;
        }
    } else if (device->driver) {
        device->driver->remove(device);
    } else {
        device->remove_complete();
    }
}

// finish enumerating the device in context and start the next one. handle any
// pending removal now. this also runs when endpoint 0 closes and ignores urb
void __stdcall usbd_enumerate_next(Urb *urb, void *context)
{
    if (usbd_device_tree.current_removed) {
        usbd_remove_device((UsbDevice *)context);
    }
    usbd_device_tree.current_removed = FALSE;
    if (!usbd_device_tree.waiting) {
        usbd_device_tree.current = 0;
        usbd_device_tree.enumerating = FALSE;
        return;
    }
    usbd_device_tree.current = usbd_device_tree.waiting;
    usbd_device_tree.waiting = usbd_device_tree.current->next_waiting;
    usbd_device_tree.retries = usbd_device_tree.current->retries;
    usbd_device_tree.stage = USBD_STAGE_DELAYED | USBD_STAGE_RESETTING;
    usbd_device_tree.current->kind = USBD_NODE_ENUMERATING;
    usbd_device_tree.current->next_waiting = 0;
    usbd_device_tree.current->address = 0;
    LARGE_INTEGER now;
    KeQuerySystemTime(&now);
    if (now.QuadPart > usbd_device_tree.current->start_time.QuadPart) {
        usbd_reset_port();
    } else {
        usbd_device_tree.timer_action = USBD_TIMER_RESET_PORT;
        KeSetTimer(&usbd_device_tree.timer,
                   usbd_device_tree.current->start_time, &usbd_device_tree.dpc);
    }
}

void UsbDevice::remove_device(UCHAR port)
{
    UsbDevice *child = find_child(port);
    if (!child) {
        return;
    }
    remove_child(child);
    if (child->kind == USBD_NODE_WAITING) {
        if (usbd_device_tree.waiting == child) {
            usbd_device_tree.waiting = child->next_waiting;
        } else {
            UsbDevice *previous = usbd_device_tree.waiting;
            while (child != previous->next_waiting) {
                previous = previous->next_waiting;
            }
            previous->next_waiting = child->next_waiting;
        }
        child->next_waiting = 0;
        usbd_device_tree.free_node(child);
    } else if (usbd_device_tree.enumerating &&
               usbd_device_tree.current == child) {
        usbd_device_tree.current_removed = TRUE;
    } else {
        usbd_remove_device(child);
    }
}

void UsbDevice::reenumerate()
{
    UsbDevice *device = kind == USBD_NODE_INTERFACE ? get_parent() : this;
    UsbDevice *hub = device->get_parent();
    if (hub) {
        UCHAR port = device->hub_port & USBD_PORT_MASK;
        hub->remove_device(port);
        hub->add_device(port, USBD_RETRIES);
    }
}

void UsbDevice::enumeration_failed()
{
    UCHAR retries = 0;
    UCHAR port = 0;
    UsbDevice *hub = 0;
    usbd_device_tree.stage = USBD_STAGE_GIVEN_UP;
    if (!usbd_device_tree.current_removed) {
        hub = get_parent();
        hub->remove_child(this);
        if (usbd_device_tree.retries) {
            retries = usbd_device_tree.retries;
            port = hub_port & USBD_PORT_MASK;
        }
    }
    if (address) {
        usbd_free_address(host_controller, address);
    }
    usbd_device_tree.free_node(this);
    if (retries) {
        hub->add_device(port, retries - 1);
    }
    usbd_device_tree.current_removed = FALSE;
    usbd_enumerate_next(0, this);
}

void __stdcall usbd_root_port_removed(void *controller, UCHAR port)
{
    CONTAINING_RECORD(controller, UsbHostController, controller)
        ->root_hub->remove_device(port);
}

void UsbDevice::disable_complete(ULONG status, UsbDevice *device)
{
    usbd_device_tree.stage = USBD_STAGE_DISABLE_ENDED;
    // if disabling the port failed, the device may still answer at its address.
    // clearing device->address prevents enumeration_failed from returning that
    // address to the pool
    if (USBD_ERROR(status) && !usbd_device_tree.current_removed) {
        device->address = 0;
    }
    if (usbd_device_tree.current_removed) {
        usbd_device_tree.retries = 0;
    }
    device->enumeration_failed();
}

void __stdcall usbd_fail_enumeration(Urb *urb, void *context)
{
    UsbDevice *device = (UsbDevice *)context;
    usbd_device_tree.stage = USBD_STAGE_DISABLING_PORT;
    if (!usbd_device_tree.current_removed) {
        UsbDevice *hub = device->get_parent();
        if (hub->kind == USBD_NODE_ROOT_HUB) {
            ohcd_disable_root_port(device->host_controller->controller,
                                   device->hub_port & USBD_PORT_MASK);
            device->disable_complete(USBD_STATUS_SUCCESS, device);
        } else {
            usbh_port_request(hub, device->hub_port & USBD_PORT_MASK, device,
                              TRUE);
        }
    } else {
        usbd_device_tree.retries = 0;
        device->enumeration_failed();
    }
}

// the routine of USB_REQUEST_SET_ADDRESS. a stage that fails with endpoint 0
// open ends here too, with the failure in urb->status
void __stdcall usbd_close_enumeration_endpoint(Urb *urb, void *context)
{
    UsbDevice *device = (UsbDevice *)context;
    KeCancelTimer(&usbd_device_tree.timer);
    usbd_device_tree.stage = USBD_STAGE_CLOSING_ENDPOINT;
    if (USBD_SUCCESS(urb->status) && !usbd_device_tree.current_removed) {
        usbd_device_tree.urb.complete = usbd_enumeration_endpoint_closed;
    } else {
        usbd_device_tree.urb.complete = usbd_fail_enumeration;
    }
    usbd_device_tree.urb.size = URB_CLOSE_ENDPOINT_SIZE;
    usbd_device_tree.urb.function = URB_FUNCTION_CLOSE_ENDPOINT;
    ohcd_submit_request(device->host_controller->controller,
                        &usbd_device_tree.urb);
    device->default_endpoint = 0;
}

// offer a node to the class driver for usbd_device_tree.interface_descriptor
static __forceinline void usbd_attach_interface(UsbDevice *interface_node)
{
    interface_node->interface_number =
        usbd_device_tree.interface_descriptor->bInterfaceNumber;
    UsbClass interface_class;
    interface_class.source = USBD_CLASS_OF_INTERFACE;
    interface_class.class_code =
        usbd_device_tree.interface_descriptor->bInterfaceClass;
    interface_class.subclass =
        usbd_device_tree.interface_descriptor->bInterfaceSubClass;
    interface_class.protocol =
        usbd_device_tree.interface_descriptor->bInterfaceProtocol;
    interface_node->attach_driver(interface_class);
}

void UsbDevice::add_complete(ULONG status)
{
    BOOL retry = TRUE;
    usbd_device_tree.stage = USBD_STAGE_DRIVER_ANSWERED;
    if (USBD_ERROR(status)) {
        if (status == USBD_STATUS_UNSUPPORTED_DEVICE) {
            retry = FALSE;
        }
        driver = 0;
    } else if (type_index != USBD_NO_TYPE) {
        XPP_DEVICE_TYPE *type = driver->types[type_index];
        if (type) {
            xpp_set_device_connected(type, port, TRUE);
        }
    }
    // devices and hubs reach the driver before endpoint 0 reopens, so there is
    // nothing to close
    if (kind == USBD_NODE_DEVICE || kind == USBD_NODE_HUB) {
        if (USBD_ERROR(status)) {
            if (!retry) {
                usbd_device_tree.retries = 0;
            }
            usbd_fail_enumeration(0, this);
        } else {
            usbd_enumerate_next(0, this);
        }
        return;
    }
    UsbDevice *device = this;
    ULONG handle = default_endpoint;
    default_endpoint = 0;
    UrbComplete complete = usbd_enumerate_next;
    if (kind == USBD_NODE_INTERFACE) {
        UsbDevice *next = get_next_sibling();
        device = get_parent();
        if (!usbd_device_tree.current_removed) {
            if (!driver) {
                device->remove_child(this);
                usbd_device_tree.free_node(this);
                if (!device->get_first_child()) {
                    usbd_device_tree.retries = 0;
                    // @bug memory: endpoint 0, whose handle is only in handle,
                    // is never closed
                    usbd_fail_enumeration(0, device);
                    return;
                }
            }
            if (next) {
                UsbDescriptor *descriptor =
                    (UsbDescriptor *)usbd_device_tree.interface_descriptor;
                // @bug logic: an alternate setting of the interface just
                // offered is taken for the next interface
                //
                // @bug logic: a descriptor whose length is 0 holds the walk
                // forever
                //
                // @bug memory: the walk doesn't stop at the configuration's
                // end
                do {
                    descriptor = USB_NEXT_DESCRIPTOR(descriptor);
                } while (descriptor->bDescriptorType !=
                         USB_INTERFACE_DESCRIPTOR_TYPE);
                usbd_device_tree.interface_descriptor =
                    (UsbInterfaceDescriptor *)descriptor;
                usbd_attach_interface(next);
                return;
            }
        }
    } else if (USBD_ERROR(status)) {
        if (!retry) {
            usbd_device_tree.retries = 0;
        }
        complete = usbd_fail_enumeration;
    }
    usbd_device_tree.urb.complete = complete;
    usbd_device_tree.urb.endpoint_handle = handle;
    usbd_device_tree.urb.size = URB_CLOSE_ENDPOINT_SIZE;
    usbd_device_tree.urb.function = URB_FUNCTION_CLOSE_ENDPOINT;
    usbd_device_tree.urb.context = device;
    ohcd_submit_request(device->host_controller->controller,
                        &usbd_device_tree.urb);
}

void UsbDevice::attach_driver(UsbClass device_class)
{
    set_port();
    if (port == XPP_NO_PORT) {
        add_complete(USBD_STATUS_UNSUPPORTED_DEVICE);
        return;
    }
    driver = usbd_find_class_driver(device_class);
    if (driver) {
        driver->add(this);
    } else {
        add_complete(USBD_STATUS_UNSUPPORTED_DEVICE);
    }
}

#define LARGEST_MAX_PACKET0 0x40
// the bLength of a whole device descriptor, and a shorter one also accepted
#define DEVICE_DESCRIPTOR_LENGTH 0x12
#define SHORT_DEVICE_DESCRIPTOR_LENGTH 8

// the routine of the descriptor's read, which gives the device its address
void __stdcall usbd_device_descriptor_complete(Urb *urb, void *context)
{
    UsbDeviceDescriptor *descriptor = &usbd_device_tree.device_descriptor;
    KeCancelTimer(&usbd_device_tree.timer);
    usbd_device_tree.stage = USBD_STAGE_DEVICE_DESCRIPTOR_ENDED;
    if (USBD_SUCCESS(urb->status) && !usbd_device_tree.current_removed) {
        if (urb->transfer.length >=
                sizeof(usbd_device_tree.device_descriptor) &&
            descriptor->bMaxPacketSize0 <= LARGEST_MAX_PACKET0 &&
            descriptor->bDescriptorType == USB_DEVICE_DESCRIPTOR_TYPE &&
            (descriptor->bLength == SHORT_DEVICE_DESCRIPTOR_LENGTH ||
             descriptor->bLength == DEVICE_DESCRIPTOR_LENGTH)) {
            UsbDevice *device = (UsbDevice *)context;
            device->max_packet0 = descriptor->bMaxPacketSize0;
            // @bug logic: with no address left this is 0, where every device
            // just reset answers
            device->address = usbd_allocate_address(device->host_controller);
            usbd_device_tree.urb.complete = usbd_close_enumeration_endpoint;
            usbd_device_tree.urb.transfer.buffer = 0;
            usbd_device_tree.urb.transfer.length = 0;
            URB_BUILD_SETUP_PACKET(&usbd_device_tree.urb.transfer.setup, 0,
                                   USB_REQUEST_SET_ADDRESS, device->address, 0,
                                   0);
            usbd_start_request_timer();
            ohcd_submit_request(device->host_controller->controller,
                                &usbd_device_tree.urb);
            return;
        }
        urb->status = USBD_STATUS_REQUEST_FAILED;
    }
    usbd_close_enumeration_endpoint(urb, context);
}

// completion routine for USB_REQUEST_SET_CONFIGURATION. it offers the device to
// the class driver of its first interface
//
// @hack type: device is a UsbDevice *, though it can have the context type of
// UrbComplete
void __stdcall usbd_set_configuration_complete(Urb *urb, UsbDevice *device)
{
    KeCancelTimer(&usbd_device_tree.timer);
    usbd_device_tree.stage = USBD_STAGE_SET_CONFIGURATION_ENDED;
    if (USBD_ERROR(urb->status) || usbd_device_tree.current_removed) {
        usbd_close_enumeration_endpoint(urb, device);
        return;
    }
    device->data_toggles = 0;
    UsbDescriptor *descriptor =
        (UsbDescriptor *)&usbd_device_tree.configuration;
    do {
        descriptor = USB_NEXT_DESCRIPTOR(descriptor);
        if ((UCHAR *)descriptor >=
                usbd_device_tree.configuration_bytes +
                    sizeof(usbd_device_tree.configuration_bytes) ||
            !descriptor->bLength) {
            usbd_device_tree.retries = 0;
            urb->status = USBD_STATUS_UNSUPPORTED_DEVICE;
            usbd_close_enumeration_endpoint(urb, device);
            return;
        }
    } while (descriptor->bDescriptorType != USB_INTERFACE_DESCRIPTOR_TYPE);
    usbd_device_tree.interface_descriptor =
        (UsbInterfaceDescriptor *)descriptor;
    // @bug memory: a bNumInterfaces of 0 makes a composite device with no
    // child, and the null from get_first_child is then written through
    if (usbd_device_tree.configuration.bNumInterfaces != 1 &&
        usbd_device_tree.max_interfaces) {
        device->kind = USBD_NODE_COMPOSITE;
        // @hack redundant: first_child, which allocate_node has set
        device->first_child = USBD_NO_NODE;
        for (ULONG index = 0;
             index < usbd_device_tree.configuration.bNumInterfaces &&
             usbd_device_tree.max_interfaces > index;
             index++) {
            UsbDevice *child = usbd_device_tree.allocate_node();
            // @hack redundant: a null test. allocate_node never returns null
            if (!child) {
                break;
            }
            child->kind = USBD_NODE_INTERFACE;
            child->hub_port = (device->hub_port & USBD_LOW_SPEED) | (index + 1);
            child->address = device->address;
            child->default_endpoint = device->default_endpoint;
            child->host_controller = device->host_controller;
            child->max_packet0 = device->max_packet0;
            child->data_toggles = device->data_toggles;
            device->add_child(child);
        }
        device->default_endpoint = 0;
        device = device->get_first_child();
    } else {
        device->kind = USBD_NODE_SINGLE;
    }
    usbd_attach_interface(device);
}

// use the USB minimum packet size for endpoint 0 until bMaxPacketSize0 is known
#define LEAST_MAX_PACKET0 8

void UsbDevice::read_device_descriptor()
{
    void *controller = host_controller->controller;
    usbd_device_tree.stage = USBD_STAGE_READING_DEVICE_DESCRIPTOR;
    if (usbd_device_tree.current_removed) {
        usbd_fail_enumeration(0, this);
        return;
    }
    data_toggles = 0;
    usbd_device_tree.urb.size = URB_OPEN_ENDPOINT_SIZE;
    usbd_device_tree.urb.function = URB_FUNCTION_OPEN_ENDPOINT;
    usbd_device_tree.urb.complete = 0;
    usbd_device_tree.urb.open.endpoint_address = 0;
    usbd_device_tree.urb.open.endpoint_type = USB_ENDPOINT_TYPE_CONTROL;
    usbd_device_tree.urb.open.interval = 0;
    usbd_device_tree.urb.open.max_packet = LEAST_MAX_PACKET0;
    usbd_device_tree.urb.open.low_speed = (hub_port & USBD_LOW_SPEED) != 0;
    usbd_device_tree.urb.open.function_address = 0;
    // @bug memory: when no endpoint is free, the open fails untested.
    // endpoint_handle is then 0, or the endpoint that the tree last closed,
    // which another device may now have
    ohcd_submit_request(controller, &usbd_device_tree.urb);
    default_endpoint = usbd_device_tree.urb.endpoint_handle;
    URB_BUILD_CONTROL_TRANSFER(&usbd_device_tree.urb, default_endpoint,
                               &usbd_device_tree.device_descriptor,
                               sizeof(usbd_device_tree.device_descriptor),
                               URB_DIRECTION_IN, FALSE,
                               usbd_device_descriptor_complete, this);
    URB_BUILD_SETUP_PACKET(&usbd_device_tree.urb.transfer.setup,
                           USB_DIRECTION_IN, USB_REQUEST_GET_DESCRIPTOR,
                           USB_DEVICE_DESCRIPTOR_TYPE << 8, 0,
                           sizeof(usbd_device_tree.device_descriptor));
    usbd_start_request_timer();
    ohcd_submit_request(controller, &usbd_device_tree.urb);
}

// select the configuration after reading and checking its descriptor
void __stdcall usbd_configuration_descriptor_complete(Urb *urb, void *context)
{
    KeCancelTimer(&usbd_device_tree.timer);
    usbd_device_tree.stage = USBD_STAGE_CONFIGURATION_ENDED;
    if (USBD_ERROR(urb->status) || usbd_device_tree.current_removed) {
        usbd_close_enumeration_endpoint(urb, context);
        return;
    }
    if (usbd_device_tree.configuration.wTotalLength >
        sizeof(usbd_device_tree.configuration_bytes)) {
        usbd_device_tree.retries = 0;
        urb->status = USBD_STATUS_UNSUPPORTED_DEVICE;
        usbd_close_enumeration_endpoint(urb, context);
        return;
    }
    if (usbd_device_tree.configuration.wTotalLength != urb->transfer.length) {
        urb->status = USBD_STATUS_ERROR;
        usbd_close_enumeration_endpoint(urb, context);
        return;
    }
    usbd_device_tree.urb.complete =
        (UrbComplete)usbd_set_configuration_complete;
    usbd_device_tree.urb.transfer.buffer = 0;
    usbd_device_tree.urb.transfer.length = 0;
    URB_BUILD_SETUP_PACKET(
        &usbd_device_tree.urb.transfer.setup, 0, USB_REQUEST_SET_CONFIGURATION,
        usbd_device_tree.configuration.bConfigurationValue, 0, 0);
    usbd_start_request_timer();
    ohcd_submit_request(((UsbDevice *)context)->host_controller->controller,
                        &usbd_device_tree.urb);
}

// read the configuration of a device just given its address. a device with a
// class of its own is offered to that class's driver instead. urb is not
// read
void __fastcall usbd_read_configuration(Urb *urb, UsbDevice *device)
{
    UsbDeviceDescriptor *descriptor = &usbd_device_tree.device_descriptor;
    usbd_device_tree.stage = USBD_STAGE_READING_CONFIGURATION;
    if (usbd_device_tree.current_removed) {
        usbd_fail_enumeration(0, device);
        return;
    }
    if (descriptor->bDeviceClass) {
        device->kind = descriptor->bDeviceClass == USB_CLASS_HUB
                           ? USBD_NODE_HUB
                           : USBD_NODE_DEVICE;
        UsbClass device_class;
        device_class.source = USBD_CLASS_OF_DEVICE;
        device_class.class_code = descriptor->bDeviceClass;
        device_class.subclass = descriptor->bDeviceSubClass;
        device_class.protocol = descriptor->bDeviceProtocol;
        device->attach_driver(device_class);
        return;
    }
    usbd_device_tree.urb.size = URB_OPEN_ENDPOINT_SIZE;
    usbd_device_tree.urb.function = URB_FUNCTION_OPEN_ENDPOINT;
    usbd_device_tree.urb.complete = 0;
    usbd_device_tree.urb.open.endpoint_address = 0;
    usbd_device_tree.urb.open.endpoint_type = USB_ENDPOINT_TYPE_CONTROL;
    usbd_device_tree.urb.open.interval = 0;
    usbd_device_tree.urb.open.max_packet = descriptor->bMaxPacketSize0;
    usbd_device_tree.urb.open.low_speed =
        (device->hub_port & USBD_LOW_SPEED) != 0;
    usbd_device_tree.urb.open.function_address = device->address;
    // @bug memory: when no endpoint is free, the open fails untested, as
    // read_device_descriptor's does
    ohcd_submit_request(device->host_controller->controller,
                        &usbd_device_tree.urb);
    device->default_endpoint = usbd_device_tree.urb.endpoint_handle;
    URB_BUILD_CONTROL_TRANSFER(&usbd_device_tree.urb, device->default_endpoint,
                               usbd_device_tree.configuration_bytes,
                               sizeof(usbd_device_tree.configuration_bytes),
                               URB_DIRECTION_IN, TRUE,
                               usbd_configuration_descriptor_complete, device);
    URB_BUILD_SETUP_PACKET(&usbd_device_tree.urb.transfer.setup,
                           USB_DIRECTION_IN, USB_REQUEST_GET_DESCRIPTOR,
                           USB_CONFIGURATION_DESCRIPTOR_TYPE << 8, 0,
                           sizeof(usbd_device_tree.configuration_bytes));
    usbd_start_request_timer();
    ohcd_submit_request(device->host_controller->controller,
                        &usbd_device_tree.urb);
}

void __stdcall usbd_timer_dpc(KDPC *dpc, void *context, void *argument_1,
                              void *argument_2)
{
    switch (usbd_device_tree.timer_action) {
    case USBD_TIMER_RESET_PORT:
        usbd_reset_port();
        break;
    case USBD_TIMER_CANCEL:
        ohcd_cancel_request(
            usbd_device_tree.current->host_controller->controller,
            &usbd_device_tree.urb);
        break;
    case USBD_TIMER_READ_DEVICE_DESCRIPTOR:
        usbd_device_tree.current->read_device_descriptor();
        break;
    case USBD_TIMER_READ_CONFIGURATION:
        usbd_read_configuration(&usbd_device_tree.urb,
                                usbd_device_tree.current);
        break;
    }
}
