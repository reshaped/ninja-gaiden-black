#include <d3d8.h>
#include <d3d8types.h>
#include <d3dx8math.h>
#include <string.h>
#include "camera/view.h"
#include "d3d8/pixel_shader.h"
#include "d3d8/vertex_shader.h"
#include "math/float.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "render/distortion.h"
#include "render/shader.h"
#include "render/state_cache.h"
#include "render/vertex.h"
#include "screen/buffer.h"

// one word for program type and length, followed by instructions
unsigned int distortion_program[1 + 13 * VERTEX_INSTRUCTION_WORDS] = {
#include "render/distortion/distortion_program.inc"
};

unsigned int distortion_two_stage_program[1 + 13 * VERTEX_INSTRUCTION_WORDS] = {
#include "render/distortion/distortion_two_stage_program.inc"
};

// the vertex shader's constants, each named by its register
Vector distortion_constant_c120;

Vector distortion_constant_c118;

Vector distortion_constant_c119;

DistortionCount distortion_count;

Distortion distortions[DISTORTIONS];

Vector distortion_constant_c121;

ShaderPair *distortion_pair;

ShaderPair *distortion_two_stage_pair;

int distortion_vertex_shader_load(void);
int distortion_two_stage_vertex_shader_load(void);
long __stdcall distortion_pixel_shader_create(PixelShader **shaders);
long __stdcall distortion_two_stage_pixel_shader_create(PixelShader **shaders);
int __stdcall distortion_states_set(PixelShader **shaders,
                                    const Distortion *distortion);
int __stdcall distortion_two_stage_states_set(PixelShader **shaders,
                                              const Distortion *distortion);
int distortion_states_reset(void);

void distortions_init(void)
{
    distortion_count.count = 0;
    if (!distortion_pair) {
        distortion_vertex_shader_load();
    }
    if (!distortion_two_stage_pair) {
        distortion_two_stage_vertex_shader_load();
    }
    vector_set(&distortion_constant_c118, 1.0F, 1.0F, 1.0F, 1.0F);
    vector_set(&distortion_constant_c119, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&distortion_constant_c120, 1.0F, -1.0F, 1.0F, 1.0F);
    vector_set(&distortion_constant_c121, 0.5F, -0.5F, 0.5F, 0.5F);
    if (!shader_block.distortion_shaders[0] &&
        distortion_pixel_shader_create(shader_block.distortion_shaders) < 0) {
        return;
    }
    if (!shader_block.distortion_shaders[1]) {
        distortion_two_stage_pixel_shader_create(
            shader_block.distortion_shaders);
    }
}

// the vertex shader's constant that takes the world, view and projection,
// transposed, in four registers
#define DISTORTION_CONSTANT_TRANSFORM 96

void distortion_draw(Distortion *distortion)
{
    __declspec(align(16)) Matrix world = *state_cache.transforms[D3DTS_WORLD];
    __declspec(align(16)) Matrix world_view;
    __declspec(align(16)) Matrix world_view_projection;
    __declspec(align(16)) Matrix transposed;
    D3DXMatrixMultiply(&world_view, &world, &camera_matrices.view);
    D3DXMatrixMultiply(&world_view_projection, &world_view,
                       &camera_matrices.projection);
    D3DXMatrixTranspose(&transposed, &world_view_projection);
    D3DDevice_SetVertexShaderConstant4(DISTORTION_CONSTANT_TRANSFORM,
                                       transposed.m);
    D3DDevice_SetVertexShaderConstant1(118, &distortion_constant_c118.x);
    D3DDevice_SetVertexShaderConstant1(119, &distortion_constant_c119.x);
    D3DDevice_SetVertexShaderConstant1(120, &distortion_constant_c120.x);
    D3DDevice_SetVertexShaderConstant1(121, &distortion_constant_c121.x);
    if (!distortion->two_stages) {
        distortion_states_set(shader_block.distortion_shaders, distortion);
    } else {
        distortion_two_stage_states_set(shader_block.distortion_shaders,
                                        distortion);
    }
}

void distortion_end(void *unused)
{
    distortion_states_reset();
}

