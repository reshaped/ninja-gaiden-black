// D3DRS_VERTEXBLEND controls which matrices transforms_send uploads

#include "d3d8/device.h"
#include "d3d8/push_buffer.h"
#include "d3d8/section.h"
#include "d3d8/state.h"

#define NV097_SET_SKIN_MODE 0x328

void __stdcall D3DDevice_SetRenderState_VertexBlend(unsigned int value)
{
    D3DDevice *device = D3D__pDevice;
    D3D__DirtyFlags |= DIRTY_TRANSFORMS;
    PushWord *put = push_begin(device);
    device->put =
        command_write(put, PUSH_COMMAND(NV097_SET_SKIN_MODE, 1), value);
    D3D__RenderState[D3DRS_VERTEXBLEND] = value;
}
