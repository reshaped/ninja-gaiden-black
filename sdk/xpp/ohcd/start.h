// only XInitDevices starts the host controller driver
#ifndef XPP_OHCD_START_H
#define XPP_OHCD_START_H
#include <xboxkrnl.h>

#include "xpp/ohcd/controller.h"
#include "xpp/ohcd/ohcd.h"

#ifdef __cplusplus
extern "C" {
#endif

// make the pools, as ohcd.h says of ohcd_init_pools
void __fastcall ohcd_create_pools(OhcdPoolSizes *sizes);

// call these three once controller->registers is set

// set up a controller just reset, with empty lists, and set controller->limits.
// schedule.hcca must point at its communication area. HcFmInterval and
// HcControl are left to the caller
void __fastcall ohcd_init_registers(OhcdController *controller);
ULONG __stdcall ohcd_read_revision(OhcdController *controller);
// take the controller from the firmware, waiting with no limit until it lets
// go. a controller that the firmware doesn't own may be suspended, and is then
// resumed, which takes 20 ms. call it below DISPATCH_LEVEL
void __stdcall ohcd_take_ownership(OhcdController *controller);

#ifdef __cplusplus
}
#endif

#endif
