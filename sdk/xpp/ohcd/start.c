// host controller memory pools share one allocation

#include <string.h>
#include <windef.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include "xboxkrnl/memory.h"
#include "xboxkrnl/thread.h"
#include "xpp/section.h"
#include "xpp/ohcd/controller.h"
#include "xpp/ohcd/descriptor.h"
#include "xpp/ohcd/ohcd.h"
#include "xpp/ohcd/ohci.h"
#include "xpp/ohcd/start.h"
#include "xpp/usb.h"
#include "xpp/usbd/usbd.h"

// HcControl's fields
typedef union OhciControl {
    ULONG value;
    struct {
        ULONG ControlBulkServiceRatio : 2;
        ULONG PeriodicListEnable : 1;
        ULONG IsochronousEnable : 1;
        ULONG ControlListEnable : 1;
        ULONG BulkListEnable : 1;
        ULONG HostControllerFunctionalState : 2; // an OHCI_STATE_
        ULONG InterruptRouting : 1;
        ULONG RemoteWakeupConnected : 1;
        ULONG RemoteWakeupEnable : 1;
        ULONG Reserved : 21;
    } bits;
} OhciControl;

// an OhciHcca, and the bytes after it that the controller keeps for itself
#define COMMUNICATION_AREA_SIZE 0x100
#define POOL_PAGE_SPARE 16 // the least bytes left over, for each page

void __fastcall ohcd_create_pools(OhcdPoolSizes *sizes)
{
    ULONG buffer_size =
        sizes->isochronous_descriptors * sizeof(OhcdIsochronousDescriptor) +
        sizeof(OhcdEndpoint);
    ULONG size;
    ULONG pages;
    UCHAR *memory;
    UCHAR *end;
    OhcdTransferDescriptor *last;
    ULONG i;
    ULONG transfers;

    if (sizes->endpoints < sizes->isochronous_endpoints) {
        sizes->endpoints = sizes->isochronous_endpoints;
    }
    size = sizes->isochronous_endpoints * buffer_size +
           sizes->transfer_descriptors * sizeof(OhcdTransferDescriptor) +
           COMMUNICATION_AREA_SIZE + sizes->endpoints * sizeof(OhcdEndpoint);
    pages = (size + PAGE_SIZE - 1) >> PAGE_SHIFT;
    if (pages << PAGE_SHIFT < pages * POOL_PAGE_SPARE + size) {
        pages++;
    }
    size = pages << PAGE_SHIFT;
    // @bug memory: a null here is not tested for, and is written through
    memory = MmAllocateContiguousMemory(size);
    MmLockUnlockBufferPages(memory, size, FALSE);
    ohcd_pools.virtual_offset = (ULONG)memory - MmGetPhysicalAddress(memory);
    memset(memory, 0, size);
    end = memory + size;
    ohcd_pools.hcca[0] = (OhciHcca *)memory;
    ohcd_pools.free_endpoints = 0;
    memory += COMMUNICATION_AREA_SIZE;
    i = 0;
    ohcd_pools.isochronous_descriptors = sizes->isochronous_descriptors;
    ohcd_pools.free_isochronous = 0;
    // each isochronous buffer is followed by a free endpoint. both loops share
    // i so those endpoints count toward sizes->endpoints
    for (; i < sizes->isochronous_endpoints; i++) {
        ((OhcdIsochronousBuffer *)memory)->next_free =
            ohcd_pools.free_isochronous;
        ohcd_pools.free_isochronous = (OhcdIsochronousBuffer *)memory;
        memory += buffer_size;
        ((OhcdEndpoint *)memory)->next_endpoint = ohcd_pools.free_endpoints;
        ohcd_pools.free_endpoints = (OhcdEndpoint *)memory;
        memory += sizeof(OhcdEndpoint);
    }
    for (; i < sizes->endpoints; i++) {
        ((OhcdEndpoint *)memory)->next_endpoint = ohcd_pools.free_endpoints;
        ohcd_pools.free_endpoints = (OhcdEndpoint *)memory;
        memory += sizeof(OhcdEndpoint);
    }
    transfers = 0;
    ohcd_pools.free_transfers = 0;
    ohcd_pools.first_transfer = (OhcdTransferDescriptor *)memory;
    while (memory + sizeof(OhcdTransferDescriptor) <= end) {
        OhcdTransferDescriptor *descriptor = (OhcdTransferDescriptor *)memory;

        last = descriptor;
        descriptor->physical = OHCD_PHYSICAL(descriptor);
        ohcd_free_transfer(descriptor);
        memory += sizeof(OhcdTransferDescriptor);
        transfers++;
    }
    ohcd_pools.last_transfer = last;
    ohcd_pools.unk_18 = 0;
    ohcd_pools.unk_1c = 1000;
    ohcd_pools.control_descriptors = sizes->control_descriptors;
    ohcd_pools.bulk_descriptors = sizes->bulk_descriptors;
    if (transfers > sizes->transfer_descriptors) {
        UCHAR spare = transfers - sizes->transfer_descriptors;

        if (ohcd_pools.bulk_descriptors) {
            UCHAR half = spare / 2;

            ohcd_pools.bulk_descriptors += half;
            spare -= half;
        }
        ohcd_pools.control_descriptors += spare;
        sizes->transfer_descriptors = transfers;
    }
    ohcd_pools.control_descriptors_free = ohcd_pools.control_descriptors;
    ohcd_pools.bulk_descriptors_free = ohcd_pools.bulk_descriptors;
}

