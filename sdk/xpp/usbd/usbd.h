// C entry points for XInitDevices and the host controller driver
#ifndef XPP_USBD_USBD_H
#define XPP_USBD_USBD_H
#include <xboxkrnl.h>
#include <xinput.h>

#include "xpp/urb.h"

struct OhcdResources;

#ifdef __cplusplus
extern "C" {
#endif

// initialize the USB stack for XInitDevices
void __stdcall usbd_init_devices(ULONG count,
                                 XDEVICE_PREALLOC_TYPE *preallocations);
// allocate size bytes for the controller extension and call
// ohcd_start_controller. allocation failure leaves the controller unregistered
void __stdcall usbd_add_host_controller(struct OhcdResources *resources,
                                        ULONG size);
// report a root hub connection or removal at DISPATCH_LEVEL. controller points
// to the host controller extension. ports start at 1. remove the previous
// device before reporting a new connection on the same port
void __stdcall usbd_root_port_connected(void *controller, UCHAR port);
void __stdcall usbd_root_port_removed(void *controller, UCHAR port);
// call the completion routine if present. the caller sets urb->status first
void __stdcall usbd_complete_request(Urb *urb);
// maximum bit times per packet including overhead and bit stuffing. control and
// bulk endpoints return 0
ULONG __stdcall usbd_bandwidth(USHORT max_packet, UCHAR type,
                               BOOLEAN low_speed);

#ifdef __cplusplus
}
#endif

#endif
