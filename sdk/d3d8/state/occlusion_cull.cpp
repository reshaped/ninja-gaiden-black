// occlusion and stencil culling and the three states sent by
// rop_z_registers_send

#include "d3d8/device.h"
#include "d3d8/push_buffer.h"
#include "d3d8/render_target.h"
#include "d3d8/section.h"
#include "d3d8/state.h"

void __stdcall D3DDevice_SetRenderState_OcclusionCullEnable(unsigned int value)
{
    D3DDevice *device = D3D__pDevice;
    D3D__RenderState[D3DRS_OCCLUSIONCULLENABLE] = value;
    PushWord *put = push_begin(device);
    device->put = command_write(
        put, PUSH_COMMAND(NV097_SET_OCCLUDE_ZSTENCIL_EN, 1), occlude_word());
}

void __stdcall D3DDevice_SetRenderState_StencilCullEnable(unsigned int value)
{
    D3DDevice *device = D3D__pDevice;
    D3D__RenderState[D3DRS_STENCILCULLENABLE] = value;
    PushWord *put = push_begin(device);
    device->put = command_write(
        put, PUSH_COMMAND(NV097_SET_OCCLUDE_ZSTENCIL_EN, 1), occlude_word());
}

void __stdcall D3DDevice_SetRenderState_RopZCmpAlwaysRead(unsigned int value)
{
    D3D__RenderState[D3DRS_ROPZCMPALWAYSREAD] = value;
    rop_z_registers_send();
}

void __stdcall D3DDevice_SetRenderState_RopZRead(unsigned int value)
{
    D3D__RenderState[D3DRS_ROPZREAD] = value;
    rop_z_registers_send();
}

void __stdcall
D3DDevice_SetRenderState_DoNotCullUncompressed(unsigned int value)
{
    D3D__RenderState[D3DRS_DONOTCULLUNCOMPRESSED] = value;
    rop_z_registers_send();
}
