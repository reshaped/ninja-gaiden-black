// class drivers use a node in the USB device tree to reach the host controller
#ifndef XPP_USBD_DEVICE_H
#define XPP_USBD_DEVICE_H
#include <stddef.h>
#include <xboxkrnl.h>

#include "xpp/urb.h"
#include "xpp/usb.h"
#include "xpp/usbd/class_driver.h"

class UsbHostController;

#define USBD_POOL_TAG 'DBSU' // for the USB driver's own allocations

// return size bytes, which are not cleared and can't be freed, or null when
// there is no memory. tag is their pool tag, if the kernel's pool gives them
void *__stdcall usbd_allocate(ULONG size, ULONG tag);

// UsbDevice.kind
#define USBD_NODE_ROOT_HUB 0x00
#define USBD_NODE_HUB 0x01 // a device of USB_CLASS_HUB
#define USBD_NODE_DEVICE 0x02 // a device with its own class, not a hub
// a device with no class, given whole to its first interface's class driver
#define USBD_NODE_SINGLE 0x03
// a device whose interfaces are its children. it has no class driver itself
#define USBD_NODE_COMPOSITE 0x04
#define USBD_NODE_INTERFACE 0x05 // one of a composite device's
#define USBD_NODE_ENUMERATING 0xfd
#define USBD_NODE_WAITING 0xfe // waiting its turn to be enumerated
#define USBD_NODE_FREE 0xff

#define USBD_NO_NODE 0x80 // the index of no node
// hub_port's bits
#define USBD_LOW_SPEED 0x80
#define USBD_PORT_MASK 0x7f
#define USBD_NO_TYPE 0xff // type_index, for a node that has no device type
#define USBD_RETRIES 5 // the tries a device gets after its first

// UsbDevice.port is one of the title's four ports, from 0, plus
// XPP_PORT_BOTTOM_SLOT for a bottom slot. it is XPP_NO_PORT for a device that
// is nowhere the title knows, and no class driver is given one
#define XPP_PORT_BOTTOM_SLOT 0x10
#define XPP_NO_PORT 0x20

// a device, or one interface of a composite device. nodes link to each other by
// index. a free node's parent is the next free one
class UsbDevice
{
  public:
    UCHAR kind; // a USBD_NODE_
    UCHAR parent;
    union {
        UCHAR first_child;
        // bInterfaceNumber, in a USBD_NODE_SINGLE or USBD_NODE_INTERFACE
        UCHAR interface_number;
    };
    UCHAR next_sibling;
    // a device's port on its hub, or an interface's place in its device, each
    // from 1, with USBD_LOW_SPEED for a low-speed device
    UCHAR hub_port;
    union {
        UCHAR address; // the device's USB address, or 0
        // the tries left after the next, in a USBD_NODE_WAITING
        UCHAR retries;
    };
    UCHAR max_packet0; // endpoint 0's largest packet, in bytes
    UCHAR type_index; // in its class driver's types, or USBD_NO_TYPE
    ULONG default_endpoint; // endpoint 0's handle, or 0 while it is closed
    UsbHostController *host_controller;
    union {
        UsbDevice *next_waiting; // the next USBD_NODE_WAITING
        // the class driver it was given to, or null. an interface's node holds
        // a stale one until attach_driver
        UsbClassDriver *driver;
    };
    LONG port;
    union {
        // the system time from which a USBD_NODE_WAITING may be enumerated
        LARGE_INTEGER start_time;
        struct {
            // the data toggles of its closed endpoints. urb.h gives the bits,
            // at URB_TOGGLES_IN_SHIFT
            ULONG data_toggles;
            void *extension; // undefined until set_extension
        };
    };

    UsbDevice();
    static void *operator new[](size_t size)
    {
        return usbd_allocate(size, USBD_POOL_TAG);
    }

    // for class drivers

