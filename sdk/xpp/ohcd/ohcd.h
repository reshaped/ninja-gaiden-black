// interface between the USB stack and the Xbox OHCI host controller driver
#ifndef XPP_OHCD_OHCD_H
#define XPP_OHCD_OHCD_H
#include <xboxkrnl.h>

#include "xpp/urb.h"

struct OhcdResources;

// how many of each the pools hold
typedef struct OhcdPoolSizes {
    ULONG endpoints; // control, bulk and interrupt endpoints
    ULONG isochronous_endpoints;
    ULONG transfer_descriptors;
    // base number of transfer descriptors that requests on each list may hold
    // at once. ohcd_init_pools then adds a share of the spare ones for the list
    UCHAR control_descriptors;
    UCHAR bulk_descriptors;
    UCHAR isochronous_descriptors; // for each isochronous endpoint
    UCHAR pad_f;
} OhcdPoolSizes;

// called at DISPATCH_LEVEL as a port's reset ends. status is
// USBD_STATUS_SUCCESS, USBD_STATUS_LOW_SPEED for a low-speed device, or
// USBD_STATUS_REQUEST_FAILED for a reset not ended in 100 ms
typedef void(__stdcall *OhcdResetComplete)(ULONG status, void *context);

#ifdef __cplusplus
extern "C" {
#endif

// make the pools, before any other call here. sizes->transfer_descriptors gets
// the number made, which may be more than it asked for. the control and bulk
// lists share the spare ones. a failed allocation is not tested for
void __stdcall ohcd_init_pools(OhcdPoolSizes *sizes);
// hand the console's controller to usbd_add_host_controller, unless
// XboxHardwareInfo.McpRevision is 0xa1
void __stdcall ohcd_start_controllers(void);

// extension is the OhcdController that the USB driver allocates, knowing only
// its size. it must be all zeros before ohcd_start_controller. root hub ports
// count from 1

// start the controller, and tell the USB driver of the devices on its root hub.
// number counts the controllers from 1, and resources is what
// usbd_add_host_controller was given. it may wait, with no limit, for the
// firmware to give the controller up. it returns STATUS_SUCCESS
NTSTATUS __stdcall ohcd_start_controller(void *extension, UCHAR number,
                                         struct OhcdResources *resources);
// carry out a request, and return its status. when that is pending, by
// USBD_PENDING, the request ends later. otherwise it has ended, and its routine
// has run. by a shipped bug, it has run twice where the request queues, starts
// or stops isochronous transfers
ULONG __stdcall ohcd_submit_request(void *extension, Urb *urb);
// cancel a transfer. it must not have ended, or the call frees a descriptor
// that the endpoint still uses. it returns USBD_STATUS_SUCCESS when the
// transfer has ended by its return, or USBD_STATUS_CANCELING when the transfer
// ends later. the transfer's status is USBD_STATUS_CANCELED, unless the
// controller ends it first
ULONG __stdcall ohcd_cancel_request(void *extension, Urb *urb);

// these two may each lose a port change that the driver has yet to read

// reset a root hub port. complete runs when a reset ends on any port. a second
// call before then replaces the first, whose complete never runs
void __stdcall ohcd_reset_root_port(void *extension, ULONG port,
                                    OhcdResetComplete complete, void *context);
// disable a root hub port
void __stdcall ohcd_disable_root_port(void *extension, ULONG port);

#ifdef __cplusplus
}
#endif

#endif
