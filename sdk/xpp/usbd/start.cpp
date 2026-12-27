// startup allocates USB stack memory in one block sized for the registered
// class drivers

#include <string.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include <xinput.h>
#include "xpp/ohcd/ohcd.h"
#include "xpp/section.h"
#include "xpp/usbd/class_driver.h"
#include "xpp/usbd/device.h"
#include "xpp/usbd/tree.h"
#include "xpp/usbd/usbd.h"

// insert the same requirement for count devices and keep the largest values in
// descending order. the caller supplies i, j and remaining
#define KEEP_LARGEST(rows, field, value, count)                                \
    do {                                                                       \
        remaining = (count);                                                   \
        i = 0;                                                                 \
        while (remaining && i < USBD_GROUP_DEVICES) {                          \
            if ((rows)[i].field > (value)) {                                   \
                i++;                                                           \
                continue;                                                      \
            }                                                                  \
            for (j = USBD_GROUP_DEVICES; j > i; j--) {                         \
                (rows)[j].field = (rows)[j - 1].field;                         \
            }                                                                  \
            (rows)[i].field = (value);                                         \
            i++;                                                               \
            remaining--;                                                       \
        }                                                                      \
    } while (0)

inline void keep_larger(UCHAR *largest, UCHAR value)
{
    if (value > *largest) {
        *largest = value;
    }
}

#define CLASS_DRIVERS 4

// definition order places the class driver table between its two markers
UsbClassDriver *usbd_class_drivers_begin = 0;

UsbClassDriver *usbd_class_drivers[CLASS_DRIVERS] = {
#include "xpp/usbd/start/usbd_class_drivers.inc"
};

UsbClassDriver *usbd_class_drivers_end = 0;

UCHAR xpp_many_devices = 0;

UCHAR usbd_host_controller_count;

void __stdcall usbd_init_devices(ULONG count,
                                 XDEVICE_PREALLOC_TYPE *preallocations)
{
    UsbInitContext context(count, preallocations);
    for (UsbClassDriver **driver = &usbd_class_drivers_begin + 1;
         driver < &usbd_class_drivers_end; driver++) {
        if (*driver) {
            (*driver)->start(&context);
        }
    }
    context.size_pools();
    ohcd_init_pools(&context.pools);
    usbd_device_tree.init(context.node_count, context.max_interfaces);
    usbd_host_controller_count = 0;
    ohcd_start_controllers();
}

void __stdcall usbd_add_host_controller(struct OhcdResources *resources,
                                        ULONG size)
{
    ULONG total = size + FIELD_OFFSET(UsbHostController, controller);
    UsbHostController *host_controller =
        (UsbHostController *)usbd_allocate(total, USBD_POOL_TAG);
    if (!host_controller) {
        return;
    }
    memset(host_controller, 0, total);
    host_controller->number = ++usbd_host_controller_count;
    host_controller->root_hub = usbd_device_tree.allocate_node();
    host_controller->root_hub->kind = USBD_NODE_ROOT_HUB;
    // @hack redundant: allocate_node has set these three
    host_controller->root_hub->first_child = USBD_NO_NODE;
    host_controller->root_hub->parent = USBD_NO_NODE;
    host_controller->root_hub->next_sibling = USBD_NO_NODE;
    host_controller->root_hub->host_controller = host_controller;
    ohcd_start_controller(host_controller->controller, host_controller->number,
                          resources);
}

ULONG UsbInitContext::get_preallocation(XPP_DEVICE_TYPE *type)
{
    if (!preallocations) {
        return 0;
    }
    for (ULONG i = 0; i < preallocation_count; i++) {
        if (preallocations[i].DeviceType == type) {
            return preallocations[i].dwPreallocCount;
        }
    }
    return 0;
}

int UsbInitContext::uses_defaults()
{
    return !preallocations;
}

