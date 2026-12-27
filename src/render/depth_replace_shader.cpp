// the game loads the depth replacement shaders but never draws with them

#include <d3d8types.h>
#include <d3dx8math.h>
#include <string.h>
#include "d3d8/vertex_shader.h"
#include "render/shader.h"

// instruction count and shader type, followed by the instructions
unsigned int depth_replace_program[1 + 34 * VERTEX_INSTRUCTION_WORDS] = {
#include "render/depth_replace_shader/depth_replace_program.inc"
};

ShaderPair *depth_replace_pair;

ShaderBlock shader_block;

int depth_replace_shader_load(void);

void depth_replace_shader_reset(void)
{
    if (!depth_replace_pair) {
        depth_replace_shader_load();
    }
    shader_block.unk_38 = D3DXVECTOR3(0.0F, 0.0F, 0.0F);
    shader_block.unk_44 = D3DXVECTOR3(0.0F, 0.0F, 1.0F);
    shader_block.unk_18 =
        D3DXVECTOR4(16777215.0F, 16777215.0F, 16777215.0F, 16777215.0F);
    shader_block.unk_28 = D3DXVECTOR4(0.5F, 0.5F, 0.0F, 0.0F);
    shader_block.unk_50 = D3DXVECTOR4(1.0F, 0.0F, 0.0F, 0.0F);
    shader_block.unk_8 = D3DXVECTOR4(0.0F, 1.0F, 0.0F, 0.0F);
}

int depth_replace_shader_load(void)
{
    unsigned int declaration[] = {
        DECLARATION_TOKEN_STREAM | 0,
        DECLARATION_FLOATS(VERTEX_INPUT_POSITION, 3),
        DECLARATION_COLOR(VERTEX_INPUT_DIFFUSE),
        // reuse the back diffuse slot for two floats
        DECLARATION_FLOATS(VERTEX_INPUT_BACK_DIFFUSE, 2),
        DECLARATION_END,
    };
    D3DPIXELSHADERDEF definition;
    memset(&definition, 0, sizeof(definition));
    // @hack redundant: five zeros stored again after the memset
    definition.PSCombinerCount = PS_COMBINERCOUNT(1, 0);
    definition.PSTextureModes =
        PS_TEXTUREMODES(PS_TEXTUREMODES_PROJECT2D, PS_TEXTUREMODES_PROJECT2D,
                        PS_TEXTUREMODES_DOTPRODUCT, PS_TEXTUREMODES_DOT_ZW);
    definition.PSInputTexture = PS_INPUTTEXTURE(1, 1);
    definition.PSDotMapping = PS_DOTMAPPING(
        PS_DOTMAPPING_ZERO_TO_ONE, PS_DOTMAPPING_HILO_1, PS_DOTMAPPING_HILO_1);
    definition.PSCompareMode = 0;
    definition.PSRGBInputs[0] = PS_COMBINERINPUTS(
        PS_REGISTER_T0, PS_REGISTER_V0, PS_REGISTER_ZERO, PS_REGISTER_ZERO);
    definition.PSAlphaInputs[0] = PS_COMBINERINPUTS(
        PS_REGISTER_T0 | PS_CHANNEL_ALPHA, PS_REGISTER_C0 | PS_CHANNEL_ALPHA,
        PS_REGISTER_ZERO | PS_CHANNEL_ALPHA,
        PS_REGISTER_ZERO | PS_CHANNEL_ALPHA);
    definition.PSRGBOutputs[0] = PS_COMBINEROUTPUTS(
        PS_REGISTER_R0, PS_REGISTER_DISCARD, PS_REGISTER_DISCARD, 0);
    definition.PSAlphaOutputs[0] = PS_COMBINEROUTPUTS(
        PS_REGISTER_R0, PS_REGISTER_DISCARD, PS_REGISTER_DISCARD, 0);
    definition.PSConstant0[0] = 0;
    definition.PSConstant1[0] = 0;
    definition.PSFinalCombinerInputsABCD = PS_COMBINERINPUTS(
        PS_REGISTER_ZERO, PS_REGISTER_R0, PS_REGISTER_R0, PS_REGISTER_ZERO);
    definition.PSFinalCombinerInputsEFG =
        PS_COMBINERINPUTS(PS_REGISTER_ZERO, PS_REGISTER_ZERO,
                          PS_REGISTER_R0 | PS_CHANNEL_ALPHA, 0);
    definition.PSC0Mapping = 0;
    definition.PSC1Mapping = 0;
    depth_replace_pair =
        shader_pair_acquire(declaration, depth_replace_program, &definition);
    return 0;
}
