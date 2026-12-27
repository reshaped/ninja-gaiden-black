// host controller endpoint lists, interrupts and frame counter
#ifndef XPP_OHCD_SCHEDULE_H
#define XPP_OHCD_SCHEDULE_H
#include <xboxkrnl.h>

#include "xpp/ohcd/controller.h"
#include "xpp/ohcd/descriptor.h"

#ifdef __cplusplus
extern "C" {
#endif

// put a control or bulk endpoint on its list
void __fastcall ohcd_link_endpoint(OhcdController *controller,
                                   OhcdEndpoint *endpoint);
// take a control or bulk endpoint off its list, on which it must be
void __fastcall ohcd_unlink_endpoint(OhcdController *controller,
                                     OhcdEndpoint *endpoint);
// put a periodic endpoint on the schedule, or return USBD_STATUS_NO_BANDWIDTH
// when the frames have no room. an isochronous endpoint is served in every
// frame. an interrupt one is served at its interval, rounded down to a power of
// 2 up to 32. the interval must be at least 1
ULONG __fastcall ohcd_schedule_endpoint(OhcdController *controller,
                                        OhcdEndpoint *endpoint);
// take a periodic endpoint off its node, on which it must be
void __fastcall ohcd_unschedule_endpoint(OhcdController *controller,
                                         OhcdEndpoint *endpoint);
// the controller's interrupt service routine. it leaves most causes to
// ohcd_dpc, which enables the controller's interrupts again. it returns FALSE
// for an interrupt that is not the controller's
BOOLEAN __stdcall ohcd_interrupt(void *interrupt, OhcdController *controller);
// return the frame number, in 32 bits
ULONG __fastcall ohcd_get_frame(OhcdController *controller);
// keep the frames in time with the audio processor's sample clock, by a bit
// time more or less in the frame interval. ohcd_dpc calls it each time
void __fastcall ohcd_sync_frames(OhcdController *controller);

#ifdef __cplusplus
}
#endif

#endif