void UsbInitContext::add_resources(UsbResources *resources)
{
    ULONG count = resources->count;
    UsbResources *rows;
    ULONG i;
    ULONG j;
    ULONG remaining;
    switch (resources->group) {
    case 2:
        rows = needs[2];
        keep_larger(&needs[1][0].interfaces, resources->interfaces);
        if (resources->count > USBD_GROUP_DEVICES) {
            resources->count -= USBD_GROUP_DEVICES;
            resources->group = 1;
            add_resources(resources);
            resources->count += USBD_GROUP_DEVICES;
            // @bug logic: group 2 should count four devices here. it counts
            // only the overflow assigned to group 1, leaving too little space
            // for five to seven devices. the game requests at most four
            count -= USBD_GROUP_DEVICES;
            resources->group = 2;
        }
        break;
    case 1:
        rows = needs[1];
        break;
    case 0:
        rows = needs[0];
        break;
    }
    keep_larger(&rows[0].interfaces, resources->interfaces);
    KEEP_LARGEST(rows, control_endpoints, resources->control_endpoints, count);
    KEEP_LARGEST(rows, bulk_endpoints, resources->bulk_endpoints, count);
    KEEP_LARGEST(rows, interrupt_endpoints, resources->interrupt_endpoints,
                 count);
    KEEP_LARGEST(rows, isochronous_endpoints, resources->isochronous_endpoints,
                 count);
    keep_larger(&pools.control_descriptors, resources->control_descriptors);
    keep_larger(&pools.bulk_descriptors, resources->bulk_descriptors);
    keep_larger(&pools.isochronous_descriptors,
                resources->isochronous_descriptors);
}

// class driver requests exclude device nodes, root hub nodes and hub endpoints.
// reserve space for them separately
#define DEVICE_NODES 0x10
#define SPARE_NODES 3
#define MANY_DEVICES_NODES 0x20
#define SPARE_ENDPOINTS 5 // extra endpoints of each kind, control and interrupt
#define SPARE_CONTROL_ENDPOINTS 1 // additional control endpoint
#define MANY_DEVICES_ENDPOINTS 8
#define LEAST_CONTROL_DESCRIPTORS 0xd

// each interrupt endpoint needs three transfer descriptors in the pool
// calculation. control and bulk endpoints each add one
#define INTERRUPT_ENDPOINT_DESCRIPTORS 3

void UsbInitContext::size_pools()
{
    ULONG control_endpoints = 0;
    ULONG bulk_endpoints = 0;
    ULONG interrupt_endpoints = 0;
    node_count = DEVICE_NODES;
    if (xpp_many_devices) {
        node_count += MANY_DEVICES_NODES;
    }
    node_count += (needs[0][0].interfaces + needs[1][0].interfaces +
                   needs[2][0].interfaces) *
                      USBD_GROUP_DEVICES +
                  SPARE_NODES;
    keep_larger(&max_interfaces, needs[0][0].interfaces);
    keep_larger(&max_interfaces, needs[2][0].interfaces);
    keep_larger(&max_interfaces, needs[1][0].interfaces);
    node_count += max_interfaces;
    for (int i = 0; i < USBD_GROUP_DEVICES; i++) {
        interrupt_endpoints += needs[0][i].interrupt_endpoints +
                               needs[1][i].interrupt_endpoints +
                               needs[2][i].interrupt_endpoints;
        control_endpoints += needs[0][i].control_endpoints +
                             needs[1][i].control_endpoints +
                             needs[2][i].control_endpoints;
        bulk_endpoints += needs[0][i].bulk_endpoints +
                          needs[1][i].bulk_endpoints +
                          needs[2][i].bulk_endpoints;
        pools.isochronous_endpoints += needs[0][i].isochronous_endpoints;
        pools.isochronous_endpoints += needs[2][i].isochronous_endpoints;
        pools.isochronous_endpoints += needs[1][i].isochronous_endpoints;
    }
    if (xpp_many_devices) {
        interrupt_endpoints += SPARE_ENDPOINTS + MANY_DEVICES_ENDPOINTS;
        control_endpoints += SPARE_ENDPOINTS + MANY_DEVICES_ENDPOINTS;
    } else {
        interrupt_endpoints += SPARE_ENDPOINTS;
        control_endpoints += SPARE_ENDPOINTS;
    }
    control_endpoints += SPARE_CONTROL_ENDPOINTS;
    keep_larger(&pools.control_descriptors, LEAST_CONTROL_DESCRIPTORS);
    ULONG control_and_bulk = control_endpoints + bulk_endpoints;
    pools.transfer_descriptors =
        control_and_bulk +
        interrupt_endpoints * INTERRUPT_ENDPOINT_DESCRIPTORS +
        pools.bulk_descriptors + pools.control_descriptors;
    pools.endpoints = control_and_bulk + interrupt_endpoints;
}