// the bit times left in a frame when the controller turns to its periodic
// lists: nine tenths of the frame, rounded
#define PERIODIC_START ((OHCD_FRAME_INTERVAL * 9 + 5) / 10)
// the bits of data that fit in PERIODIC_START, as OHCD_LARGEST_DATA_PACKET
// counts a frame's. usbd_bandwidth allows for bit stuffing too, so the
// schedule allows for it twice
#define PERIODIC_BANDWIDTH ((PERIODIC_START - OHCI_MAXIMUM_OVERHEAD) * 6 / 7)
#define LOW_SPEED_PACKET 8 // a low-speed device's largest, in bytes

void __fastcall ohcd_init_registers(OhcdController *controller)
{
    OhcdFrameLimits *limits = &controller->limits;

    controller->registers->HcHCCA = OHCD_PHYSICAL(controller->schedule.hcca);
    controller->registers->HcPeriodCurrentED = 0;
    controller->registers->HcControlHeadED = 0;
    controller->registers->HcControlCurrentED = 0;
    controller->registers->HcBulkHeadED = 0;
    controller->registers->HcBulkCurrentED = 0;
    controller->registers->HcDoneHead = 0;
    limits->largest_data_packet = OHCD_LARGEST_DATA_PACKET;
    controller->registers->HcPeriodicStart = PERIODIC_START;
    limits->bandwidth = PERIODIC_BANDWIDTH;
    // no low-speed packet starts with fewer bit times left in the frame than
    // the largest low-speed packet takes
    //
    // @hack type: the ULONG from usbd_bandwidth is cast to USHORT, though it
    // needs no cast
    controller->registers->HcLSThreshold = (USHORT)usbd_bandwidth(
        LOW_SPEED_PACKET, USB_ENDPOINT_TYPE_INTERRUPT, TRUE);
}

ULONG __stdcall ohcd_read_revision(OhcdController *controller)
{
    return controller->registers->HcRevision;
}

#define RESUME_WAIT 20 // in milliseconds, by the USB specification

void __stdcall ohcd_take_ownership(OhcdController *controller)
{
    OhciControl control;

    control.value = controller->registers->HcControl;
    if (control.value & OHCI_CONTROL_INTERRUPT_ROUTING) {
        ULONG command = controller->registers->HcCommandStatus;

        controller->registers->HcCommandStatus =
            command | OHCI_COMMAND_OWNERSHIP_CHANGE_REQUEST;
        while (controller->registers->HcControl &
               OHCI_CONTROL_INTERRUPT_ROUTING) {
        }
    } else if (control.bits.HostControllerFunctionalState != OHCI_STATE_RESET &&
               control.bits.HostControllerFunctionalState !=
                   OHCI_STATE_OPERATIONAL) {
        LARGE_INTEGER interval;

        control.bits.HostControllerFunctionalState = OHCI_STATE_RESUME;
        controller->registers->HcControl = control.value;
        interval.QuadPart = MS_FROM_NOW(RESUME_WAIT);
        KeDelayExecutionThread(KernelMode, FALSE, &interval);
    }
}
