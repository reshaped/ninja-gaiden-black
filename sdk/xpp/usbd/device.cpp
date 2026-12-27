// USB device requests, descriptors, child devices and Xbox port mapping

#include <string.h>
#include <winerror.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include "xboxkrnl/console.h"
#include "xboxkrnl/memory.h"
#include "xboxkrnl/types.h"
#include "xpp/ohcd/ohcd.h"
#include "xpp/section.h"
#include "xpp/urb.h"
#include "xpp/usb.h"
#include "xpp/usbd/class_driver.h"
#include "xpp/usbd/device.h"
#include "xpp/usbd/tree.h"
#include "xpp/usbd/usbd.h"
#include "xpp/usbd/device/values.inc"

// the end of a region of PREALLOCATED_SIZE bytes, which is given out from its
// start before any of the kernel's pool
#define PREALLOCATED_END 0x80001000
#define PREALLOCATED_FILL 0xcc

ULONG usbd_preallocated_free = PREALLOCATED_SIZE;

void *__stdcall usbd_allocate(ULONG size, ULONG tag)
{
    ULONG rounded = (size + 3) & ~3;
    void *memory;
    KIRQL irql = KeRaiseIrqlToDpcLevel();
    if (usbd_preallocated_free >= rounded) {
        memory = (void *)(PREALLOCATED_END - usbd_preallocated_free);
        usbd_preallocated_free -= rounded;
        KfLowerIrql(irql);
        memset(memory, PREALLOCATED_FILL, rounded);
    } else {
        KfLowerIrql(irql);
        memory = ExAllocatePoolWithTag(size, tag);
    }
    return memory;
}

ULONG UsbDevice::cancel_request(Urb *urb)
{
    return ohcd_cancel_request(host_controller->controller, urb);
}

void *UsbDevice::get_extension()
{
    return extension;
}

void *UsbDevice::set_extension(void *extension)
{
    void *previous = this->extension;
    this->extension = extension;
    return previous;
}

UCHAR UsbDevice::get_interface_number()
{
    return interface_number;
}

void UsbDevice::set_type_index(UCHAR type_index)
{
    this->type_index = type_index;
}

// the low four bits of USBD_STATUS_HALTED carry the controller's condition
// code. 0xf maps to USBD_STATUS_CANCELED. 0x10 lies outside that field
ULONG __stdcall usbd_status_to_error(LONG status)
{
    switch (status) {
    case USBD_STATUS_SUCCESS:
        return ERROR_SUCCESS;
    case USBD_STATUS_PENDING:
        return ERROR_IO_PENDING;
    case USBD_STATUS_NO_MEMORY:
        return ERROR_OUTOFMEMORY;
    case USBD_STATUS_NO_BANDWIDTH:
        return ERROR_NO_SYSTEM_RESOURCES;
    case USBD_STATUS_CANCELED:
        return ERROR_CANCELLED;
    case USBD_STATUS_ERROR:
    case USBD_STATUS_HALTED:
    case USBD_STATUS_HALTED | 0x1:
    case USBD_STATUS_HALTED | 0x2:
    case USBD_STATUS_HALTED | 0x3:
    case USBD_STATUS_HALTED | 0x4:
    case USBD_STATUS_HALTED | 0x5:
    case USBD_STATUS_HALTED | 0x6:
    case USBD_STATUS_HALTED | 0x7:
    case USBD_STATUS_HALTED | 0x8:
    case USBD_STATUS_HALTED | 0x9:
    case USBD_STATUS_HALTED | 0xa:
    case USBD_STATUS_HALTED | 0xb:
    case USBD_STATUS_HALTED | 0xc:
    case USBD_STATUS_HALTED | 0xd:
    case USBD_STATUS_HALTED | 0xe:
    case USBD_STATUS_HALTED | 0x10:
        return ERROR_IO_DEVICE;
    default:
        return ERROR_GEN_FAILURE;
    }
}

