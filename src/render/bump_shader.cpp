// MATERIAL_HOOK_BUMP adds two lit textures. the bump map offsets the second

#include <d3d8types.h>
#include <string.h>
#include "d3d8/pixel_shader.h"
#include "render/mesh_pass.h"
#include "render/shader.h"

PixelShader *bump_pixel_shader = 0;

void bump_pixel_shader_create(void)
{
    if (bump_pixel_shader) {
        return;
    }
    D3DPIXELSHADERDEF definition;
    memset(&definition, 0, sizeof(definition));
    // @hack redundant: the zeros stored again after the memset
    definition.PSTextureModes =
        PS_TEXTUREMODES(PS_TEXTUREMODES_PROJECT2D, PS_TEXTUREMODES_PROJECT2D,
                        PS_TEXTUREMODES_BUMPENVMAP_LUM, PS_TEXTUREMODES_NONE);
    definition.PSDotMapping = 0;
    definition.PSInputTexture = PS_INPUTTEXTURE(1, 0);
    definition.PSCompareMode = 0;
    definition.PSCombinerCount = PS_COMBINERCOUNT(
        2, PS_COMBINERCOUNT_UNIQUE_C0 | PS_COMBINERCOUNT_UNIQUE_C1 |
               PS_COMBINERCOUNT_MUX_MSB);
    // the sum of the two textures, and stage 0's alpha times the diffuse's
    definition.PSRGBInputs[0] = PS_COMBINERINPUTS(
        PS_REGISTER_T0 | PS_INPUTMAPPING_SIGNED_IDENTITY, PS_REGISTER_ONE,
        (PS_REGISTER_T0 + 2) | PS_INPUTMAPPING_SIGNED_IDENTITY,
        PS_REGISTER_ONE);
    definition.PSAlphaInputs[0] = PS_COMBINERINPUTS(
        PS_REGISTER_T0 | PS_CHANNEL_ALPHA | PS_INPUTMAPPING_SIGNED_IDENTITY,
        PS_REGISTER_V0 | PS_CHANNEL_ALPHA | PS_INPUTMAPPING_SIGNED_IDENTITY,
        PS_REGISTER_ZERO | PS_CHANNEL_ALPHA,
        PS_REGISTER_ZERO | PS_CHANNEL_ALPHA);
    definition.PSRGBOutputs[0] = PS_COMBINEROUTPUTS(
        PS_REGISTER_DISCARD, PS_REGISTER_DISCARD, PS_REGISTER_R0, 0);
    definition.PSAlphaOutputs[0] = PS_COMBINEROUTPUTS(
        PS_REGISTER_R0, PS_REGISTER_DISCARD, PS_REGISTER_DISCARD, 0);
    definition.PSConstant0[0] = 0;
    definition.PSConstant1[0] = 0;
    // the sum times the diffuse colour
    definition.PSRGBInputs[1] =
        PS_COMBINERINPUTS(PS_REGISTER_R0 | PS_INPUTMAPPING_SIGNED_IDENTITY,
                          PS_REGISTER_V0 | PS_INPUTMAPPING_SIGNED_IDENTITY,
                          PS_REGISTER_ZERO, PS_REGISTER_ZERO);
    definition.PSAlphaInputs[1] = 0;
    definition.PSRGBOutputs[1] = PS_COMBINEROUTPUTS(
        PS_REGISTER_R0, PS_REGISTER_DISCARD, PS_REGISTER_DISCARD, 0);
    definition.PSAlphaOutputs[1] = 0;
    definition.PSConstant0[1] = 0;
    definition.PSConstant1[1] = 0;
    pixel_shader_create(&definition, &bump_pixel_shader);
}
