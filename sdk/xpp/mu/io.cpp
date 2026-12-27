// a write sends all complete pages in one command. each partial page needs
// separate commands to read the remaining data and write the complete page

#include <string.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include "xboxkrnl/io.h"
#include "xboxkrnl/memory.h"
#include "xboxkrnl/types.h"
#include "xpp/mu/mu.h"
#include "xpp/mu/transport.h"
#include "xpp/section.h"
#include "xpp/mu/io/text.inc"

#define COMMAND_RETRIES 2
// the commands' MuCommand.timeout, in tens of milliseconds
#define READ_WRITE_TIMEOUT 8
#define CAPACITY_TIMEOUT 10
// timeout in 10 ms units per complete VERIFY_SPAN bytes
#define VERIFY_SPAN_TIMEOUT 100
#define VERIFY_SPAN 0x10000

// what SCSIOP_READ_CAPACITY gives, big-endian
struct MuCapacity {
    ULONG last_block;
    USHORT page_blocks; // a page's blocks, or 0 for a unit that gives none
    USHORT block_size; // in bytes
};

static __inline USHORT mu_swap_ushort(USHORT value)
{
    USHORT swapped;
    ((UCHAR *)&swapped)[0] = ((UCHAR *)&value)[1];
    ((UCHAR *)&swapped)[1] = ((UCHAR *)&value)[0];
    return swapped;
}

#define DEFAULT_PAGE_SIZE 0x2000 // for a unit that gives no page
// reads and writes keep only the low 32 bits of an offset
#define MU_SIZE_MAX 0x100000000

// the capacity command's routine, which answers the query it was read for. a
// capacity refused is read again for the next query
void __stdcall mu_capacity_complete(MuInstance *instance, NTSTATUS status)
{
    MuCapacity *capacity = (MuCapacity *)instance->command.transfer.buffer;
    IRP *irp = instance->irp;
    IO_STACK_LOCATION *stack = irp->CurrentStackLocation;
    if (NT_ERROR(status)) {
        irp->IoStatus.Information = 0;
        instance->irp->IoStatus.Status = status;
    } else {
        ULONG block_size = mu_swap_ushort(capacity->block_size);
        ULONG page_size = mu_swap_ushort(capacity->page_blocks) * block_size;
        ULONG blocks = mu_swap_ulong(capacity->last_block) + 1;
        ULONGLONG size = (ULONGLONG)blocks * block_size;
        if (!page_size) {
            page_size = DEFAULT_PAGE_SIZE;
        }
        // @bug logic: size is not tested for whole pages. when the last page
        // is cut short, a write into it reads and writes past the unit's last
        // block
        if (!mu_is_power_of_two(block_size) || block_size > MU_SECTOR_SIZE ||
            page_size > MU_PAGE_SIZE_MAX || page_size % MU_SECTOR_SIZE ||
            !blocks || size < page_size || size > MU_SIZE_MAX) {
            irp->IoStatus.Information = 0;
            instance->irp->IoStatus.Status = STATUS_UNRECOGNIZED_VOLUME;
        } else {
            instance->size.QuadPart = size;
            instance->page_size = page_size;
            instance->block_shift = mu_lowest_bit_index(block_size);
            instance->geometry.MediaType = FixedMedia;
            instance->geometry.Cylinders.QuadPart = size / page_size;
            instance->geometry.TracksPerCylinder = 1;
            instance->geometry.SectorsPerTrack = page_size / MU_SECTOR_SIZE;
            instance->geometry.BytesPerSector = MU_SECTOR_SIZE;
            switch (stack->Parameters.DeviceIoControl.IoControlCode) {
            case IOCTL_DISK_GET_DRIVE_GEOMETRY:
                *(DISK_GEOMETRY *)irp->UserBuffer = instance->geometry;
                instance->irp->IoStatus.Information = sizeof(DISK_GEOMETRY);
                instance->irp->IoStatus.Status = STATUS_SUCCESS;
                break;
            case IOCTL_DISK_GET_PARTITION_INFO: {
                PARTITION_INFORMATION *partition =
                    (PARTITION_INFORMATION *)irp->UserBuffer;
                memset(partition, 0, sizeof(PARTITION_INFORMATION));
                partition->PartitionLength = instance->size;
                partition->RecognizedPartition = TRUE;
                instance->irp->IoStatus.Information =
                    sizeof(PARTITION_INFORMATION);
                instance->irp->IoStatus.Status = STATUS_SUCCESS;
                break;
            }
            }
        }
    }
    ExFreePool(capacity);
    IofCompleteRequest(instance->irp, IO_NO_INCREMENT);
    IoStartNextPacket(instance->device_object);
}

