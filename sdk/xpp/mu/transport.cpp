// each memory unit command consists of multiple USB requests. after a failure
// three recovery requests clear both bulk endpoints and reset the transport

#include <winnt.h>
#include <xboxkrnl.h>
#include "xboxkrnl/types.h"
#include "xpp/mu/mu.h"
#include "xpp/mu/transport.h"
#include "xpp/section.h"
#include "xpp/urb.h"
#include "xpp/usb.h"
#include "xpp/usbd/device.h"

// request timeouts in milliseconds. the status wrapper uses the command's
// timeout in units of 10 ms
#define COMMAND_BLOCK_WAIT 80
#define DATA_CHUNK_WAIT 150
#define RECOVERY_STEP_WAIT 100

void __fastcall mu_move_data(Urb *urb, MuInstance *instance);
void __stdcall mu_recovery_continue(Urb *urb, void *context);

void __stdcall mu_timer_dpc(KDPC *dpc, void *context, void *argument_1,
                            void *argument_2)
{
    MuInstance *instance = (MuInstance *)context;
    instance->flags &= ~MU_TIMER_SET;
    if (instance->flags & MU_URB_PENDING) {
        instance->slot->device->cancel_request(&instance->urb);
    }
    if (instance->flags & MU_DATA_URB_PENDING) {
        instance->slot->device->cancel_request(&instance->data_urb);
    }
}

// begin the recovery of the unit's command, which failed with status
void __fastcall mu_recovery_begin(MuInstance *instance, NTSTATUS status)
{
    MuSlot *slot = instance->slot;
    if (instance->flags & MU_TIMER_SET) {
        KeCancelTimer(&instance->timer);
        instance->flags &= ~MU_TIMER_SET;
    }
    if (instance->flags & MU_NOT_CONNECTED) {
        instance->command.complete(instance, STATUS_DEVICE_NOT_CONNECTED);
        return;
    }
    instance->flags |= MU_CLEARING_IN_HALT;
    instance->command.failure = status;
    instance->urb.size = URB_ENDPOINT_STATE_SIZE;
    instance->urb.function = URB_FUNCTION_SET_ENDPOINT_STATE;
    instance->urb.complete = 0;
    instance->urb.endpoint_handle = instance->bulk_in;
    instance->urb.endpoint_state = URB_ENDPOINT_RESET_TOGGLE;
    slot->device->submit_request(&instance->urb);
    instance->flags |= MU_TIMER_SET | MU_URB_PENDING;
    LARGE_INTEGER wait;
    wait.QuadPart = MS_FROM_NOW(RECOVERY_STEP_WAIT);
    KeSetTimer(&instance->timer, wait, &instance->dpc);
    URB_BUILD_CONTROL_TRANSFER(&instance->urb, 0, 0, 0, 0, FALSE,
                               mu_recovery_continue, instance);
    URB_BUILD_SETUP_PACKET(&instance->urb.transfer.setup,
                           USB_RECIPIENT_ENDPOINT, USB_REQUEST_CLEAR_FEATURE,
                           USB_FEATURE_ENDPOINT_HALT, slot->in_endpoint, 0);
    slot->device->submit_request(&instance->urb);
}

// the status wrapper's routine
void __stdcall mu_status_read(Urb *urb, void *context)
{
    MuInstance *instance = (MuInstance *)context;
    NTSTATUS status = STATUS_SUCCESS;
    if (instance->flags & MU_TIMER_SET) {
        KeCancelTimer(&instance->timer);
        instance->flags &= ~MU_TIMER_SET;
    }
    instance->flags &= ~MU_URB_PENDING;
    if (USBD_ERROR(urb->status)) {
        status = usbd_status_to_ntstatus(urb->status);
    }
    // @bug logic: the wrapper is tested even when its read failed. the buffer
    // then holds an earlier one, whose fields can replace the failure's status
    // with STATUS_UNSUCCESSFUL or STATUS_DATA_ERROR
    if (instance->command.status.dCSWSignature != MU_CSW_SIGNATURE) {
        status = STATUS_UNSUCCESSFUL;
    }
    if (instance->command.status.dCSWTag != instance->command.wrapper.dCBWTag) {
        status = STATUS_UNSUCCESSFUL;
    }
    if (instance->command.status.bCSWStatus == MU_CSW_PHASE_ERROR) {
        status = STATUS_UNSUCCESSFUL;
    }
    if (instance->command.status.bCSWStatus == MU_CSW_FAILED) {
        status = STATUS_DATA_ERROR;
    }
    if (NT_ERROR(status)) {
        mu_recovery_begin(instance, status);
    } else {
        instance->command.complete(instance, STATUS_SUCCESS);
    }
}

void __fastcall mu_read_status(MuInstance *instance)
{
    URB_BUILD_BULK_OR_INTERRUPT_TRANSFER(
        &instance->urb, instance->bulk_in, &instance->command.status,
        sizeof(MuCommandStatusWrapper), URB_DIRECTION_IN, FALSE, mu_status_read,
        instance);
    LARGE_INTEGER wait;
    wait.QuadPart = MS_FROM_NOW(instance->command.timeout * 10I64);
    KeSetTimer(&instance->timer, wait, &instance->dpc);
    instance->slot->device->submit_request(&instance->urb);
}

