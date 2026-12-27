// the USB stack enumerates one device at a time. each stage waits for a reset,
// a request completion, a class driver response or the tree timer
#ifndef XPP_USBD_TREE_H
#define XPP_USBD_TREE_H
#include <xboxkrnl.h>

#include "xpp/urb.h"
#include "xpp/usb.h"
#include "xpp/usbd/device.h"

// UsbDeviceTree.timer_action: what the timer does to current when it is due
#define USBD_TIMER_RESET_PORT 0
#define USBD_TIMER_CANCEL 1 // cancel the stage's request
#define USBD_TIMER_READ_DEVICE_DESCRIPTOR 2
#define USBD_TIMER_READ_CONFIGURATION 3

// UsbDeviceTree.stage records the last stage started or completed. the delayed
// bit marks a stage the timer will start. this build never reads stage
#define USBD_STAGE_DELAYED 0x80
#define USBD_STAGE_RESETTING 0x00
#define USBD_STAGE_READING_DEVICE_DESCRIPTOR 0x01
#define USBD_STAGE_DEVICE_DESCRIPTOR_ENDED 0x02
#define USBD_STAGE_CLOSING_ENDPOINT 0x03
#define USBD_STAGE_READING_CONFIGURATION 0x04
#define USBD_STAGE_CONFIGURATION_ENDED 0x05
#define USBD_STAGE_SET_CONFIGURATION_ENDED 0x06
#define USBD_STAGE_DRIVER_ANSWERED 0x07
#define USBD_STAGE_DISABLING_PORT 0x08
#define USBD_STAGE_DISABLE_ENDED 0x09
#define USBD_STAGE_GIVEN_UP 0x0a

// all host controllers share one device tree
class UsbDeviceTree
{
  public:
    UCHAR enumerating; // TRUE while current is set
    UCHAR current_removed; // TRUE once current was taken off its port
    UCHAR retries; // the tries that current has left after this one
    UCHAR stage; // a USBD_STAGE_
    Urb urb; // the request of current's stage
    KDPC dpc;
    KTIMER timer;
    UCHAR timer_action; // a USBD_TIMER_
    UCHAR first_free; // the first free node, or USBD_NO_NODE
    UCHAR node_count;
    // the most interfaces of a device that get nodes of their own. with 0, no
    // device is composite
    UCHAR max_interfaces;
    UsbDevice *waiting; // the first device waiting its turn, or null
    UsbDevice *current; // the device being enumerated, or null
    UsbDeviceDescriptor device_descriptor; // descriptor for current
    // the configuration descriptor precedes its interface and endpoint
    // descriptors. reject devices whose descriptors exceed this buffer
    union {
        UsbConfigurationDescriptor configuration;
        UCHAR configuration_bytes[0x50];
    };
    // interface descriptor in configuration_bytes offered to the class driver
    UsbInterfaceDescriptor *interface_descriptor;
    UsbDevice *nodes; // array of node_count device nodes
    ULONG busy_hubs; // hubs between usbd_busy_begin and usbd_busy_end

    // initialize the timer and free list for 1 to USBD_NO_NODE nodes.
    // allocation failure goes unchecked
    void init(ULONG count, ULONG max_interfaces);
    // clear the free node's links, type_index and extension. if the list is
    // empty, the result points past the end of nodes
    UsbDevice *allocate_node();
    void free_node(UsbDevice *node);
};

extern UsbDeviceTree usbd_device_tree;

// cancel the next request after five seconds. its completion routine must stop
// the timer
void __stdcall usbd_start_request_timer(void);
// after a successful port reset, schedule read_device_descriptor for the device
// in context in 10 ms. a reset error fails enumeration
void __stdcall usbd_reset_complete(ULONG status, void *context);
// closing endpoint 0 after address assignment schedules the configuration read
// for 2 ms later
void __stdcall usbd_enumeration_endpoint_closed(Urb *urb, void *context);
// take a USB address, or return 0 when all 127 are taken
UCHAR __fastcall usbd_allocate_address(UsbHostController *controller);
// give back an address, which must not be 0
void __fastcall usbd_free_address(UsbHostController *controller, UCHAR address);
// abort enumeration of the device in context. call enumeration_failed after
// disabling its port or immediately if the device was removed. urb is unused
void __stdcall usbd_fail_enumeration(Urb *urb, void *context);
// run the pending timer_action
void __stdcall usbd_timer_dpc(KDPC *dpc, void *context, void *argument_1,
                              void *argument_2);

#endif