void __fastcall mu_verify(MuInstance *instance, IRP *irp)
{
    VERIFY_INFORMATION *verify =
        (VERIFY_INFORMATION *)
            irp->CurrentStackLocation->Parameters.DeviceIoControl.InputBuffer;
    MuCommand *command = &instance->command;
    // @hack redundant: the operation code, which the memset below clears
    command->wrapper.CBWCB.operation_code = SCSIOP_VERIFY;
    ULONG block =
        (ULONG)(verify->StartingOffset.QuadPart >> instance->block_shift);
    ULONG blocks = verify->Length >> instance->block_shift;
    command->transfer.buffer = 0;
    command->transfer.length = 0;
    command->complete = mu_finish_request;
    // @bug arithmetic: the timeout is 0 for a verify under a span, so
    // mu_timer_dpc cancels the status read as it is sent, and the verify fails
    // once its retries are spent. the cut to 16 bits leaves a verify of 656
    // spans or more too short a timeout too, down to 0 just past 1, 2 and 3
    // GB
    command->timeout =
        (USHORT)(verify->Length / VERIFY_SPAN * VERIFY_SPAN_TIMEOUT);
    command->direction = MU_DATA_NONE;
    command->retries = COMMAND_RETRIES;
    memset(&command->wrapper.CBWCB, 0, sizeof(command->wrapper.CBWCB));
    command->wrapper.CBWCB.operation_code = SCSIOP_VERIFY;
    command->wrapper.CBWCB.logical_block = mu_swap_ulong(block);
    // @bug arithmetic: only the low 16 bits of the block count are sent, so a
    // verify of 65536 blocks or more leaves some unverified
    command->wrapper.CBWCB.transfer_blocks = mu_swap_ushort((USHORT)blocks);
    mu_start_command(instance);
}

#define MARKER_WORDS (sizeof(CORRUPT_MARKER_TEXT) / sizeof(ULONG))
// what each word of a marker is overwritten with in the data read
#define MARKER_OVERWRITE 'LIAF'
// sentinel for a page that is already writable
#define PROTECTION_KEPT 0xffffffff

// the read's routine, which fails the read when a sector begins with the
// corrupt marker. the buffer's page may be read-only, and is made writable
// while the marker is overwritten
void __stdcall mu_read_complete(MuInstance *instance, NTSTATUS status)
{
    ULONG *sector = (ULONG *)instance->command.transfer.buffer;
    ULONG *end = (ULONG *)((UCHAR *)sector + instance->command.transfer.length);
    for (; sector < end; sector += MU_SECTOR_SIZE / sizeof(ULONG)) {
        ULONG index = 0;
        while (sector[index] == ((const ULONG *)CORRUPT_MARKER_TEXT)[index]) {
            if (++index == MARKER_WORDS) {
                ULONG protect = MmQueryAddressProtect(sector);
                ULONG writable = PROTECTION_KEPT;
                if (NT_SUCCESS(status)) {
                    status = STATUS_DATA_ERROR;
                }
                if (PAGE_READONLY ==
                    (protect & (PAGE_READONLY | PAGE_READWRITE))) {
                    writable = (protect & ~PAGE_READONLY) | PAGE_READWRITE;
                    MmSetAddressProtect(sector, sizeof(CORRUPT_MARKER_TEXT),
                                        writable);
                }
                while (index) {
                    sector[--index] = MARKER_OVERWRITE;
                }
                if (writable != PROTECTION_KEPT) {
                    MmSetAddressProtect(sector, sizeof(CORRUPT_MARKER_TEXT),
                                        protect);
                }
                break;
            }
        }
    }
    mu_finish_request(instance, status);
}