Distortion *distortion_new(void)
{
    // @bug memory: DISTORTION_COUNT_LIMIT exceeds the pool size. entry 101
    // overwrites distortion_constant_c121, entry 102 reaches screen_tints and
    // entry 108 reaches screen_render_target
    if (distortion_count.count >= DISTORTION_COUNT_LIMIT) {
        return 0;
    }
    Distortion *distortion = &distortions[distortion_count.count++];
    distortion->alpha = 1.0F;
    distortion->bump[0] = 0.2F;
    distortion->bump[1] = 0.0F;
    distortion->bump[2] = 0.0F;
    distortion->bump[3] = 0.2F;
    distortion->two_stages = 0;
    return distortion;
}

int distortion_vertex_shader_load(void)
{
    unsigned int declaration[] = {
        DECLARATION_TOKEN_STREAM | 0,
        DECLARATION_FLOATS(VERTEX_INPUT_POSITION, 3),
        DECLARATION_COLOR(VERTEX_INPUT_DIFFUSE),
        DECLARATION_FLOATS(VERTEX_INPUT_TEXCOORD0, 2),
        DECLARATION_FLOATS(VERTEX_INPUT_TEXCOORD0 + 1, 2),
        DECLARATION_FLOATS(VERTEX_INPUT_TEXCOORD0 + 2, 2),
        DECLARATION_END,
    };
    distortion_pair = shader_pair_acquire(declaration, distortion_program, 0);
    return 0;
}

int distortion_two_stage_vertex_shader_load(void)
{
    unsigned int declaration[] = {
        DECLARATION_TOKEN_STREAM | 0,
        DECLARATION_FLOATS(VERTEX_INPUT_POSITION, 3),
        DECLARATION_COLOR(VERTEX_INPUT_DIFFUSE),
        DECLARATION_FLOATS(VERTEX_INPUT_TEXCOORD0, 2),
        DECLARATION_FLOATS(VERTEX_INPUT_TEXCOORD0 + 1, 2),
        DECLARATION_END,
    };
    distortion_two_stage_pair =
        shader_pair_acquire(declaration, distortion_two_stage_program, 0);
    return 0;
}

// the shader of three stages: the screen on stage 1, bent by stage 0. its alpha
// is stage 2's times constant 0's
long __stdcall distortion_pixel_shader_create(PixelShader **shaders)
{
    D3DPIXELSHADERDEF definition;
    memset(&definition, 0, sizeof(definition));
    // @hack redundant: both shader setups repeat three zero stores after memset
    definition.PSTextureModes =
        PS_TEXTUREMODES(PS_TEXTUREMODES_PROJECT2D, PS_TEXTUREMODES_BUMPENVMAP,
                        PS_TEXTUREMODES_PROJECT2D, PS_TEXTUREMODES_NONE);
    definition.PSDotMapping = 0;
    definition.PSInputTexture = 0;
    definition.PSCompareMode = 0;
    definition.PSCombinerCount = PS_COMBINERCOUNT(1, 0);
    definition.PSRGBInputs[0] =
        PS_COMBINERINPUTS(PS_REGISTER_T0 + 1, PS_REGISTER_ONE, PS_REGISTER_ZERO,
                          PS_REGISTER_ZERO);
    definition.PSAlphaInputs[0] =
        PS_COMBINERINPUTS(PS_REGISTER_C0 | PS_CHANNEL_ALPHA,
                          (PS_REGISTER_T0 + 2) | PS_CHANNEL_ALPHA,
                          PS_REGISTER_ZERO | PS_CHANNEL_ALPHA,
                          PS_REGISTER_ZERO | PS_CHANNEL_ALPHA);
    definition.PSRGBOutputs[0] = PS_COMBINEROUTPUTS(
        PS_REGISTER_R0, PS_REGISTER_DISCARD, PS_REGISTER_DISCARD, 0);
    definition.PSAlphaOutputs[0] = PS_COMBINEROUTPUTS(
        PS_REGISTER_R0, PS_REGISTER_DISCARD, PS_REGISTER_DISCARD, 0);
    definition.PSFinalCombinerInputsABCD = PS_COMBINERINPUTS(
        PS_REGISTER_ONE, PS_REGISTER_R0, PS_REGISTER_ZERO, PS_REGISTER_ZERO);
    definition.PSFinalCombinerInputsEFG = PS_COMBINERINPUTS(
        PS_REGISTER_ZERO, PS_REGISTER_ZERO, PS_REGISTER_R0 | PS_CHANNEL_ALPHA,
        PS_FINALCOMBINERSETTING_CLAMP_SUM);
    return pixel_shader_create(&definition, &shaders[0]);
}

