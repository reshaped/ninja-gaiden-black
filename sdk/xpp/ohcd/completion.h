// deferred work from the host controller interrupt
#ifndef XPP_OHCD_COMPLETION_H
#define XPP_OHCD_COMPLETION_H
#include <xboxkrnl.h>

#include "xpp/ohcd/controller.h"

#ifdef __cplusplus
extern "C" {
#endif

// the deferred call that ohcd_interrupt queues. it ends the transfers that the
// controller is done with, and finishes the cancels, aborts and closes whose
// endpoints have paused. it handles the root hub's changes, then enables the
// controller's interrupts again
void __stdcall ohcd_dpc(KDPC *dpc, OhcdController *controller, void *argument_1,
                        void *argument_2);

#ifdef __cplusplus
}
#endif

#endif