// the routine of each stage of a write with a head or a tail. it sends the next
// stage's command, or ends the write and passes the page buffer on. sectors
// that the unit can't read are marked corrupt, and the write goes on
void __stdcall mu_write_parts_continue(MuInstance *instance, NTSTATUS status)
{
    ULONG stage = instance->flags & MU_STAGE;
    IRP *irp = instance->irp;
    IO_STACK_LOCATION *stack = irp->CurrentStackLocation;
    if (NT_SUCCESS(status)) {
        stage += MU_STAGE_INCREMENT;
        if (stage == MU_STAGE_READ_HEAD && !(instance->flags & MU_WRITE_HEAD)) {
            stage = MU_STAGE_READ_TAIL;
        }
        if (stage == MU_STAGE_READ_TAIL && !(instance->flags & MU_WRITE_TAIL)) {
            stage = MU_STAGE_END;
        }
    } else if ((stage == MU_STAGE_READ_HEAD || stage == MU_STAGE_READ_TAIL) &&
               status == STATUS_DATA_ERROR) {
        mu_mark_corrupt(&instance->command.transfer);
        status = STATUS_SUCCESS;
        stage += MU_STAGE_INCREMENT;
    } else {
        stage = MU_STAGE_END;
    }
    instance->flags = (instance->flags & ~MU_STAGE) | stage;
    MuCommand *command = &instance->command;
    ULONG offset;
    switch (stage) {
    case MU_STAGE_READ_HEAD:
        command->transfer.buffer = mu_driver.page_buffer;
        command->transfer.length = instance->page_size - instance->head;
        command->direction = MU_DATA_IN;
        command->wrapper.CBWCB.operation_code = SCSIOP_READ;
        offset = stack->Parameters.Read.ByteOffset.LowPart -
                 command->transfer.length;
        break;
    case MU_STAGE_WRITE_HEAD:
        // the read left its length in transfer.length, which is where the write
        // begins in the page
        command->split_start = command->transfer.length;
        command->direction = MU_DATA_OUT | MU_DATA_SPLIT;
        command->split_end = instance->page_size;
        command->transfer.buffer = stack->Parameters.Read.CacheBuffer;
        command->transfer.length = instance->page_size;
        command->wrapper.CBWCB.operation_code = SCSIOP_WRITE;
        offset =
            stack->Parameters.Read.ByteOffset.LowPart - command->split_start;
        break;
    case MU_STAGE_READ_TAIL:
        command->transfer.buffer = mu_driver.page_buffer;
        command->transfer.length = instance->page_size - instance->tail;
        command->direction = MU_DATA_IN;
        command->wrapper.CBWCB.operation_code = SCSIOP_READ;
        offset = stack->Parameters.Read.ByteOffset.LowPart +
                 stack->Parameters.Read.Length;
        break;
    case MU_STAGE_WRITE_TAIL:
        command->split_start = 0;
        command->direction = MU_DATA_OUT | MU_DATA_SPLIT;
        command->split_end = instance->tail;
        command->wrapper.CBWCB.operation_code = SCSIOP_WRITE;
        command->transfer.buffer = stack->Parameters.Read.CacheBuffer +
                                   stack->Parameters.Read.Length -
                                   instance->tail;
        command->transfer.length = instance->page_size;
        offset = stack->Parameters.Read.ByteOffset.LowPart +
                 stack->Parameters.Read.Length - instance->tail;
        break;
    case MU_STAGE_END:
        instance->flags &= ~MU_STAGE;
        RemoveEntryList(mu_driver.page_buffer_queue.Flink);
        irp->IoStatus.Information = stack->Parameters.Read.Length;
        irp->IoStatus.Status = status;
        IofCompleteRequest(irp, IO_NO_INCREMENT);
        mu_pass_page_buffer();
        IoStartNextPacket(instance->device_object);
        return;
    default:
        return;
    }
    command->wrapper.CBWCB.logical_block =
        mu_swap_ulong(offset >> instance->block_shift);
    command->wrapper.CBWCB.transfer_blocks = mu_swap_ushort(
        (USHORT)(command->transfer.length >> instance->block_shift));
    mu_start_command(instance);
}

