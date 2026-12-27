// USB device nodes, enumeration timeouts and bus addresses

#include <winnt.h>
#include <xboxkrnl.h>
#include "xpp/section.h"
#include "xpp/usbd/device.h"
#include "xpp/usbd/tree.h"

#define ADDRESS_LIMIT 0x80 // USB addresses are below this
#define ADDRESS_WORD_BITS 32

UsbDeviceTree usbd_device_tree;

void UsbDeviceTree::init(ULONG count, ULONG max_interfaces)
{
    node_count = count;
    enumerating = FALSE;
    first_free = 0;
    waiting = 0;
    current = 0;
    // @bug memory: a null here is not tested for, and is written through
    nodes = new UsbDevice[node_count];
    this->max_interfaces = max_interfaces;
    // the last node keeps the constructor's USBD_NO_NODE, and ends the list
    for (char index = 0; index < node_count - 1; index++) {
        nodes[index].parent = index + 1;
    }
    KeInitializeDpc(&dpc, usbd_timer_dpc, 0);
    KeInitializeTimerEx(&timer, NotificationTimer);
}

UsbDevice::UsbDevice()
{
    kind = USBD_NODE_FREE;
    parent = USBD_NO_NODE;
    first_child = USBD_NO_NODE;
    next_sibling = USBD_NO_NODE;
}

UsbDevice *UsbDeviceTree::allocate_node()
{
    // @bug memory: first_free is not tested for USBD_NO_NODE. with every node
    // taken, this takes nodes[USBD_NO_NODE], which lies past the end. the bytes
    // there give the next first_free
    UCHAR index = first_free;
    first_free = nodes[index].parent;
    nodes[index].parent = USBD_NO_NODE;
    nodes[index].first_child = USBD_NO_NODE;
    nodes[index].next_sibling = USBD_NO_NODE;
    nodes[index].extension = 0;
    nodes[index].type_index = USBD_NO_TYPE;
    return &nodes[index];
}

void UsbDeviceTree::free_node(UsbDevice *node)
{
    UCHAR index = (UCHAR)(node - nodes);
    nodes[index].kind = USBD_NODE_FREE;
    nodes[index].parent = first_free;
    first_free = index;
}

UsbDevice *UsbDevice::get_parent()
{
    if (parent != USBD_NO_NODE) {
        return &usbd_device_tree.nodes[parent];
    }
    return 0;
}

UsbDevice *UsbDevice::get_first_child()
{
    if (first_child != USBD_NO_NODE) {
        return &usbd_device_tree.nodes[first_child];
    }
    return 0;
}

UsbDevice *UsbDevice::get_next_sibling()
{
    if (next_sibling != USBD_NO_NODE) {
        return &usbd_device_tree.nodes[next_sibling];
    }
    return 0;
}

// these are in milliseconds
#define CONNECT_WAIT 100 // before a new device's port is reset
#define REQUEST_TIMEOUT 5000
#define RESET_WAIT 10 // after a port's reset
#define ADDRESS_WAIT 2 // after USB_REQUEST_SET_ADDRESS

void UsbDevice::add_device(UCHAR port, UCHAR retries)
{
    UsbDevice *device = usbd_device_tree.allocate_node();
    // @hack redundant: a test for null, which allocate_node never returns
    if (!device) {
        return;
    }
    device->kind = USBD_NODE_WAITING;
    device->hub_port = port;
    device->next_waiting = 0;
    device->host_controller = host_controller;
    add_child(device);
    if (usbd_device_tree.enumerating) {
        device->retries = retries;
        KeQuerySystemTime(&device->start_time);
        device->start_time.QuadPart +=
            CONNECT_WAIT * TIME_UNITS_PER_MILLISECOND;
        // @hack redundant: next_waiting, which is null already
        device->next_waiting = 0;
        if (!usbd_device_tree.waiting) {
            usbd_device_tree.waiting = device;
        } else {
            UsbDevice *last = usbd_device_tree.waiting;
            while (last->next_waiting) {
                last = last->next_waiting;
            }
            last->next_waiting = device;
        }
    } else {
        device->kind = USBD_NODE_ENUMERATING;
        usbd_device_tree.retries = retries;
        usbd_device_tree.enumerating = TRUE;
        usbd_device_tree.current_removed = FALSE;
        usbd_device_tree.current = device;
        usbd_device_tree.stage = USBD_STAGE_DELAYED | USBD_STAGE_RESETTING;
        device->address = 0;
        usbd_device_tree.timer_action = USBD_TIMER_RESET_PORT;
        LARGE_INTEGER wait;
        wait.QuadPart = MS_FROM_NOW(CONNECT_WAIT);
        KeSetTimer(&usbd_device_tree.timer, wait, &usbd_device_tree.dpc);
    }
}

void __stdcall usbd_start_request_timer(void)
{
    usbd_device_tree.timer_action = USBD_TIMER_CANCEL;
    LARGE_INTEGER wait;
    wait.QuadPart = MS_FROM_NOW(REQUEST_TIMEOUT);
    KeSetTimer(&usbd_device_tree.timer, wait, &usbd_device_tree.dpc);
}

void __stdcall usbd_reset_complete(ULONG status, void *context)
{
    UsbDevice *device = (UsbDevice *)context;
    usbd_device_tree.stage =
        USBD_STAGE_DELAYED | USBD_STAGE_READING_DEVICE_DESCRIPTOR;
    if (USBD_ERROR(status)) {
        usbd_fail_enumeration(0, device);
        return;
    }
    if (status == USBD_STATUS_LOW_SPEED) {
        device->hub_port |= USBD_LOW_SPEED;
    }
    usbd_device_tree.timer_action = USBD_TIMER_READ_DEVICE_DESCRIPTOR;
    LARGE_INTEGER wait;
    wait.QuadPart = MS_FROM_NOW(RESET_WAIT);
    KeSetTimer(&usbd_device_tree.timer, wait, &usbd_device_tree.dpc);
}

void __stdcall usbd_enumeration_endpoint_closed(Urb *urb, void *context)
{
    usbd_device_tree.stage =
        USBD_STAGE_DELAYED | USBD_STAGE_READING_CONFIGURATION;
    usbd_device_tree.timer_action = USBD_TIMER_READ_CONFIGURATION;
    LARGE_INTEGER wait;
    wait.QuadPart = MS_FROM_NOW(ADDRESS_WAIT);
    KeSetTimer(&usbd_device_tree.timer, wait, &usbd_device_tree.dpc);
}

UCHAR __fastcall usbd_allocate_address(UsbHostController *controller)
{
    UCHAR word = 0;
    ULONG mask = 1;
    UCHAR address;
    for (address = 1; address < ADDRESS_LIMIT; address++) {
        if (!(controller->addresses[word] & mask)) {
            controller->addresses[word] |= mask;
            break;
        }
        mask <<= 1;
        if (!mask) {
            word++;
            mask = 1;
        }
    }
    // with none free, address is ADDRESS_LIMIT, which this makes 0
    address &= ADDRESS_LIMIT - 1;
    return address;
}

void __fastcall usbd_free_address(UsbHostController *controller, UCHAR address)
{
    UCHAR word = 0;
    address--;
    while (address > ADDRESS_WORD_BITS - 1) {
        address -= ADDRESS_WORD_BITS;
        word++;
    }
    controller->addresses[word] &= ~(1 << address);
}

void __stdcall usbd_busy_begin(void)
{
    usbd_device_tree.busy_hubs++;
}

void __stdcall usbd_busy_end(void)
{
    usbd_device_tree.busy_hubs--;
}
