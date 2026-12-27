// changing YUV mode rewrites the shared NV097_SET_CONTROL0 word

#include "d3d8/device.h"
#include "d3d8/push_buffer.h"
#include "d3d8/render_target.h"
#include "d3d8/section.h"
#include "d3d8/state.h"

void __stdcall D3DDevice_SetRenderState_YuvEnable(unsigned int value)
{
    D3DDevice *device = D3D__pDevice;
    D3D__RenderState[D3DRS_YUVENABLE] = value;
    PushWord *put = push_begin(device);
    device->put = control0_write(put, device);
}
