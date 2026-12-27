// XInitDevices and port masks by device type

#include <windef.h>
#include <xboxkrnl.h>
#include <xinput.h>
#include "xpp/devices.h"
#include "xpp/section.h"
#include "xpp/usbd/usbd.h"

void __stdcall xpp_set_device_connected(XPP_DEVICE_TYPE *type, ULONG port,
                                        BOOLEAN connected)
{
    ULONG bit = 1 << port;
    type->ChangeConnected |= bit;
    if (connected) {
        type->CurrentConnected |= bit;
    } else {
        type->CurrentConnected &= ~bit;
    }
}

ULONG __stdcall xpp_peek_devices(XPP_DEVICE_TYPE *type, ULONG *reported,
                                 ULONG *reinserted)
{
    KIRQL irql = KeRaiseIrqlToDpcLevel();
    ULONG devices = type->CurrentConnected;
    if (reported) {
        *reported = type->PreviousConnected;
    }
    if (reinserted) {
        *reinserted = type->ChangeConnected & type->PreviousConnected &
                      type->CurrentConnected;
    }
    KfLowerIrql(irql);
    return devices;
}

void __stdcall XInitDevices(DWORD count, XDEVICE_PREALLOC_TYPE *preallocations)
{
    usbd_init_devices(count, preallocations);
}

DWORD __stdcall XGetDevices(XPP_DEVICE_TYPE *type)
{
    KIRQL irql = KeRaiseIrqlToDpcLevel();
    DWORD devices = type->CurrentConnected;
    type->ChangeConnected = 0;
    type->PreviousConnected = devices;
    KfLowerIrql(irql);
    return devices;
}

BOOL __stdcall XGetDeviceChanges(XPP_DEVICE_TYPE *type, DWORD *insertions,
                                 DWORD *removals)
{
    KIRQL irql;
    DWORD reinserted;
    XPP_DEVICE_TYPE *device_type = type;
    // this test needs no raised IRQL. a port marked just after it stays marked
    // for the next call
    if (!device_type->ChangeConnected) {
        *insertions = 0;
        *removals = 0;
        return FALSE;
    }
    irql = KeRaiseIrqlToDpcLevel();
    *insertions =
        device_type->CurrentConnected & ~device_type->PreviousConnected;
    *removals = device_type->PreviousConnected & ~device_type->CurrentConnected;
    reinserted = device_type->ChangeConnected & device_type->PreviousConnected &
                 device_type->CurrentConnected;
    *removals |= reinserted;
    *insertions |= reinserted;
    device_type->ChangeConnected = 0;
    device_type->PreviousConnected = device_type->CurrentConnected;
    KfLowerIrql(irql);
    return (*insertions | *removals) != 0;
}