NTSTATUS __stdcall usbd_status_to_ntstatus(LONG status)
{
    switch (status) {
    case USBD_STATUS_SUCCESS:
        return STATUS_SUCCESS;
    case USBD_STATUS_PENDING:
        return STATUS_PENDING;
    case USBD_STATUS_NO_MEMORY:
    case USBD_STATUS_NO_BANDWIDTH:
        return STATUS_INSUFFICIENT_RESOURCES;
    case USBD_STATUS_CANCELED:
        return STATUS_CANCELLED;
    case USBD_STATUS_ERROR:
    case USBD_STATUS_HALTED:
    case USBD_STATUS_HALTED | 0x1:
    case USBD_STATUS_HALTED | 0x2:
    case USBD_STATUS_HALTED | 0x3:
    case USBD_STATUS_HALTED | 0x4:
    case USBD_STATUS_HALTED | 0x5:
    case USBD_STATUS_HALTED | 0x6:
    case USBD_STATUS_HALTED | 0x7:
    case USBD_STATUS_HALTED | 0x8:
    case USBD_STATUS_HALTED | 0x9:
    case USBD_STATUS_HALTED | 0xa:
    case USBD_STATUS_HALTED | 0xb:
    case USBD_STATUS_HALTED | 0xc:
    case USBD_STATUS_HALTED | 0xd:
    case USBD_STATUS_HALTED | 0xe:
    case USBD_STATUS_HALTED | 0x10:
        return STATUS_IO_DEVICE_ERROR;
    default:
        return STATUS_UNSUCCESSFUL;
    }
}

UsbInterfaceDescriptor *UsbDevice::get_interface_descriptor()
{
    return usbd_device_tree.interface_descriptor;
}

UsbEndpointDescriptor *
UsbDevice::find_endpoint_descriptor(UCHAR type, BOOLEAN in, UCHAR index)
{
    UsbDescriptor *descriptor =
        (UsbDescriptor *)usbd_device_tree.interface_descriptor;
    UsbDescriptor *end =
        (UsbDescriptor *)(usbd_device_tree.configuration_bytes +
                          usbd_device_tree.configuration.wTotalLength);
    UsbEndpointDescriptor *found = 0;
    // the interface's endpoints come before the next interface
    do {
        if (!descriptor->bLength) {
            break;
        }
        descriptor = USB_NEXT_DESCRIPTOR(descriptor);
        if (descriptor >= end) {
            break;
        }
        UsbEndpointDescriptor *endpoint = (UsbEndpointDescriptor *)descriptor;
        if (endpoint->bDescriptorType == USB_ENDPOINT_DESCRIPTOR_TYPE &&
            (endpoint->bmAttributes & USB_ENDPOINT_TYPE_MASK) == type && type &&
            !(endpoint->bEndpointAddress & USB_ENDPOINT_IN) == !in &&
            !index--) {
            found = endpoint;
            break;
        }
    } while (descriptor->bDescriptorType != USB_INTERFACE_DESCRIPTOR_TYPE);
    return found;
}

ULONG UsbDevice::get_port()
{
    return port;
}

ULONG UsbDevice::open_default_endpoint(Urb *urb)
{
    UsbDevice *device = 0;
    if (kind == USBD_NODE_INTERFACE) {
        device = get_parent();
        if (device->default_endpoint) {
            default_endpoint = device->default_endpoint;
            urb->status = USBD_STATUS_SUCCESS;
            usbd_complete_request(urb);
            return USBD_STATUS_SUCCESS;
        }
    }
    urb->open.function_address = address;
    urb->open.endpoint_address = 0;
    urb->open.endpoint_type = USB_ENDPOINT_TYPE_CONTROL;
    urb->open.max_packet = max_packet0;
    urb->open.low_speed = (hub_port & USBD_LOW_SPEED) != 0;
    urb->open.toggles = 0;
    urb->function = URB_FUNCTION_OPEN_ENDPOINT;
    ULONG status = ohcd_submit_request(host_controller->controller, urb);
    if (USBD_SUCCESS(status)) {
        default_endpoint = urb->endpoint_handle;
        if (device) {
            device->default_endpoint = urb->endpoint_handle;
        }
    }
    urb->endpoint_handle = 0;
    return status;
}