    // send a request to the device, under ohcd_submit_request's contract.
    // urb.h says which fields the node sets. a request with
    // URB_FUNCTION_ASYNCHRONOUS and no routine is waited for, so send it below
    // DISPATCH_LEVEL. by a shipped bug, HID's SET_REPORT clears data_toggles,
    // so an endpoint closed earlier can reopen out of step with the device
    ULONG submit_request(Urb *urb);
    // cancel a transfer, under ohcd_cancel_request's contract
    ULONG cancel_request(Urb *urb);
    // the class driver's own state for the node. set_extension returns the
    // extension it replaces
    void *get_extension();
    void *set_extension(void *extension);
    // these three are for a node given for its interface's class. the
    // descriptors last until the driver answers with add_complete
    UCHAR get_interface_number();
    UsbInterfaceDescriptor *get_interface_descriptor();
    // return the interface's index'th endpoint, from 0, of those of type and
    // direction, or null. type is a USB_ENDPOINT_TYPE_ but not the control one,
    // and in is TRUE for an IN endpoint
    UsbEndpointDescriptor *find_endpoint_descriptor(UCHAR type, BOOLEAN in,
                                                    UCHAR index);
    ULONG get_port();
    // give the node one of its class driver's types, before add_complete. the
    // title then finds the device under that type
    void set_type_index(UCHAR type_index);

    // call these three at DISPATCH_LEVEL

    // answer the driver's add, with a success to take the node or a failure to
    // turn it away. a node turned away must not be used again. a device turned
    // away is retried, unless status is USBD_STATUS_UNSUPPORTED_DEVICE. if a
    // node just taken is gone already, the driver's remove may run before this
    // returns
    void add_complete(ULONG status);
    // answer the driver's remove, once done with the node. this frees it
    void remove_complete();
    // have the node's device removed and enumerated again, as if it had been
    // taken out and put back. the driver's remove may run before this returns.
    // it does nothing once the device is removed
    void reenumerate();

    // for the hub driver, on a hub's node. call them at DISPATCH_LEVEL

    // a device was connected to the hub's port. it is enumerated in its turn,
    // and tried again up to retries times if that fails
    void add_device(UCHAR port, UCHAR retries);
    // the device on the hub's port, if there is one, was removed
    void remove_device(UCHAR port);
    // the reset or the disable that usbh_port_request began for device has
    // ended. a reset's status is USBD_STATUS_SUCCESS, USBD_STATUS_LOW_SPEED or
    // a failure
    void reset_complete(ULONG status, UsbDevice *device);
    void disable_complete(ULONG status, UsbDevice *device);

    // for the USB driver itself

    // these return null for none
    UsbDevice *get_parent();
    UsbDevice *get_first_child();
    UsbDevice *get_next_sibling();
    UsbDevice *find_child(UCHAR port); // on a hub's port
    void add_child(UsbDevice *child); // after its other children
    // child must belong to this node. return TRUE if any children remain
    BOOLEAN remove_child(UsbDevice *child);
    // the interfaces share a default endpoint. the first open saves the handle
    // in default_endpoint and leaves urb without a handle. the last close
    // releases the endpoint
    ULONG open_default_endpoint(Urb *urb);
    ULONG close_default_endpoint(Urb *urb);
    // set port, and hand the node to the class driver for device_class. without
    // a port or a driver, it is turned away as unsupported
    void attach_driver(UsbClass device_class);
    // start to read usbd_device_tree.device_descriptor from the device at
    // address 0, where a reset leaves it
    void read_device_descriptor();
    // free the node, whose enumeration failed, and go on to the next device
    // waiting. unless the device is gone or out of retries, add it again
    void enumeration_failed();
    // set port by the node's place behind its root hub
    void set_port();
    // set port by path, from path[0], the root hub, to path[depth], the node
    void set_port_from_path(UsbDevice **path, ULONG depth);
    // the same on a console with XBOX_HW_FLAG_INTERNAL_USB_HUB, whose ports are
    // those of a hub on root port 1. it changes path
    void set_port_behind_internal_hub(UsbDevice **path, ULONG depth);
};

// a host controller. the host controller driver's own state begins at
// controller, and runs on past the end of the class
class UsbHostController
{
  public:
    ULONG number; // from 1
    UsbDevice *root_hub;
    ULONG addresses[4]; // the USB addresses taken, from bit 0 for address 1
    UCHAR controller[1]; // that state, which ohcd/ohcd.h calls extension
};

// return a request's status as a Win32 error, or as a kernel status
ULONG __stdcall usbd_status_to_error(LONG status);
NTSTATUS __stdcall usbd_status_to_ntstatus(LONG status);
// the routine of a request that is waited for. context is the KEVENT it sets
void __stdcall usbd_signal_event(Urb *urb, void *context);

// hold XGetDeviceEnumerationStatus at XDEVICE_ENUMERATION_BUSY, until each
// usbd_busy_begin has had its usbd_busy_end. call these at DISPATCH_LEVEL
void __stdcall usbd_busy_begin(void);
void __stdcall usbd_busy_end(void);

#endif
