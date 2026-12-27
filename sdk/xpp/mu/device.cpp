// memory unit driver startup, insertion, removal and kernel device creation

#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <xboxkrnl.h>
#include <xinput.h>
#include "xboxkrnl/rtl.h"
#include "xboxkrnl/types.h"
#include "xpp/mu/device.h"
#include "xpp/mu/mu.h"
#include "xpp/mu/transport.h"
#include "xpp/section.h"
#include "xpp/urb.h"
#include "xpp/usb.h"
#include "xpp/usbd/class_driver.h"
#include "xpp/usbd/device.h"
#include "xpp/mu/device/text.inc"

#define MU_DEVICE_TYPE 0x3a

void __stdcall mu_init(UsbInitContext *context);
void __stdcall mu_add_device(UsbDevice *device);
void __stdcall mu_remove_device(UsbDevice *device);

void __stdcall mu_free_instance(MuInstance *instance);

// the first device's name. mu_init writes each device's digit into it in turn,
// though it is const
extern "C" const char mu_device_name[13] = {
#include "xpp/mu/device/mu_device_name.inc"
};

XPP_DEVICE_TYPE XDEVICE_TYPE_MEMORY_UNIT_TABLE = {0};

XPP_DEVICE_TYPE *mu_types[1] = {
#include "xpp/mu/device/mu_types.inc"
};

// for the mass storage class's interfaces
UsbClassDriver mu_class_driver = {
#include "xpp/mu/device/mu_class_driver.inc"
};

UsbResources mu_resources = {
#include "xpp/mu/device/mu_resources.inc"
};

// mu_dispatch takes IRP_MJ_READ, IRP_MJ_WRITE, IRP_MJ_DEVICE_CONTROL and
// IRP_MJ_INTERNAL_DEVICE_CONTROL
DRIVER_OBJECT mu_driver_object = {
    mu_start_io,
    0,
    0,
    {
        IoInvalidDeviceRequest,
        IoInvalidDeviceRequest,
        mu_dispatch,
        mu_dispatch,
        IoInvalidDeviceRequest,
        IoInvalidDeviceRequest,
        IoInvalidDeviceRequest,
        IoInvalidDeviceRequest,
        IoInvalidDeviceRequest,
        IoInvalidDeviceRequest,
        mu_dispatch,
        mu_dispatch,
        IoInvalidDeviceRequest,
        IoInvalidDeviceRequest,
    },
};

MuDriver mu_driver;

#define MU_DEVICE_NAME_DIGIT 11 // the index of the name's last character

void __stdcall mu_init(UsbInitContext *context)
{
    memset(&mu_driver, 0, sizeof(mu_driver));
    InitializeListHead(&mu_driver.page_buffer_queue);
    mu_driver.slots =
        (MuSlot *)usbd_allocate(MU_SLOTS * sizeof(MuSlot), MU_POOL_TAG);
    memset(mu_driver.slots, 0, MU_SLOTS * sizeof(MuSlot));
    ULONG count;
    if (context->uses_defaults()) {
        count = MU_SLOTS;
    } else {
        count = context->get_preallocation(XDEVICE_TYPE_MEMORY_UNIT) + 1;
        if (count > MU_SLOTS) {
            count = MU_SLOTS;
        }
    }
    STRING name;
    RtlInitAnsiString(&name, mu_device_name);
    for (ULONG i = 0; i < count; i++) {
        // count is at most MU_SLOTS, so the letter's arm never runs
        name.Buffer[MU_DEVICE_NAME_DIGIT] = i > 9 ? 'A' + i : '0' + i;
        DEVICE_OBJECT *device;
        if (!NT_SUCCESS(IoCreateDevice(&mu_driver_object, sizeof(MuInstance),
                                       &name, MU_DEVICE_TYPE, FALSE,
                                       &device))) {
            break;
        }
        MuInstance *instance = (MuInstance *)device->DeviceExtension;
        // @hack redundant: this memset and the store of MU_CLOSED, which
        // mu_free_instance makes again
        memset(instance, 0, sizeof(MuInstance));
        instance->device_object = device;
        instance->number = i;
        instance->flags = MU_CLOSED;
        device->StackSize = 1;
        device->Flags |= DO_DIRECT_IO;
        device->Flags &= ~DO_DEVICE_INITIALIZING;
        mu_free_instance(instance);
    }
    mu_resources.count = (UCHAR)count;
    if (count > 1) {
        mu_resources.bulk_descriptors *= 2;
    }
    context->add_resources(&mu_resources);
}