// the routine of the data's two requests. each takes the next chunk as it ends,
// and the last to end reads the status wrapper
void __stdcall mu_data_moved(Urb *urb, void *context)
{
    MuInstance *instance = (MuInstance *)context;
    if (instance->flags & MU_FAILING) {
        instance->flags &= ~MU_FAILING;
        ULONG failed_status;
        if (urb == &instance->urb) {
            failed_status = instance->data_urb.status;
        } else {
            failed_status = instance->urb.status;
        }
        instance->flags &= ~(MU_URB_PENDING | MU_DATA_URB_PENDING);
        mu_recovery_begin(instance, usbd_status_to_ntstatus(failed_status));
        return;
    }
    if (USBD_SUCCESS(urb->status) && !(instance->flags & MU_NOT_CONNECTED)) {
        if (instance->command.submitted < instance->command.transfer.length) {
            mu_move_data(urb, instance);
            return;
        }
        if (urb == &instance->urb) {
            instance->flags &= ~MU_URB_PENDING;
            if (instance->flags & MU_DATA_URB_PENDING) {
                return;
            }
        } else {
            instance->flags &= ~MU_DATA_URB_PENDING;
            if (instance->flags & MU_URB_PENDING) {
                return;
            }
        }
        instance->flags |= MU_URB_PENDING;
        mu_read_status(instance);
        return;
    }
    if (urb == &instance->urb) {
        instance->flags &= ~MU_URB_PENDING;
        if (instance->flags & MU_DATA_URB_PENDING) {
            instance->flags |= MU_FAILING;
            instance->slot->device->cancel_request(&instance->data_urb);
            return;
        }
    } else {
        instance->flags &= ~MU_DATA_URB_PENDING;
        if (instance->flags & MU_URB_PENDING) {
            instance->flags |= MU_FAILING;
            instance->slot->device->cancel_request(&instance->urb);
            return;
        }
    }
    mu_recovery_begin(instance, usbd_status_to_ntstatus(urb->status));
}

// hand the data's next chunk to urb, one of its two requests
void __fastcall mu_move_data(Urb *urb, MuInstance *instance)
{
    ULONG endpoint;
    UCHAR direction;
    if ((instance->command.direction & (MU_DATA_IN | MU_DATA_OUT)) ==
        MU_DATA_IN) {
        endpoint = instance->bulk_in;
        direction = URB_DIRECTION_IN;
    } else {
        endpoint = instance->bulk_out;
        direction = URB_DIRECTION_OUT;
    }
    UCHAR *buffer;
    if (instance->command.direction & MU_DATA_SPLIT) {
        if (instance->command.submitted < instance->command.split_start) {
            buffer = &mu_driver.page_buffer[instance->command.submitted];
        } else if (instance->command.submitted < instance->command.split_end) {
            buffer =
                instance->command.transfer.buffer +
                (instance->command.submitted - instance->command.split_start);
        } else {
            buffer = &mu_driver.page_buffer[instance->command.split_start -
                                            instance->command.split_end +
                                            instance->command.submitted];
        }
    } else {
        buffer =
            instance->command.transfer.buffer + instance->command.submitted;
    }
    ULONG length =
        instance->command.transfer.length - instance->command.submitted;
    if (length > MU_DATA_CHUNK) {
        length = MU_DATA_CHUNK;
    }
    instance->command.submitted += length;
    URB_BUILD_BULK_OR_INTERRUPT_TRANSFER(urb, endpoint, buffer, length,
                                         direction, FALSE, mu_data_moved,
                                         instance);
    LARGE_INTEGER wait;
    wait.QuadPart = MS_FROM_NOW(DATA_CHUNK_WAIT);
    KeSetTimer(&instance->timer, wait, &instance->dpc);
    instance->slot->device->submit_request(urb);
}

// the command block's routine
void __stdcall mu_command_sent(Urb *urb, void *context)
{
    MuInstance *instance = (MuInstance *)context;
    if (USBD_SUCCESS(urb->status) && !(instance->flags & MU_NOT_CONNECTED)) {
        if (instance->command.transfer.buffer) {
            instance->command.submitted = 0;
            mu_move_data(&instance->urb, instance);
            if (instance->command.submitted <
                instance->command.transfer.length) {
                instance->flags |= MU_DATA_URB_PENDING;
                mu_move_data(&instance->data_urb, instance);
            }
        } else {
            mu_read_status(instance);
        }
    } else {
        instance->flags &= ~MU_URB_PENDING;
        mu_recovery_begin(instance, usbd_status_to_ntstatus(urb->status));
    }
}

#define SCSI_COMMAND_LENGTH 10 // a MuScsiCommand's, less its padding

