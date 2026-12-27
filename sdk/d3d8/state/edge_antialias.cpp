// D3DRS_EDGEANTIALIAS applies to lines and polygons

#include "d3d8/device.h"
#include "d3d8/push_buffer.h"
#include "d3d8/section.h"
#include "d3d8/state.h"

#define NV097_SET_LINE_SMOOTH_ENABLE 0x320

void __stdcall D3DDevice_SetRenderState_EdgeAntiAlias(unsigned int value)
{
    D3DDevice *device = D3D__pDevice;
    PushWord *put = push_begin(device);
    device->put = command_write_two(
        put, PUSH_COMMAND(NV097_SET_LINE_SMOOTH_ENABLE, 2), value, value);
    D3D__RenderState[D3DRS_EDGEANTIALIAS] = value;
}