MuInstance *mu_allocate_instance(void)
{
    MuInstance *instance = mu_driver.free_instances;
    if (instance) {
        mu_driver.free_instances = instance->next_free;
        instance->flags = 0;
        instance->next_free = 0;
    }
    return instance;
}

void __stdcall mu_free_instance(MuInstance *instance)
{
    memset(&instance->irp, 0, sizeof(MuInstance) - offsetof(MuInstance, irp));
    instance->flags = MU_CLOSED;
    instance->next_free = mu_driver.free_instances;
    mu_driver.free_instances = instance;
}

void __stdcall mu_add_device(UsbDevice *device)
{
    ULONG port = device->get_port();
    ULONG slot = XDEVICE_TOP_SLOT;
    if (port >= XPP_PORT_BOTTOM_SLOT) {
        port -= XPP_PORT_BOTTOM_SLOT;
        slot = XDEVICE_BOTTOM_SLOT;
    }
    MuSlot *entry = &mu_driver.slots[MU_SLOT_INDEX(port, slot)];
    UsbEndpointDescriptor *endpoint =
        device->find_endpoint_descriptor(USB_ENDPOINT_TYPE_BULK, TRUE, 0);
    if (endpoint) {
        entry->in_endpoint = endpoint->bEndpointAddress;
        if (endpoint->wMaxPacketSize != MU_MAX_PACKET) {
            device->add_complete(USBD_STATUS_UNSUPPORTED_DEVICE);
            return;
        }
        endpoint =
            device->find_endpoint_descriptor(USB_ENDPOINT_TYPE_BULK, FALSE, 0);
        if (endpoint) {
            entry->out_endpoint = endpoint->bEndpointAddress;
            if (endpoint->wMaxPacketSize != MU_MAX_PACKET) {
                device->add_complete(USBD_STATUS_UNSUPPORTED_DEVICE);
                return;
            }
            device->set_extension(entry);
            entry->device = device;
            entry->interface_number = device->get_interface_number();
            device->set_type_index(0);
            device->add_complete(USBD_STATUS_SUCCESS);
            return;
        }
    }
    device->add_complete(USBD_STATUS_UNSUPPORTED_DEVICE);
}

DEVICE_OBJECT *__stdcall mu_get_device_object(ULONG port, ULONG slot)
{
    return mu_driver.slots[MU_SLOT_INDEX(port, slot)].instance->device_object;
}

// close the remaining endpoints in reverse order. each close calls back here.
// once all endpoints are closed, finish closing or removing the unit
void __stdcall mu_close_next_endpoint(Urb *urb, void *context)
{
    MuInstance *instance = (MuInstance *)context;
    ULONG flags = instance->flags;
    MuSlot *entry = instance->slot;
    if (flags & MU_BULK_OUT_OPEN) {
        URB_BUILD_CLOSE_ENDPOINT(&instance->close_urb, instance->bulk_out,
                                 mu_close_next_endpoint, instance);
        instance->bulk_out = 0;
        flags &= ~MU_BULK_OUT_OPEN;
    } else if (flags & MU_BULK_IN_OPEN) {
        URB_BUILD_CLOSE_ENDPOINT(&instance->close_urb, instance->bulk_in,
                                 mu_close_next_endpoint, instance);
        instance->bulk_in = 0;
        flags &= ~MU_BULK_IN_OPEN;
    } else if (flags & MU_DEFAULT_OPEN) {
        instance->close_urb.size = URB_CLOSE_ENDPOINT_SIZE;
        instance->close_urb.function = URB_FUNCTION_CLOSE_DEFAULT_ENDPOINT;
        instance->close_urb.complete = mu_close_next_endpoint;
        instance->close_urb.context = instance;
        flags &= ~MU_DEFAULT_OPEN;
    } else {
        flags &= ~MU_CLOSING;
        instance->flags = flags;
        instance->slot = 0;
        if (flags & MU_CLOSE_WAITING) {
            entry->instance = 0;
            KeSetEvent(&instance->close_event, IO_NO_INCREMENT, FALSE);
            instance->flags &= ~MU_CLOSE_WAITING;
        }
        if (instance->flags & MU_REMOVE_PENDING) {
            entry->device->remove_complete();
            entry->device = 0;
            instance->flags =
                (instance->flags & ~MU_REMOVE_PENDING) | MU_CLOSED;
        }
        return;
    }
    instance->flags = flags;
    entry->device->submit_request((Urb *)&instance->close_urb);
}

