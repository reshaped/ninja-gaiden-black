// XReadMUMetaData reads the first sector of a memory unit

#include <string.h>
#include <winnt.h>
#include <xbox.h>
#include <xboxkrnl.h>
#include "xapi/init.h"
#include "xboxkrnl/rtl.h"
#include "xboxkrnl/types.h"
#include "xpp/mu/device.h"
#include "xpp/section.h"
#include "xpp/mu/metadata/values.inc"

// the drive letter of port 0's top slot. the others follow, two to a port
#define MU_FIRST_DRIVE 'F'

// the word a FATX volume's first sector begins with
#define FATX_SIGNATURE 'XTAF'

// held while XReadMUMetaData has a unit open
RTL_CRITICAL_SECTION mu_lock = {MU_LOCK_TYPE,
                                MU_LOCK_ABSOLUTE,
                                MU_LOCK_SIZE,
                                MU_LOCK_INSERTED,
                                MU_LOCK_SIGNAL_STATE,
                                {&mu_lock.WaitListHead, &mu_lock.WaitListHead},
                                MU_LOCK_COUNT,
                                MU_LOCK_RECURSION_COUNT,
                                0};

// a bit for each drive that is mounted, from MU_FIRST_DRIVE's up. nothing in
// the game sets one
ULONG mu_mounted_drives;

ULONG __stdcall XReadMUMetaData(ULONG port, ULONG slot, void *buffer,
                                ULONG offset, ULONG length)
{
    char name_buffer[64];
    DISK_GEOMETRY geometry;
    PARTITION_INFORMATION partition;
    LARGE_INTEGER sector_offset;
    STRING name;
    UCHAR *sector;
    DEVICE_OBJECT *device;
    NTSTATUS status;
    UCHAR drive = MU_FIRST_DRIVE + port * 2 + slot;

    RtlEnterCriticalSection(&mu_lock);
    if (!(mu_mounted_drives & 1 << (drive - MU_FIRST_DRIVE))) {
        name.Buffer = name_buffer;
        name.Length = 0;
        name.MaximumLength = sizeof(name_buffer) - 2;
        status = mu_create_device(port, slot, &name);
    } else {
        status = STATUS_SUCCESS;
    }
    if (NT_SUCCESS(status)) {
        device = mu_get_device_object(port, slot);
        status = IoSynchronousDeviceIoControlRequest(
            IOCTL_DISK_GET_DRIVE_GEOMETRY, device, 0, 0, &geometry,
            sizeof(geometry), 0, 0);
        if (NT_SUCCESS(status)) {
            status = IoSynchronousDeviceIoControlRequest(
                IOCTL_DISK_GET_PARTITION_INFO, device, 0, 0, &partition,
                sizeof(partition), 0, 0);
            // @bug uninitialized: the length is tested even when the query
            // failed and may not have set it. a chance length below a sector
            // then turns the failure into STATUS_UNRECOGNIZED_VOLUME
            if (partition.PartitionLength.QuadPart < MU_SECTOR_SIZE) {
                status = STATUS_UNRECOGNIZED_VOLUME;
            }
            if (NT_SUCCESS(status)) {
                sector =
                    XMemAllocDefault(MU_SECTOR_SIZE, XAPI_ALLOC_ATTRIBUTES);
                if (sector) {
                    sector_offset.QuadPart = 0;
                    status =
                        IoSynchronousFsdRequest(IRP_MJ_READ, device, sector,
                                                MU_SECTOR_SIZE, &sector_offset);
                    if (NT_SUCCESS(status)) {
                        if (*(ULONG *)sector == FATX_SIGNATURE) {
                            memcpy(buffer, sector + offset, length);
                            status = STATUS_SUCCESS;
                        } else {
                            status = STATUS_UNRECOGNIZED_VOLUME;
                        }
                    }
                    XMemFreeDefault(sector, XAPI_ALLOC_ATTRIBUTES);
                } else {
                    status = STATUS_INSUFFICIENT_RESOURCES;
                }
            }
        }
        if (!(mu_mounted_drives & 1 << (drive - MU_FIRST_DRIVE))) {
            mu_close_device(port, slot);
        }
    }
    RtlLeaveCriticalSection(&mu_lock);
    return RtlNtStatusToDosError(status);
}
