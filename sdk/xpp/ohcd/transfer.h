// control, bulk and interrupt transfers stay queued until descriptors are
// available for every packet
#ifndef XPP_OHCD_TRANSFER_H
#define XPP_OHCD_TRANSFER_H
#include <xboxkrnl.h>

#include "xpp/ohcd/controller.h"
#include "xpp/ohcd/descriptor.h"
#include "xpp/urb.h"

#ifdef __cplusplus
extern "C" {
#endif

// start the transfers that wait, oldest first, while there are descriptors for
// them. call these at DISPATCH_LEVEL
void __fastcall ohcd_start_interrupt_transfers(OhcdController *controller,
                                               OhcdEndpoint *endpoint);
void __fastcall ohcd_start_bulk_transfers(OhcdController *controller);
void __fastcall ohcd_start_control_transfers(OhcdController *controller);
// queue a transfer, and return USBD_STATUS_PENDING. a failure queues nothing.
// it is USBD_STATUS_REQUEST_TOO_LARGE when the transfer needs more descriptors
// than its list, or its interrupt endpoint, may ever hold. on an isochronous
// endpoint it is USBD_STATUS_REQUEST_FAILED
ULONG __fastcall ohcd_queue_transfer(OhcdController *controller, Urb *urb);

#ifdef __cplusplus
}
#endif

#endif