// as mu_write_parts_continue, for a write within one page
void __stdcall mu_write_within_page_continue(MuInstance *instance,
                                             NTSTATUS status)
{
    IRP *irp = instance->irp;
    IO_STACK_LOCATION *stack = irp->CurrentStackLocation;
    ULONG stage = instance->flags & MU_STAGE;
    if (NT_SUCCESS(status)) {
        stage += MU_STAGE_INCREMENT;
    } else if ((stage == MU_STAGE_READ_BEFORE ||
                stage == MU_STAGE_READ_AFTER) &&
               status == STATUS_DATA_ERROR) {
        mu_mark_corrupt(&instance->command.transfer);
        status = STATUS_SUCCESS;
        stage += MU_STAGE_INCREMENT;
    } else {
        stage = MU_STAGE_WITHIN_END;
    }
    instance->flags = (instance->flags & ~MU_STAGE) | stage;
    MuCommand *command = &instance->command;
    ULONG offset;
    switch (stage) {
    case MU_STAGE_READ_BEFORE:
        command->direction = MU_DATA_IN;
        command->wrapper.CBWCB.operation_code = SCSIOP_READ;
        command->transfer.buffer = mu_driver.page_buffer;
        command->transfer.length = instance->page_size - instance->head;
        offset = stack->Parameters.Read.ByteOffset.LowPart -
                 command->transfer.length;
        break;
    case MU_STAGE_READ_AFTER:
        // the read before left its length in transfer.length
        command->transfer.buffer =
            mu_driver.page_buffer + command->transfer.length;
        command->transfer.length = instance->after;
        offset = stack->Parameters.Read.ByteOffset.LowPart +
                 stack->Parameters.Read.Length;
        break;
    case MU_STAGE_WRITE_PAGE:
        command->wrapper.CBWCB.operation_code = SCSIOP_WRITE;
        command->direction = MU_DATA_OUT | MU_DATA_SPLIT;
        command->split_start = instance->page_size - instance->head;
        command->split_end = instance->page_size - instance->after;
        command->transfer.buffer = stack->Parameters.Read.CacheBuffer;
        command->transfer.length = instance->page_size;
        offset =
            stack->Parameters.Read.ByteOffset.LowPart - command->split_start;
        break;
    case MU_STAGE_WITHIN_END:
        instance->flags &= ~MU_STAGE;
        RemoveEntryList(mu_driver.page_buffer_queue.Flink);
        irp->IoStatus.Information = stack->Parameters.Read.Length;
        irp->IoStatus.Status = status;
        IofCompleteRequest(irp, IO_NO_INCREMENT);
        mu_pass_page_buffer();
        IoStartNextPacket(instance->device_object);
        return;
    default:
        return;
    }
    command->wrapper.CBWCB.logical_block =
        mu_swap_ulong(offset >> instance->block_shift);
    command->wrapper.CBWCB.transfer_blocks = mu_swap_ushort(
        (USHORT)(command->transfer.length >> instance->block_shift));
    mu_start_command(instance);
}

