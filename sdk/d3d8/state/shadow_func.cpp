// the GPU numbers shadow comparisons from zero, starting with D3DCMP_NEVER

#include "d3d8/device.h"
#include "d3d8/push_buffer.h"
#include "d3d8/section.h"
#include "d3d8/state.h"

#define NV097_SET_SHADOW_DEPTH_FUNC 0x1e6c

void __stdcall D3DDevice_SetRenderState_ShadowFunc(unsigned int value)
{
    D3DDevice *device = D3D__pDevice;
    PushWord *put = push_begin(device);
    device->put =
        command_write(put, PUSH_COMMAND(NV097_SET_SHADOW_DEPTH_FUNC, 1),
                      value - D3DCMP_NEVER);
    D3D__RenderState[D3DRS_SHADOWFUNC] = value;
}