void __fastcall mu_send_command(MuInstance *instance)
{
    MuCommandBlockWrapper *wrapper = &instance->command.wrapper;
    wrapper->dCBWSignature = MU_CBW_SIGNATURE;
    wrapper->dCBWTag = (ULONG)instance->irp;
    wrapper->dCBWDataTransferLength = instance->command.transfer.length;
    wrapper->bmCBWFlags =
        instance->command.direction & MU_DATA_IN ? MU_CBW_DATA_IN : 0;
    wrapper->bCBWLUN = 0;
    wrapper->bCBWCBLength = SCSI_COMMAND_LENGTH;
    instance->flags |= MU_TIMER_SET;
    LARGE_INTEGER wait;
    wait.QuadPart = MS_FROM_NOW(COMMAND_BLOCK_WAIT);
    KeSetTimer(&instance->timer, wait, &instance->dpc);
    instance->flags |= MU_URB_PENDING;
    URB_BUILD_BULK_OR_INTERRUPT_TRANSFER(&instance->urb, instance->bulk_out,
                                         wrapper, sizeof(MuCommandBlockWrapper),
                                         URB_DIRECTION_OUT, FALSE,
                                         mu_command_sent, instance);
    instance->slot->device->submit_request(&instance->urb);
}

// the routine of each step of the recovery, which begins the next, or after the
// last sends the command again. a unit that fails a step is enumerated again
void __stdcall mu_recovery_continue(Urb *urb, void *context)
{
    MuInstance *instance = (MuInstance *)context;
    MuSlot *slot = instance->slot;
    ULONG step = instance->flags & MU_RECOVERY;
    instance->flags &= ~MU_URB_PENDING;
    if (instance->flags & MU_TIMER_SET) {
        KeCancelTimer(&instance->timer);
        instance->flags &= ~MU_TIMER_SET;
    }
    if (instance->flags & MU_NOT_CONNECTED) {
        instance->command.complete(instance, STATUS_DEVICE_NOT_CONNECTED);
        return;
    }
    if (USBD_ERROR(urb->status)) {
        instance->flags &= ~MU_RECOVERY;
        slot->device->reenumerate();
        instance->command.complete(instance, STATUS_DEVICE_NOT_CONNECTED);
        return;
    }
    switch (step) {
    case MU_CLEARING_IN_HALT:
        instance->flags =
            instance->flags & ~MU_CLEARING_IN_HALT | MU_CLEARING_OUT_HALT;
        instance->urb.size = URB_ENDPOINT_STATE_SIZE;
        instance->urb.function = URB_FUNCTION_SET_ENDPOINT_STATE;
        instance->urb.complete = 0;
        instance->urb.endpoint_handle = instance->bulk_out;
        instance->urb.endpoint_state = URB_ENDPOINT_RESET_TOGGLE;
        slot->device->submit_request(&instance->urb);
        URB_BUILD_CONTROL_TRANSFER(&instance->urb, 0, 0, 0, 0, FALSE,
                                   mu_recovery_continue, instance);
        URB_BUILD_SETUP_PACKET(
            &instance->urb.transfer.setup, USB_RECIPIENT_ENDPOINT,
            USB_REQUEST_CLEAR_FEATURE, USB_FEATURE_ENDPOINT_HALT,
            slot->out_endpoint, 0);
        break;
    case MU_CLEARING_OUT_HALT:
        instance->flags =
            instance->flags & ~MU_CLEARING_OUT_HALT | MU_RESETTING;
        URB_BUILD_CONTROL_TRANSFER(&instance->urb, 0, 0, 0, URB_DIRECTION_OUT,
                                   FALSE, mu_recovery_continue, instance);
        URB_BUILD_SETUP_PACKET(&instance->urb.transfer.setup,
                               USB_TYPE_CLASS | USB_RECIPIENT_INTERFACE,
                               MU_REQUEST_RESET, 0, slot->interface_number, 0);
        break;
    case MU_RESETTING:
        instance->flags &= ~MU_RESETTING;
        if (instance->command.retries--) {
            mu_send_command(instance);
        } else {
            instance->command.complete(instance, instance->command.failure);
        }
        return;
    default:
        return;
    }
    instance->flags |= MU_TIMER_SET | MU_URB_PENDING;
    LARGE_INTEGER wait;
    wait.QuadPart = MS_FROM_NOW(RECOVERY_STEP_WAIT);
    KeSetTimer(&instance->timer, wait, &instance->dpc);
    // @hack redundant: MU_URB_PENDING set again, which flags already holds
    instance->flags |= MU_URB_PENDING;
    slot->device->submit_request(&instance->urb);
}

void __fastcall mu_start_command(MuInstance *instance)
{
    KIRQL irql = KeRaiseIrqlToDpcLevel();
    if (instance->flags & MU_NOT_CONNECTED) {
        instance->command.complete(instance, STATUS_DEVICE_NOT_CONNECTED);
    } else {
        mu_send_command(instance);
    }
    KfLowerIrql(irql);
}