void MuInstance::close()
{
    if (!(flags & MU_CLOSING)) {
        flags |= MU_CLOSING;
        mu_close_next_endpoint(0, this);
    }
}

// an open unit's removal completes in mu_close_next_endpoint
void __stdcall mu_remove_device(UsbDevice *device)
{
    MuSlot *entry = (MuSlot *)device->get_extension();
    MuInstance *instance = entry->instance;
    if (instance && !(instance->flags & MU_CLOSED)) {
        instance->flags |= MU_REMOVE_PENDING;
        instance->close();
    } else {
        entry->device->remove_complete();
        entry->device = 0;
    }
}

void __stdcall mu_close_device(ULONG port, ULONG slot)
{
    MuSlot *entry = &mu_driver.slots[MU_SLOT_INDEX(port, slot)];
    KIRQL irql = KeRaiseIrqlToDpcLevel();
    MuInstance *instance = entry->instance;
    if (instance->slot) {
        instance->flags |= MU_CLOSE_WAITING;
        instance->close();
        KfLowerIrql(irql);
        KeWaitForSingleObject(&instance->close_event, Executive, KernelMode,
                              FALSE, 0);
    } else {
        entry->instance = 0;
        KfLowerIrql(irql);
    }
    mu_free_instance(instance);
}

NTSTATUS __stdcall mu_create_device(ULONG port, ULONG slot, STRING *name)
{
    NTSTATUS status = STATUS_SUCCESS;
    MuSlot *entry = &mu_driver.slots[MU_SLOT_INDEX(port, slot)];
    KIRQL irql = KeRaiseIrqlToDpcLevel();
    MuInstance *instance = mu_allocate_instance();
    if (!instance) {
        KfLowerIrql(irql);
        return STATUS_NO_MEMORY;
    }
    if (!entry->device) {
        mu_free_instance(instance);
        KfLowerIrql(irql);
        return STATUS_DEVICE_NOT_CONNECTED;
    }
    entry->instance = instance;
    instance->slot = entry;
    KeInitializeDpc(&instance->dpc, mu_timer_dpc, instance);
    KeInitializeTimerEx(&instance->timer, NotificationTimer);
    KeInitializeEvent(&instance->close_event, NotificationEvent, FALSE);
    instance->urb.size = URB_OPEN_ENDPOINT_SIZE;
    instance->urb.function = URB_FUNCTION_OPEN_DEFAULT_ENDPOINT;
    instance->urb.complete = 0;
    ULONG usbd_status = entry->device->submit_request(&instance->urb);
    if (USBD_SUCCESS(usbd_status)) {
        instance->flags |= MU_DEFAULT_OPEN;
        instance->urb.size = URB_OPEN_ENDPOINT_SIZE;
        instance->urb.function = URB_FUNCTION_OPEN_ENDPOINT;
        instance->urb.complete = 0;
        instance->urb.open.endpoint_address = entry->in_endpoint;
        instance->urb.open.endpoint_type = USB_ENDPOINT_TYPE_BULK;
        instance->urb.open.interval = 0;
        instance->urb.open.max_packet = MU_MAX_PACKET;
        usbd_status = entry->device->submit_request(&instance->urb);
        if (USBD_SUCCESS(usbd_status)) {
            instance->flags |= MU_BULK_IN_OPEN;
            instance->bulk_in = instance->urb.endpoint_handle;
            instance->urb.size = URB_OPEN_ENDPOINT_SIZE;
            instance->urb.function = URB_FUNCTION_OPEN_ENDPOINT;
            instance->urb.complete = 0;
            instance->urb.open.endpoint_address = entry->out_endpoint;
            instance->urb.open.endpoint_type = USB_ENDPOINT_TYPE_BULK;
            instance->urb.open.interval = 0;
            instance->urb.open.max_packet = MU_MAX_PACKET;
            usbd_status = entry->device->submit_request(&instance->urb);
            if (USBD_SUCCESS(usbd_status)) {
                instance->flags |= MU_BULK_OUT_OPEN;
                instance->bulk_out = instance->urb.endpoint_handle;
            }
        }
    }
    if (USBD_ERROR(usbd_status)) {
        status = usbd_status_to_ntstatus(usbd_status);
    }
    KfLowerIrql(irql);
    if (NT_ERROR(status)) {
        mu_close_device(port, slot);
    } else {
        name->Length = sizeof(mu_device_name) - 1;
        sprintf(name->Buffer, DEVICE_NAME_FORMAT_TEXT, instance->number);
    }
    return status;
}