// the shader of two stages, whose alpha is the vertices' times constant 0's
long __stdcall distortion_two_stage_pixel_shader_create(PixelShader **shaders)
{
    D3DPIXELSHADERDEF definition;
    memset(&definition, 0, sizeof(definition));
    definition.PSTextureModes =
        PS_TEXTUREMODES(PS_TEXTUREMODES_PROJECT2D, PS_TEXTUREMODES_BUMPENVMAP,
                        PS_TEXTUREMODES_NONE, PS_TEXTUREMODES_NONE);
    definition.PSDotMapping = 0;
    definition.PSInputTexture = 0;
    definition.PSCompareMode = 0;
    definition.PSCombinerCount = PS_COMBINERCOUNT(1, 0);
    definition.PSRGBInputs[0] =
        PS_COMBINERINPUTS(PS_REGISTER_T0 + 1, PS_REGISTER_ONE, PS_REGISTER_ZERO,
                          PS_REGISTER_ZERO);
    definition.PSAlphaInputs[0] = PS_COMBINERINPUTS(
        PS_REGISTER_C0 | PS_CHANNEL_ALPHA, PS_REGISTER_V0 | PS_CHANNEL_ALPHA,
        PS_REGISTER_ZERO | PS_CHANNEL_ALPHA,
        PS_REGISTER_ZERO | PS_CHANNEL_ALPHA);
    definition.PSRGBOutputs[0] = PS_COMBINEROUTPUTS(
        PS_REGISTER_R0, PS_REGISTER_DISCARD, PS_REGISTER_DISCARD, 0);
    definition.PSAlphaOutputs[0] = PS_COMBINEROUTPUTS(
        PS_REGISTER_R0, PS_REGISTER_DISCARD, PS_REGISTER_DISCARD, 0);
    definition.PSFinalCombinerInputsABCD = PS_COMBINERINPUTS(
        PS_REGISTER_ONE, PS_REGISTER_R0, PS_REGISTER_ZERO, PS_REGISTER_ZERO);
    definition.PSFinalCombinerInputsEFG = PS_COMBINERINPUTS(
        PS_REGISTER_ZERO, PS_REGISTER_ZERO, PS_REGISTER_R0 | PS_CHANNEL_ALPHA,
        PS_FINALCOMBINERSETTING_CLAMP_SUM);
    return pixel_shader_create(&definition, &shaders[1]);
}

// the two below take shader_block's distortion_shaders

