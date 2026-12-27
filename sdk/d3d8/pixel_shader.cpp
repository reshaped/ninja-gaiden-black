// pixel shader creation and binding

#include <d3d8.h>
#include <d3d8types.h>
#include <string.h>
#include <xbox.h>
#include "d3d8/device.h"
#include "d3d8/pixel_shader.h"
#include "d3d8/push_buffer.h"
#include "d3d8/section.h"
#include "d3d8/state.h"

int __stdcall D3DDevice_CreatePixelShader(const D3DPIXELSHADERDEF *definition,
                                          PixelShader **shader_out)
{
    PixelShader *shader = (PixelShader *)XMemAllocDefault(
        sizeof(PixelShader), D3D_ALLOC(0, 0, 4, XALLOC_MEMPROTECT_READWRITE));
    if (!shader) {
        return E_OUTOFMEMORY;
    }
    shader->references = 1;
    shader->owned = 1;
    shader->definition = &shader->copy;
    memcpy(&shader->copy, definition, sizeof(D3DPIXELSHADERDEF));
    *shader_out = shader;
    return 0;
}

#define NV097_SET_SHADER_CLIP_PLANE_MODE 0x17f8
#define NV097_SET_DOT_RGBMAPPING 0x1e74

// PSFinalCombinerConstants' bit that fits each stage's texture mode to its
// texture's format
#define TEXTURE_MODE_ADJUST 0x100

void D3DDevice_SetPixelShader(PixelShader *shader)
{
    D3DDevice *device = D3D__pDevice;
    PixelShader *old = device->pixel_shader;
    device->pixel_shader = shader;
    if (!shader) {
        D3D__DirtyFlags |= DIRTY_COMBINERS | DIRTY_TEXTURE_MODES;
        if (device->shader_final_inputs) {
            D3D__DirtyFlags |= DIRTY_FOG;
        }
        // restore the texture factor to all 16 combiner constants previously
        // set by the shader
        D3DDevice_SetRenderState_TextureFactor(
            D3D__RenderState[D3DRS_TEXTUREFACTOR]);
        PushWord *put = push_begin(device);
        put = bump_env_write(put, device);
        put = command_write(put,
                            PUSH_COMMAND(NV097_SET_SHADER_OTHER_STAGE_INPUT, 1),
                            STAGE_INPUTS_DEFAULT);
        device->put = put;
        return;
    }
    // @hack spelling: the next three reads go through shader->definition. the
    // local definition could be declared first and serve them too
    unsigned int final_inputs = shader->definition->PSFinalCombinerInputsEFG |
                                shader->definition->PSFinalCombinerInputsABCD;
    if (!final_inputs && device->shader_final_inputs) {
        D3D__DirtyFlags |= DIRTY_FOG;
    }
    device->shader_final_inputs = final_inputs;
    device->texture_mode_adjust =
        shader->definition->PSFinalCombinerConstants & TEXTURE_MODE_ADJUST;
    const D3DPIXELSHADERDEF *definition = shader->definition;
    device->texture_modes = definition->PSTextureModes;
    D3D__DirtyFlags |= DIRTY_TEXTURE_MODES;
    PushWord *put = push_begin(device);
    if (!(device->flags & DEVICE_PURE)) {
        memcpy(D3D__RenderState, definition,
               PIXEL_SHADER_STATES * sizeof(unsigned int));
        D3D__RenderState[D3DRS_PSTEXTUREMODES] = definition->PSTextureModes;
    }
    // if no shader was bound, hardware stages 1 through 3 switch from the bump
    // parameters of stages 0 through 2 to their own
    if (!old) {
        put = bump_env_write(put, device);
    }
    // each command takes a run of the definition's words. the definition keeps
    // them in the order of the chip's methods
    put[0] = PUSH_COMMAND(NV097_SET_COMBINER_ALPHA_ICW, 8);
    memcpy((void *)(put + 1), definition->PSAlphaInputs,
           8 * sizeof(unsigned int));
    put[9] = PUSH_COMMAND(NV097_SET_COMBINER_FACTOR0, 32);
    memcpy((void *)(put + 10), definition->PSConstant0,
           32 * sizeof(unsigned int));
    command_write(put + 42, PUSH_COMMAND(NV097_SET_SHADER_CLIP_PLANE_MODE, 1),
                  definition->PSCompareMode);
    put[44] = PUSH_COMMAND(NV097_SET_SPECULAR_FOG_FACTOR, 2);
    put[45] = definition->PSFinalCombinerConstant0;
    put[46] = definition->PSFinalCombinerConstant1;
    put[47] = PUSH_COMMAND(NV097_SET_COMBINER_COLOR_OCW, 9);
    memcpy((void *)(put + 48), definition->PSRGBOutputs,
           9 * sizeof(unsigned int));
    put[57] = PUSH_COMMAND(NV097_SET_DOT_RGBMAPPING, 2);
    put[58] = definition->PSDotMapping;
    put[59] = definition->PSInputTexture;
    if (device->shader_final_inputs) {
        put[60] = PUSH_COMMAND(NV097_SET_COMBINER_SPECULAR_FOG_CW0, 2);
        put[61] = definition->PSFinalCombinerInputsABCD;
        put[62] = definition->PSFinalCombinerInputsEFG;
        device->put = put + 63;
    } else {
        device->put = put + 60;
    }
}