ULONG UsbDevice::close_default_endpoint(Urb *urb)
{
    ULONG handle = default_endpoint;
    default_endpoint = 0;
    if (kind == USBD_NODE_INTERFACE) {
        for (UsbDevice *sibling = get_parent()->get_first_child(); sibling;
             sibling = sibling->get_next_sibling()) {
            if (sibling->default_endpoint == handle) {
                urb->status = USBD_STATUS_SUCCESS;
                usbd_complete_request(urb);
                return USBD_STATUS_SUCCESS;
            }
        }
        get_parent()->default_endpoint = 0;
    }
    urb->close.toggles = 0;
    urb->function = URB_FUNCTION_CLOSE_ENDPOINT;
    urb->endpoint_handle = handle;
    return ohcd_submit_request(host_controller->controller, urb);
}

UsbDevice *UsbDevice::find_child(UCHAR port)
{
    UsbDevice *child = get_first_child();
    while (child &&
           (child->hub_port & ~USBD_LOW_SPEED) != (port & ~USBD_LOW_SPEED)) {
        child = child->get_next_sibling();
    }
    return child;
}

void UsbDevice::add_child(UsbDevice *child)
{
    UCHAR index = (UCHAR)(child - usbd_device_tree.nodes);
    child->next_sibling = USBD_NO_NODE;
    child->parent = (UCHAR)(this - usbd_device_tree.nodes);
    UsbDevice *last = get_first_child();
    if (!last) {
        first_child = index;
        return;
    }
    while (last->next_sibling != USBD_NO_NODE) {
        last = last->get_next_sibling();
    }
    last->next_sibling = index;
}

BOOLEAN UsbDevice::remove_child(UsbDevice *child)
{
    UsbDevice *previous = get_first_child();
    BOOLEAN any_left = TRUE;
    if (previous == child) {
        first_child = child->next_sibling;
        if (first_child == USBD_NO_NODE) {
            any_left = FALSE;
        }
    } else {
        while (previous && previous->get_next_sibling() != child) {
            previous = previous->get_next_sibling();
        }
        if (previous) {
            previous->next_sibling = child->next_sibling;
        }
    }
    child->next_sibling = USBD_NO_NODE;
    child->parent = USBD_NO_NODE;
    return any_left;
}

#define ROOT_PORTS 4
// ports of the hub on a root port, from 0. a hub port past the last one is
// nowhere the title knows
#define BOTTOM_SLOT_HUB_PORT 2
#define LAST_KNOWN_HUB_PORT 3

void UsbDevice::set_port_from_path(UsbDevice **path, ULONG depth)
{
    port = (path[1]->hub_port & USBD_PORT_MASK) - 1;
    if (port >= ROOT_PORTS) {
        port = XPP_NO_PORT;
        return;
    }
    // the title's ports 0 to 3 are root ports 3, 4, 1 and 2
    port ^= 2;
    if (path[depth]->kind == USBD_NODE_HUB) {
        if (depth == 1) {
            return;
        }
        if (xpp_many_devices && depth == 2) {
            return;
        }
        port = XPP_NO_PORT;
        return;
    }
    if (depth > 1) {
        // @bug logic: path[2] can identify an interface of a composite device
        // on a root port. mistaking the interface number for a hub port maps
        // the third interface to a bottom slot and leaves the fifth and later
        // interfaces unmapped. the game uses no composite devices
        ULONG port_index = (path[2]->hub_port & USBD_PORT_MASK) - 1;
        if (port_index > LAST_KNOWN_HUB_PORT) {
            port = XPP_NO_PORT;
        } else if (port_index == BOTTOM_SLOT_HUB_PORT) {
            port += XPP_PORT_BOTTOM_SLOT;
        }
    }
}

