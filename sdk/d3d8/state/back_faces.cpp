// D3DRS_BACKFILLMODE and D3DRS_TWOSIDEDLIGHTING select the back-face fill mode

#include "d3d8/device.h"
#include "d3d8/push_buffer.h"
#include "d3d8/section.h"
#include "d3d8/state.h"

#define NV097_SET_TWO_SIDE_LIGHT_EN 0x17c4

void __stdcall D3DDevice_SetRenderState_BackFillMode(unsigned int value)
{
    D3D__RenderState[D3DRS_BACKFILLMODE] = value;
    D3DDevice_SetRenderState_FillMode(D3D__RenderState[D3DRS_FILLMODE]);
}

void __stdcall D3DDevice_SetRenderState_TwoSidedLighting(unsigned int value)
{
    D3DDevice *device = D3D__pDevice;
    PushWord *put = push_begin(device);
    device->put =
        command_write(put, PUSH_COMMAND(NV097_SET_TWO_SIDE_LIGHT_EN, 1), value);
    // the back faces' lighting has to be sent now
    if (value) {
        D3D__DirtyFlags |= DIRTY_LIGHTING | DIRTY_LIGHT_COLORS;
    }
    D3D__RenderState[D3DRS_TWOSIDEDLIGHTING] = value;
    D3DDevice_SetRenderState_FillMode(D3D__RenderState[D3DRS_FILLMODE]);
}
