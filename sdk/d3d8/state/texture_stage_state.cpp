// texture stage dispatch, border color and color key

#include "d3d8/device.h"
#include "d3d8/push_buffer.h"
#include "d3d8/section.h"
#include "d3d8/state.h"

#pragma code_seg()
#pragma data_seg()
#pragma const_seg()
#pragma bss_seg()

const unsigned int D3DDIRTYFROMTEXTURESTATE[D3DTSS_BUMPENVMAT00] = {
#include "d3d8/state/texture_stage_state/D3DDIRTYFROMTEXTURESTATE.inc"
};
#ifndef NGB_ARM64
#pragma code_seg("D3D")
#pragma data_seg("D3D_RW")
#pragma const_seg("D3D_RD")
#pragma bss_seg("D3D_ZI")
#endif

// stage 0's methods
#define NV097_SET_TEXTURE_BORDER_COLOR 0x1b24
#define NV097_SET_COLOR_KEY_COLOR 0xae0

void D3DDevice_SetTextureState_BorderColor(unsigned int stage,
                                           unsigned int value)
{
    D3DDevice *device = D3D__pDevice;
    PushWord *put = push_begin(device);
    device->put =
        command_write(put,
                      PUSH_COMMAND(NV097_SET_TEXTURE_BORDER_COLOR, 1) +
                          stage * TEXTURE_STAGE_STRIDE,
                      value);
    D3D__TextureState[stage][D3DTSS_BORDERCOLOR] = value;
}

void D3DDevice_SetTextureState_ColorKeyColor(unsigned int stage,
                                             unsigned int value)
{
    D3DDevice *device = D3D__pDevice;
    PushWord *put = push_begin(device);
    device->put = command_write(
        put, PUSH_COMMAND(NV097_SET_COLOR_KEY_COLOR, 1) + stage * 4, value);
    D3D__TextureState[stage][D3DTSS_COLORKEYCOLOR] = value;
}

void D3DDevice_SetTextureStageStateNotInline(unsigned int stage, int state,
                                             unsigned int value)
{
    if (state < D3DTSS_COLOROP) {
        D3D__DirtyFlags |= 1 << stage;
        D3D__TextureState[stage][state] = value;
    } else if (state == D3DTSS_COLOROP) {
        D3D__DirtyFlags |=
            value < D3DTOP_BUMPENVMAP
                ? DIRTY_COMBINERS
                : DIRTY_COMBINERS | DIRTY_STAGES | DIRTY_TEXTURE_MODES;
        D3D__TextureState[stage][D3DTSS_COLOROP] = value;
    } else if (state < D3DTSS_BUMPENVMAT00) {
        D3D__DirtyFlags |= D3DDIRTYFROMTEXTURESTATE[state];
        D3D__TextureState[stage][state] = value;
    } else if (state == D3DTSS_TEXCOORDINDEX) {
        D3DDevice_SetTextureState_TexCoordIndex(stage, value);
    } else if (state == D3DTSS_BORDERCOLOR) {
        D3DDevice_SetTextureState_BorderColor(stage, value);
    } else if (state == D3DTSS_COLORKEYCOLOR) {
        D3DDevice_SetTextureState_ColorKeyColor(stage, value);
    } else if (state <= D3DTSS_BUMPENVLOFFSET) {
        D3DDevice_SetTextureState_BumpEnv(stage, state, value);
    }
}