ULONG UsbDevice::submit_request(Urb *urb)
{
    KEVENT event;
    BOOLEAN wait = FALSE;
    if ((urb->function & URB_FUNCTION_ASYNCHRONOUS) && !urb->complete) {
        wait = TRUE;
        KeInitializeEvent(&event, NotificationEvent, FALSE);
        urb->complete = usbd_signal_event;
        urb->context = &event;
    }
    ULONG status;
    switch (urb->function) {
    case URB_FUNCTION_OPEN_ENDPOINT:
        urb->open.function_address = address;
        urb->open.toggles = &data_toggles;
        urb->open.low_speed = (hub_port & USBD_LOW_SPEED) != 0;
        break;
    case URB_FUNCTION_OPEN_ISOCHRONOUS_ENDPOINT:
        urb->isochronous_open.function_address = address;
        break;
    case URB_FUNCTION_CONTROL_TRANSFER:
        if (!urb->endpoint_handle) {
            urb->endpoint_handle = default_endpoint;
        }
        // a new configuration puts every endpoint back to DATA0
        //
        // @bug logic: HID's SET_REPORT has the same bRequest, and clears the
        // toggles though the device keeps its own
        if (urb->transfer.setup.bRequest == USB_REQUEST_SET_CONFIGURATION) {
            data_toggles = 0;
        }
        break;
    case URB_FUNCTION_CLOSE_ENDPOINT:
        urb->close.toggles = &data_toggles;
        break;
    // @hack spelling: these two cases leave by goto. a separate switch before
    // this one could take them
    case URB_FUNCTION_OPEN_DEFAULT_ENDPOINT:
        status = open_default_endpoint(urb);
        goto submitted;
    case URB_FUNCTION_CLOSE_DEFAULT_ENDPOINT:
        status = close_default_endpoint(urb);
        goto submitted;
    }
    status = ohcd_submit_request(host_controller->controller, urb);
submitted:
    if (wait) {
        if (USBD_PENDING(status)) {
            KeWaitForSingleObject(&event, Executive, KernelMode, FALSE, 0);
            status = urb->status;
        }
        urb->complete = 0;
        urb->context = 0;
    }
    return status;
}

#define INTERNAL_HUB_ROOT_PORT 1

void UsbDevice::set_port_behind_internal_hub(UsbDevice **path, ULONG depth)
{
    if (path[1]->kind != USBD_NODE_HUB) {
        port = XPP_NO_PORT;
        return;
    }
    if ((path[1]->hub_port & USBD_PORT_MASK) != INTERNAL_HUB_ROOT_PORT) {
        port = XPP_NO_PORT;
        return;
    }
    if (depth == 1) {
        port = 0;
        return;
    }
    // @hack redundant: set_port_from_path doesn't read path[0]
    path[1] = path[0];
    set_port_from_path(path + 1, depth - 1);
}

// the longest path: the root hub, the internal hub, two hubs, a composite
// device and its interface. attach_driver turns away a hub any deeper
#define PATH_NODES 6

void UsbDevice::set_port()
{
    UsbDevice *path[PATH_NODES];
    int index = PATH_NODES - 1;
    path[index] = this;
    do {
        index--;
        path[index] = path[index + 1]->get_parent();
    } while (path[index]->kind != USBD_NODE_ROOT_HUB);
    ULONG depth = PATH_NODES - 1 - index;
    UsbDevice **from_root = path + index;
    if (XboxHardwareInfo.Flags & XBOX_HW_FLAG_INTERNAL_USB_HUB) {
        set_port_behind_internal_hub(from_root, depth);
    } else {
        set_port_from_path(from_root, depth);
    }
}
