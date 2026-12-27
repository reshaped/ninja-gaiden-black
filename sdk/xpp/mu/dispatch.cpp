// memory unit request dispatch and completion. writes share the page buffer and
// a marker for corrupt data

#include <string.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include "xboxkrnl/types.h"
#include "xpp/mu/mu.h"
#include "xpp/mu/transport.h"
#include "xpp/section.h"
#include "xpp/mu/dispatch/text.inc"

ULONG mu_swap_ulong(ULONG value)
{
    ULONG swapped;
    ((UCHAR *)&swapped)[0] = ((UCHAR *)&value)[3];
    ((UCHAR *)&swapped)[1] = ((UCHAR *)&value)[2];
    ((UCHAR *)&swapped)[2] = ((UCHAR *)&value)[1];
    ((UCHAR *)&swapped)[3] = ((UCHAR *)&value)[0];
    return swapped;
}

NTSTATUS __stdcall mu_dispatch(DEVICE_OBJECT *device, IRP *irp)
{
    MuInstance *instance = (MuInstance *)device->DeviceExtension;
    NTSTATUS status = STATUS_PENDING;
    KIRQL irql = KeRaiseIrqlToDpcLevel();
    if (instance->flags & MU_NOT_CONNECTED) {
        status = STATUS_DEVICE_NOT_CONNECTED;
        irp->IoStatus.Status = status;
        IofCompleteRequest(irp, IO_NO_INCREMENT);
    } else {
        irp->CurrentStackLocation->Control |= SL_PENDING_RETURNED;
        IoStartPacket(device, irp, 0);
    }
    KfLowerIrql(irql);
    return status;
}

void __stdcall mu_finish_request(MuInstance *instance, NTSTATUS status)
{
    instance->irp->IoStatus.Status = status;
    if (NT_ERROR(status)) {
        instance->irp->IoStatus.Information = 0;
    } else {
        instance->irp->IoStatus.Information = instance->command.transfer.length;
    }
    IofCompleteRequest(instance->irp, IO_NO_INCREMENT);
    IoStartNextPacket(instance->device_object);
}

void mu_pass_page_buffer(void)
{
    if (!IsListEmpty(&mu_driver.page_buffer_queue)) {
        IRP *irp = CONTAINING_RECORD(mu_driver.page_buffer_queue.Flink, IRP,
                                     ListEntry);
        MuInstance *instance =
            (MuInstance *)
                irp->CurrentStackLocation->DeviceObject->DeviceExtension;
        instance->command.complete(instance, STATUS_SUCCESS);
    }
}

void __fastcall mu_mark_corrupt(MuTransfer *transfer)
{
    for (ULONG offset = 0; offset < transfer->length;
         offset += MU_SECTOR_SIZE) {
        memcpy(transfer->buffer + offset, CORRUPT_MARKER_TEXT,
               sizeof(CORRUPT_MARKER_TEXT));
    }
}
