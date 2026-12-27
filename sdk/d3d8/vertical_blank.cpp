// synchronization with the next vertical blank

#include <d3d8.h>
#include <xboxkrnl.h>
#include "d3d8/device.h"
#include "d3d8/gpu/gpu.h"
#include "d3d8/section.h"

void D3DDevice_BlockUntilVerticalBlank()
{
    D3DDevice *device = D3D__pDevice;
    device->gpu.blank_event.Header.SignalState = 0;
    KeWaitForSingleObject(&device->gpu.blank_event, UserRequest, UserMode, 0,
                          0);
}
