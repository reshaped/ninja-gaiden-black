// each isochronous endpoint cycles through a ring of transfer descriptors. the
// game never opens one
#ifndef XPP_OHCD_ISOCHRONOUS_H
#define XPP_OHCD_ISOCHRONOUS_H
#include <xboxkrnl.h>

#include "xpp/ohcd/controller.h"
#include "xpp/urb.h"

#ifdef __cplusplus
extern "C" {
#endif

// what isochronous_queue.request points at. the queue copies it, but buffer
// must last until complete runs, or on a continuous endpoint until its close
// ends
typedef struct OhcdIsochronousRequest {
    ULONG frames; // 1 to OHCI_ISOCHRONOUS_FRAMES
    UCHAR *buffer; // the frames' data, end to end, within two pages
    USHORT lengths[OHCI_ISOCHRONOUS_FRAMES]; // each frame's, in bytes
    OhcdIsochronousComplete complete; // must not be null
    void *context;
} OhcdIsochronousRequest;

// each carries out a request for ohcd_submit_request, and returns its status

// open an endpoint, which is not served until it is started. when it returns
// USBD_STATUS_NO_MEMORY or USBD_STATUS_NO_BANDWIDTH, none is open
ULONG __fastcall ohcd_open_isochronous(OhcdController *controller, Urb *urb);
// close an endpoint. it returns USBD_STATUS_PENDING, and the request ends
// later. what is still queued on the endpoint is dropped, and its routines
// never run
ULONG __fastcall ohcd_close_isochronous(OhcdController *controller, Urb *urb);

// the queue, the start and the stop each run urb->complete, and then
// ohcd_submit_request runs it again

// queue a request, after those queued before it. it returns
// USBD_STATUS_RING_FULL when the ring has no room
ULONG __fastcall ohcd_queue_isochronous(OhcdController *controller, Urb *urb);
// start an endpoint at isochronous_start.frame, from 1 to 1025 frames ahead. a
// continuous one must have its ring full. started with nothing queued, it runs
// its first request late, by a ring's worth of frames. the call may wait a
// millisecond, so make it below DISPATCH_LEVEL. by a shipped bug, a start less
// than two frames after a stop may change requests that the controller still
// carries out
ULONG __fastcall ohcd_start_isochronous(OhcdController *controller, Urb *urb);
// stop a started endpoint, whose requests stay queued
ULONG __fastcall ohcd_stop_isochronous(OhcdController *controller, Urb *urb);

#ifdef __cplusplus
}
#endif

#endif