// read the unit's capacity for irp, which mu_capacity_complete then answers. it
// returns STATUS_PENDING, or an error when the caller must complete irp
NTSTATUS __fastcall mu_read_capacity(MuInstance *instance, IRP *irp)
{
    MuCapacity *capacity =
        (MuCapacity *)ExAllocatePoolWithTag(sizeof(MuCapacity), MU_POOL_TAG);
    if (!capacity) {
        instance->irp->IoStatus.Information = 0;
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    instance->command.transfer.buffer = (UCHAR *)capacity;
    instance->command.transfer.length = sizeof(MuCapacity);
    instance->command.complete = mu_capacity_complete;
    instance->command.timeout = CAPACITY_TIMEOUT;
    instance->command.retries = COMMAND_RETRIES;
    instance->command.direction = MU_DATA_IN;
    memset(&instance->command.wrapper.CBWCB, 0,
           sizeof(instance->command.wrapper.CBWCB));
    instance->command.wrapper.CBWCB.operation_code = SCSIOP_READ_CAPACITY;
    mu_start_command(instance);
    return STATUS_PENDING;
}

// after writing all whole pages, start the partial-page writes. a request with
// no whole pages calls this directly. if another write owns the page buffer,
// mu_pass_page_buffer starts the pending work later
void __stdcall mu_write_parts_begin(MuInstance *instance, NTSTATUS status)
{
    IRP *irp = instance->irp;
    instance->flags &= ~MU_STAGE;
    if (NT_ERROR(status)) {
        irp->IoStatus.Information = 0;
        irp->IoStatus.Status = status;
        IofCompleteRequest(irp, IO_NO_INCREMENT);
        IoStartNextPacket(instance->device_object);
        return;
    }
    MuCommand *command = &instance->command;
    memset(&command->wrapper.CBWCB, 0, sizeof(command->wrapper.CBWCB));
    command->timeout = READ_WRITE_TIMEOUT;
    // @bug logic: the stages share this count, and none sets it again. a read
    // stage that ends with STATUS_DATA_ERROR leaves it at 255, so the stage
    // after it may be retried 255 times
    command->retries = COMMAND_RETRIES;
    if (instance->flags & MU_WRITE_WITHIN) {
        command->complete = mu_write_within_page_continue;
    } else {
        command->complete = mu_write_parts_continue;
    }
    instance->flags |= MU_STAGE_QUEUED;
    if (IsListEmpty(&mu_driver.page_buffer_queue)) {
        InsertHeadList(&mu_driver.page_buffer_queue, &irp->ListEntry);
        command->complete(instance, STATUS_SUCCESS);
    } else {
        InsertTailList(&mu_driver.page_buffer_queue, &irp->ListEntry);
    }
}

void __stdcall mu_device_control(MuInstance *instance, IRP *irp)
{
    NTSTATUS status;
    switch (
        irp->CurrentStackLocation->Parameters.DeviceIoControl.IoControlCode) {
    case IOCTL_DISK_GET_DRIVE_GEOMETRY: {
        DISK_GEOMETRY *geometry = (DISK_GEOMETRY *)irp->UserBuffer;
        if (!instance->size.QuadPart) {
            status = mu_read_capacity(instance, irp);
        } else {
            status = STATUS_SUCCESS;
            *geometry = instance->geometry;
            irp->IoStatus.Information = sizeof(DISK_GEOMETRY);
        }
        break;
    }
    case IOCTL_DISK_VERIFY:
        mu_verify(instance, irp);
        return;
    case IOCTL_DISK_GET_PARTITION_INFO: {
        PARTITION_INFORMATION *partition =
            (PARTITION_INFORMATION *)irp->UserBuffer;
        memset(partition, 0, sizeof(PARTITION_INFORMATION));
        if (!instance->size.QuadPart) {
            status = mu_read_capacity(instance, irp);
        } else {
            partition->PartitionLength = instance->size;
            partition->RecognizedPartition = TRUE;
            irp->IoStatus.Information = sizeof(PARTITION_INFORMATION);
            status = STATUS_SUCCESS;
        }
        break;
    }
    default:
        irp->IoStatus.Information = 0;
        status = STATUS_INVALID_DEVICE_REQUEST;
        break;
    }
    if (status != STATUS_PENDING) {
        irp->IoStatus.Status = status;
        IofCompleteRequest(irp, IO_NO_INCREMENT);
        IoStartNextPacket(instance->device_object);
    }
}

void __fastcall mu_read_write(MuInstance *instance, IRP *irp)
{
    UCHAR *buffer = 0; // stays null for a request that ends here
    IO_STACK_LOCATION *stack = irp->CurrentStackLocation;
    ULONG offset = stack->Parameters.Read.ByteOffset.LowPart;
    ULONG length = stack->Parameters.Read.Length;
    if (offset % MU_SECTOR_SIZE || length % MU_SECTOR_SIZE ||
        stack->Parameters.Read.ByteOffset.QuadPart + length >
            instance->size.QuadPart) {
        irp->IoStatus.Status = STATUS_INVALID_PARAMETER;
    } else if (!length) {
        irp->IoStatus.Status = STATUS_SUCCESS;
    } else {
        if (stack->Flags & SL_FSCACHE_REQUEST) {
            buffer = stack->Parameters.Read.CacheBuffer;
        } else {
            buffer =
                (UCHAR *)irp->UserBuffer + stack->Parameters.Read.BufferOffset;
        }
        stack->Parameters.Read.CacheBuffer = buffer;
    }
    if (!buffer) {
        irp->IoStatus.Information = 0;
        IofCompleteRequest(irp, IO_NO_INCREMENT);
        IoStartNextPacket(instance->device_object);
        return;
    }
    memset(&instance->command.wrapper.CBWCB, 0,
           sizeof(instance->command.wrapper.CBWCB));
    if (stack->MajorFunction == IRP_MJ_WRITE) {
        ULONG page_size = instance->page_size;
        ULONG before = offset % page_size;
        instance->flags &= ~MU_WRITE_PARTS;
        if (before) {
            ULONG head = page_size - before;
            instance->head = head;
            if (head > length) {
                instance->flags |= MU_WRITE_WITHIN;
                instance->after = head - length;
                mu_write_parts_begin(instance, STATUS_SUCCESS);
                return;
            }
            offset += head;
            buffer += head;
            length -= head;
            instance->flags |= MU_WRITE_HEAD;
        }
        ULONG tail = length % page_size;
        if (tail) {
            instance->tail = tail;
            length -= tail;
            instance->flags |= MU_WRITE_TAIL;
        }
        if (!length) {
            mu_write_parts_begin(instance, STATUS_SUCCESS);
            return;
        }
        if (instance->flags & MU_WRITE_PARTS) {
            instance->command.complete = mu_write_parts_begin;
        } else {
            instance->command.complete = mu_finish_request;
        }
        instance->command.direction = MU_DATA_OUT;
        instance->command.wrapper.CBWCB.operation_code = SCSIOP_WRITE;
    } else {
        instance->command.complete = mu_read_complete;
        instance->command.direction = MU_DATA_IN;
        instance->command.wrapper.CBWCB.operation_code = SCSIOP_READ;
    }
    ULONG shift = instance->block_shift;
    instance->command.transfer.buffer = buffer;
    instance->command.transfer.length = length;
    instance->command.timeout = READ_WRITE_TIMEOUT;
    instance->command.retries = COMMAND_RETRIES;
    instance->command.wrapper.CBWCB.logical_block =
        mu_swap_ulong(offset >> shift);
    instance->command.wrapper.CBWCB.transfer_blocks =
        mu_swap_ushort((USHORT)(length >> shift));
    mu_start_command(instance);
}

void __stdcall mu_start_io(DEVICE_OBJECT *device, IRP *irp)
{
    MuInstance *instance = (MuInstance *)device->DeviceExtension;
    IO_STACK_LOCATION *stack = irp->CurrentStackLocation;
    if (HalIsResetOrShutdownPending()) {
        irp->IoStatus.Status = STATUS_REQUEST_ABORTED;
        IofCompleteRequest(irp, IO_NO_INCREMENT);
        IoStartNextPacket(device);
        return;
    }
    stack->DeviceObject = device;
    instance->irp = irp;
    // @bug logic: an IRP_MJ_INTERNAL_DEVICE_CONTROL, which mu_dispatch queues
    // too, has no case. it is never completed, and no later request of the
    // device starts
    switch (stack->MajorFunction) {
    case IRP_MJ_WRITE:
        IoMarkIrpMustComplete(irp);
    case IRP_MJ_READ:
        mu_read_write(instance, irp);
        break;
    case IRP_MJ_DEVICE_CONTROL:
        mu_device_control(instance, irp);
        break;
    }
}
