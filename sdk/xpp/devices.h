// connected ports by device type. xinput.h declares the public calls
#ifndef XPP_DEVICES_H
#define XPP_DEVICES_H
#include <xboxkrnl.h>
#include <xinput.h>

#ifdef __cplusplus
extern "C" {
#endif

// mark a device of type as connected to port, or as removed from it when
// connected is FALSE. port is 0 to 3, plus XPP_PORT_BOTTOM_SLOT for a bottom
// slot. call it at DISPATCH_LEVEL
void __stdcall xpp_set_device_connected(XPP_DEVICE_TYPE *type, ULONG port,
                                        BOOLEAN connected);
// return the ports that have a device of type. the title's next
// XGetDeviceChanges still reports every change. *reported gets the ports that
// the title was last told of. *reinserted gets those whose device has been
// taken out and put back since then. either may be null
ULONG __stdcall xpp_peek_devices(XPP_DEVICE_TYPE *type, ULONG *reported,
                                 ULONG *reinserted);

#ifdef __cplusplus
}
#endif

#endif
