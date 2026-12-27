// USB class registration, driver callbacks and device resource requirements
#ifndef XPP_USBD_CLASS_DRIVER_H
#define XPP_USBD_CLASS_DRIVER_H
#include <xboxkrnl.h>
#include <xinput.h>

#include "xpp/ohcd/ohcd.h"

class UsbDevice;
class UsbInitContext;

// UsbClass.source: whose descriptor gives the class
#define USBD_CLASS_OF_DEVICE 0x81
#define USBD_CLASS_OF_INTERFACE 0x82

struct UsbClass {
    UCHAR source;
    UCHAR class_code;
    UCHAR subclass;
    UCHAR protocol;
};

// a class driver takes each device or interface of device_class. the subclass
// and the protocol are not compared
struct UsbClassDriver {
    UsbClass device_class;
    // called as XInitDevices begins, to add the driver's needs to context
    void(__stdcall *start)(UsbInitContext *context);

    // the USB driver calls these two at DISPATCH_LEVEL

    // a device or an interface to take or to turn away. the driver answers with
    // device->add_complete, at once or later
    void(__stdcall *add)(UsbDevice *device);
    // one that the driver took is gone. the driver answers with
    // device->remove_complete, at once or later
    void(__stdcall *remove)(UsbDevice *device);

    ULONG type_count; // the entries of types. nothing reads it
    // UsbDevice::set_type_index picks from these. an entry may be null
    XPP_DEVICE_TYPE **types;
};

// devices are counted in groups. there is room for USBD_GROUP_DEVICES devices
// of each group at once, whichever they are
#define USBD_GROUPS 3
#define USBD_GROUP_DEVICES 4

// what a class driver's devices need of the USB stack
struct UsbResources {
    UCHAR group; // 0 to USBD_GROUPS - 1
    UCHAR count; // the devices to make room for
    // the interfaces of each device that take a node of their own, or 0
    UCHAR interfaces;
    // the endpoints that each device may have open, of these three kinds
    UCHAR control_endpoints;
    UCHAR bulk_endpoints;
    UCHAR interrupt_endpoints;
    // maximum simultaneous control and bulk descriptor use across these
    // devices. each shared pool is sized for the driver with the largest
    // request
    UCHAR control_descriptors;
    UCHAR bulk_descriptors;
    UCHAR isochronous_endpoints; // for each device
    UCHAR isochronous_descriptors; // for each isochronous endpoint
};

// what the title gave XInitDevices, and the needs that the class drivers add
class UsbInitContext
{
  public:
    // sort each endpoint column independently, largest first. a row can combine
    // values from different devices. the final row is spare. only row 0 holds
    // the maximum interface count, and group 1 includes group 2 devices in that
    // maximum
    UsbResources needs[USBD_GROUPS][USBD_GROUP_DEVICES + 1];
    UCHAR pad_96[2];
    ULONG preallocation_count;
    // the title's list, or null for each type's default
    XDEVICE_PREALLOC_TYPE *preallocations;
    UCHAR node_count; // the device tree's nodes, from size_pools
    UCHAR max_interfaces; // the most of any device, from size_pools
    UCHAR pad_a2[2];
    OhcdPoolSizes pools;

    UsbInitContext(ULONG count, XDEVICE_PREALLOC_TYPE *preallocations);
    // return the count that the title gave for type, or 0 if it gave none
    ULONG get_preallocation(XPP_DEVICE_TYPE *type);
    // return whether the title gave null, which asks for each type's default
    int uses_defaults();
    // add a driver's needs. group 2 passes its devices past the fourth on to
    // group 1. a driver that counts five to seven in group 2 gets room for only
    // 2 * (count - 4) devices
    void add_resources(UsbResources *resources);
    // set node_count, max_interfaces and pools, once every need is added
    void size_pools();
};

// the table of class drivers lies between these two. an entry may be null
extern UsbClassDriver *usbd_class_drivers_begin;
extern UsbClassDriver *usbd_class_drivers_end;

extern UsbClassDriver mu_class_driver;
extern UsbClassDriver xid_class_driver;
extern UsbClassDriver xid_hid_class_driver; // for HID keyboards and mice
extern UsbClassDriver usbh_class_driver;

// whether to make room for more devices than the four ports and their slots
// hold, and to serve a hub behind another. nothing sets it
extern UCHAR xpp_many_devices;

// return the class driver that takes device_class, or null
UsbClassDriver *__stdcall usbd_find_class_driver(UsbClass device_class);

#endif