int __stdcall distortion_states_set(PixelShader **shaders,
                                    const Distortion *distortion)
{
    render_state_set_cached_inline(D3DRS_ZENABLE, D3DZB_TRUE);
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 1);
    render_state_set_cached_inline(D3DRS_ALPHATESTENABLE, 1);
    transform_set_cached(D3DTS_WORLD1, &matrix_base);
    texture_set_cached(1, screen_buffers[1].texture);
    texture_set_cached(3, 0);
    texture_stage_state_set_cached_inline(3, D3DTSS_COLOROP, D3DTOP_DISABLE);
    texture_stage_state_set_cached_inline(3, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    pixel_shader_set_cached(shaders[0]);
    vertex_shader_set_cached_inline(distortion_pair->vertex_shader);
    D3DXCOLOR constant(D3DCOLOR_ARGB(float_to_int(distortion->alpha * 255.0F),
                                     0xff, 0xff, 0xff));
    D3DDevice_SetPixelShaderConstant(0, constant, 1);
    texture_stage_state_set_cached_inline(0, D3DTSS_MINFILTER, D3DTEXF_POINT);
    texture_stage_state_set_cached_inline(0, D3DTSS_MAGFILTER, D3DTEXF_POINT);
    texture_stage_state_set_cached_inline(1, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
    texture_stage_state_set_cached_inline(1, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
    texture_stage_state_set_cached_inline(2, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
    texture_stage_state_set_cached_inline(2, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
    texture_stage_state_set_cached_inline(1, D3DTSS_ADDRESSU,
                                          D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached_inline(1, D3DTSS_ADDRESSV,
                                          D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached_inline(1, D3DTSS_BUMPENVMAT00,
                                          float_bits(distortion->bump[0]));
    texture_stage_state_set_cached_inline(1, D3DTSS_BUMPENVMAT01,
                                          float_bits(distortion->bump[1]));
    texture_stage_state_set_cached_inline(1, D3DTSS_BUMPENVMAT10,
                                          float_bits(distortion->bump[2]));
    texture_stage_state_set_cached_inline(1, D3DTSS_BUMPENVMAT11,
                                          float_bits(distortion->bump[3]));
    texture_stage_state_set_cached_inline(0, D3DTSS_TEXCOORDINDEX, 0);
    texture_stage_state_set_cached_inline(1, D3DTSS_TEXCOORDINDEX, 1);
    texture_stage_state_set_cached_inline(2, D3DTSS_TEXCOORDINDEX, 0);
    return 0;
}

int __stdcall distortion_two_stage_states_set(PixelShader **shaders,
                                              const Distortion *distortion)
{
    render_state_set_cached_inline(D3DRS_ZENABLE, D3DZB_TRUE);
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 1);
    render_state_set_cached_inline(D3DRS_ALPHATESTENABLE, 1);
    transform_set_cached(D3DTS_WORLD1, &matrix_base);
    texture_set_cached(1, screen_buffers[1].texture);
    texture_set_cached(2, 0);
    texture_stage_state_set_cached_inline(2, D3DTSS_COLOROP, D3DTOP_DISABLE);
    texture_stage_state_set_cached_inline(2, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    pixel_shader_set_cached(shaders[1]);
    vertex_shader_set_cached_inline(distortion_two_stage_pair->vertex_shader);
    D3DXCOLOR constant(D3DCOLOR_ARGB(float_to_int(distortion->alpha * 255.0F),
                                     0xff, 0xff, 0xff));
    D3DDevice_SetPixelShaderConstant(0, constant, 1);
    texture_stage_state_set_cached_inline(0, D3DTSS_MINFILTER, D3DTEXF_POINT);
    texture_stage_state_set_cached_inline(0, D3DTSS_MAGFILTER, D3DTEXF_POINT);
    texture_stage_state_set_cached_inline(1, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
    texture_stage_state_set_cached_inline(1, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
    texture_stage_state_set_cached_inline(1, D3DTSS_ADDRESSU,
                                          D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached_inline(1, D3DTSS_ADDRESSV,
                                          D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached_inline(1, D3DTSS_BUMPENVMAT00,
                                          float_bits(distortion->bump[0]));
    texture_stage_state_set_cached_inline(1, D3DTSS_BUMPENVMAT01,
                                          float_bits(distortion->bump[1]));
    texture_stage_state_set_cached_inline(1, D3DTSS_BUMPENVMAT10,
                                          float_bits(distortion->bump[2]));
    texture_stage_state_set_cached_inline(1, D3DTSS_BUMPENVMAT11,
                                          float_bits(distortion->bump[3]));
    texture_stage_state_set_cached_inline(0, D3DTSS_TEXCOORDINDEX, 0);
    texture_stage_state_set_cached_inline(1, D3DTSS_TEXCOORDINDEX, 1);
    return 0;
}

int distortion_states_reset(void)
{
    pixel_shader_set_cached(0);
    texture_stage_state_set_cached_inline(0, D3DTSS_TEXCOORDINDEX, 0);
    texture_stage_state_set_cached_inline(1, D3DTSS_TEXCOORDINDEX, 0);
    texture_stage_state_set_cached_inline(2, D3DTSS_TEXCOORDINDEX, 0);
    transform_set_cached(D3DTS_TEXTURE1, &matrix_base);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached_inline(1, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached_inline(1, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    return 0;
}
