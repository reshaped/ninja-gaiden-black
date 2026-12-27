// pixel shader texture modes take effect on the next draw

#include "d3d8/device.h"
#include "d3d8/section.h"
#include "d3d8/state.h"

void __stdcall D3DDevice_SetRenderState_PSTextureModes(unsigned int value)
{
    D3D__pDevice->texture_modes = value;
    D3D__DirtyFlags |= DIRTY_TEXTURE_MODES;
    D3D__RenderState[D3DRS_PSTEXTUREMODES] = value;
}
