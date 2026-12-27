#include <d3d8.h>
#include <d3d8types.h>
#include <d3dx8math.h>
#include <winerror.h>
#include "camera/view.h"
#include "d3d8/vertex_shader.h"
#include "math/matrix.h"
#include "math/vector.h"
#include "render/shader.h"
#include "render/skinned_shader.h"
#include "render/state_cache.h"
#include "screen/buffer.h"
#include "render/skinned_shader/values.inc"

// one word for program type and length, followed by instructions
unsigned int skinned_program_unweighted[1 + 27 * VERTEX_INSTRUCTION_WORDS] = {
#include "render/skinned_shader/skinned_program_unweighted.inc"
};

unsigned int skinned_program_one_weight[1 + 41 * VERTEX_INSTRUCTION_WORDS] = {
#include "render/skinned_shader/skinned_program_one_weight.inc"
};

unsigned int skinned_program_two_weights[1 + 55 * VERTEX_INSTRUCTION_WORDS] = {
#include "render/skinned_shader/skinned_program_two_weights.inc"
};

// nothing writes either
float skinned_ratio_numerator = SKINNED_RATIO_NUMERATOR_INITIAL;
float skinned_ratio_denominator = SKINNED_RATIO_DENOMINATOR_INITIAL;

// colours of red, green, blue and alpha, from 0 to 255
Vector unread_44d240[12] = {
#include "render/skinned_shader/unread_44d240.inc"
};

float unread_44d300[2] = {
#include "render/skinned_shader/unread_44d300.inc"
};

// the vertex shaders' constants, each named by its register
Vector skinned_constant_c120;

Vector skinned_constant_c118;

Vector skinned_constant_c117;

Vector skinned_constant_c124;

Vector skinned_constant_c116;

Vector skinned_constant_c122;

Vector skinned_constant_c123;

Vector skinned_constant_c121;

Vector skinned_constant_c119;

ShaderPair *skinned_pair_unweighted = 0;

ShaderPair *skinned_pair_one_weight = 0;

ShaderPair *skinned_pair_two_weights = 0;

int skinned_shader_pair_make(int weights);

void skinned_shaders_init(void)
{
    if (!skinned_pair_unweighted) {
        skinned_shader_pair_make(0);
    }
    if (!skinned_pair_one_weight) {
        skinned_shader_pair_make(1);
    }
    if (!skinned_pair_two_weights) {
        skinned_shader_pair_make(2);
    }
    vector_set(&skinned_constant_c116, 1.0F, 1.0F, 1.0F, 1.0F);
    vector_set(&skinned_constant_c117, 0.0F, 0.0F, 1.0F, 0.0F);
    vector_set(&skinned_constant_c119, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&skinned_constant_c120, 1.0F, -1.0F, 1.0F, 1.0F);
    vector_set(&skinned_constant_c121, 0.5F, -0.5F, 0.5F, 0.5F);
    vector_set(&skinned_constant_c124, 1.0F, 1.0F, 1.0F, 0.0F);
    vector_set(&skinned_constant_c118, 1.0F, 1.0F, 1.0F, 1.0F);
}

// @hack link: force these helpers inline in all three draws
static __forceinline void skinned_constants_textures_set(void)
{
    D3DDevice_SetVertexShaderConstant1(117, &skinned_constant_c117.x);
    D3DDevice_SetVertexShaderConstant1(118, &skinned_constant_c118.x);
    D3DDevice_SetVertexShaderConstant1(119, &skinned_constant_c119.x);
    D3DDevice_SetVertexShaderConstant1(120, &skinned_constant_c120.x);
    D3DDevice_SetVertexShaderConstant1(121, &skinned_constant_c121.x);
    D3DDevice_SetVertexShaderConstant1(122, &skinned_constant_c122.x);
    D3DDevice_SetVertexShaderConstant1(123, &skinned_constant_c123.x);
    D3DDevice_SetVertexShaderConstant1(116, &skinned_constant_c116.x);
    D3DDevice_SetVertexShaderConstant1(124, &skinned_constant_c124.x);
    texture_set_cached(0, screen_buffers[1].texture);
    texture_set_cached(1, 0);
    texture_stage_state_set_cached_inline(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    texture_stage_state_set_cached_inline(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
}

static inline void skinned_ratios_set(void)
{
    float ratio = skinned_ratio_numerator / skinned_ratio_denominator;
    float inverse = skinned_ratio_denominator / skinned_ratio_numerator;
    vector_set(&skinned_constant_c122, ratio, ratio, ratio, ratio);
    vector_set(&skinned_constant_c123, inverse, inverse, inverse, inverse);
}

// the constants that take a matrix, transposed, in four registers. the clip
// matrices take a point onto the screen

// an unweighted mesh's
#define UNWEIGHTED_CONSTANT_CLIP 96
#define UNWEIGHTED_CONSTANT_WORLD_VIEW 100

// a weighted mesh's, whose clip matrix takes a point from the world
#define WEIGHTED_CONSTANT_WORLD_0 96
#define WEIGHTED_CONSTANT_WORLD_1 100
#define WEIGHTED_CONSTANT_WORLD_2 125
#define WEIGHTED_CONSTANT_CLIP 104
#define WEIGHTED_CONSTANT_WORLD_0_VIEW 108
#define WEIGHTED_CONSTANT_WORLD_1_VIEW 112
#define WEIGHTED_CONSTANT_WORLD_2_VIEW 129

void skinned_states_set_unweighted(void *unused)
{
    skinned_ratios_set();
    __declspec(align(16)) Matrix world = *state_cache.transforms[D3DTS_WORLD];
    __declspec(align(16)) Matrix world_view;
    __declspec(align(16)) Matrix world_view_transposed;
    __declspec(align(16)) Matrix world_view_projection;
    __declspec(align(16)) Matrix world_view_projection_transposed;
    D3DXMatrixMultiply(&world_view, &world, &camera_matrices.view);
    D3DXMatrixTranspose(&world_view_transposed, &world_view);
    D3DXMatrixMultiply(&world_view_projection, &world_view,
                       &camera_matrices.plain_projection);
    D3DXMatrixTranspose(&world_view_projection_transposed,
                        &world_view_projection);
    D3DDevice_SetVertexShaderConstant4(UNWEIGHTED_CONSTANT_CLIP,
                                       world_view_projection_transposed.m);
    D3DDevice_SetVertexShaderConstant4(UNWEIGHTED_CONSTANT_WORLD_VIEW,
                                       world_view_transposed.m);
    skinned_constants_textures_set();
}

void skinned_states_set_one_weight(void *unused)
{
    skinned_ratios_set();
    __declspec(align(16)) Matrix world_0 = *state_cache.transforms[D3DTS_WORLD];
    __declspec(align(16)) Matrix world_1 =
        *state_cache.transforms[D3DTS_WORLD1];
    __declspec(align(16)) Matrix world_0_transposed;
    __declspec(align(16)) Matrix world_1_transposed;
    __declspec(align(16)) Matrix view_projection;
    __declspec(align(16)) Matrix view_projection_transposed;
    __declspec(align(16)) Matrix world_0_view;
    __declspec(align(16)) Matrix world_0_view_transposed;
    __declspec(align(16)) Matrix world_1_view;
    __declspec(align(16)) Matrix world_1_view_transposed;
    D3DXMatrixTranspose(&world_0_transposed, &world_0);
    D3DXMatrixTranspose(&world_1_transposed, &world_1);
    D3DXMatrixMultiply(&view_projection, &camera_matrices.view,
                       &camera_matrices.plain_projection);
    D3DXMatrixTranspose(&view_projection_transposed, &view_projection);
    D3DXMatrixMultiply(&world_0_view, &world_0, &camera_matrices.view);
    D3DXMatrixTranspose(&world_0_view_transposed, &world_0_view);
    D3DXMatrixMultiply(&world_1_view, &world_1, &camera_matrices.view);
    D3DXMatrixTranspose(&world_1_view_transposed, &world_1_view);
    D3DDevice_SetVertexShaderConstant4(WEIGHTED_CONSTANT_WORLD_0,
                                       world_0_transposed.m);
    D3DDevice_SetVertexShaderConstant4(WEIGHTED_CONSTANT_WORLD_1,
                                       world_1_transposed.m);
    D3DDevice_SetVertexShaderConstant4(WEIGHTED_CONSTANT_CLIP,
                                       view_projection_transposed.m);
    D3DDevice_SetVertexShaderConstant4(WEIGHTED_CONSTANT_WORLD_0_VIEW,
                                       world_0_view_transposed.m);
    D3DDevice_SetVertexShaderConstant4(WEIGHTED_CONSTANT_WORLD_1_VIEW,
                                       world_1_view_transposed.m);
    skinned_constants_textures_set();
}

void skinned_states_set_two_weights(void *unused)
{
    skinned_ratios_set();
    __declspec(align(16)) Matrix world_0 = *state_cache.transforms[D3DTS_WORLD];
    __declspec(align(16)) Matrix world_1 =
        *state_cache.transforms[D3DTS_WORLD1];
    __declspec(align(16)) Matrix world_2 =
        *state_cache.transforms[D3DTS_WORLD2];
    __declspec(align(16)) Matrix world_0_transposed;
    __declspec(align(16)) Matrix world_1_transposed;
    __declspec(align(16)) Matrix world_2_transposed;
    __declspec(align(16)) Matrix view_projection;
    __declspec(align(16)) Matrix view_projection_transposed;
    __declspec(align(16)) Matrix world_0_view;
    __declspec(align(16)) Matrix world_0_view_transposed;
    __declspec(align(16)) Matrix world_1_view;
    __declspec(align(16)) Matrix world_1_view_transposed;
    __declspec(align(16)) Matrix world_2_view;
    __declspec(align(16)) Matrix world_2_view_transposed;
    D3DXMatrixTranspose(&world_0_transposed, &world_0);
    D3DXMatrixTranspose(&world_1_transposed, &world_1);
    D3DXMatrixTranspose(&world_2_transposed, &world_2);
    D3DXMatrixMultiply(&view_projection, &camera_matrices.view,
                       &camera_matrices.plain_projection);
    D3DXMatrixTranspose(&view_projection_transposed, &view_projection);
    D3DXMatrixMultiply(&world_0_view, &world_0, &camera_matrices.view);
    D3DXMatrixTranspose(&world_0_view_transposed, &world_0_view);
    D3DXMatrixMultiply(&world_1_view, &world_1, &camera_matrices.view);
    D3DXMatrixTranspose(&world_1_view_transposed, &world_1_view);
    D3DXMatrixMultiply(&world_2_view, &world_2, &camera_matrices.view);
    D3DXMatrixTranspose(&world_2_view_transposed, &world_2_view);
    D3DDevice_SetVertexShaderConstant4(WEIGHTED_CONSTANT_WORLD_0,
                                       world_0_transposed.m);
    D3DDevice_SetVertexShaderConstant4(WEIGHTED_CONSTANT_WORLD_1,
                                       world_1_transposed.m);
    D3DDevice_SetVertexShaderConstant4(WEIGHTED_CONSTANT_WORLD_2,
                                       world_2_transposed.m);
    D3DDevice_SetVertexShaderConstant4(WEIGHTED_CONSTANT_CLIP,
                                       view_projection_transposed.m);
    D3DDevice_SetVertexShaderConstant4(WEIGHTED_CONSTANT_WORLD_0_VIEW,
                                       world_0_view_transposed.m);
    D3DDevice_SetVertexShaderConstant4(WEIGHTED_CONSTANT_WORLD_1_VIEW,
                                       world_1_view_transposed.m);
    D3DDevice_SetVertexShaderConstant4(WEIGHTED_CONSTANT_WORLD_2_VIEW,
                                       world_2_view_transposed.m);
    skinned_constants_textures_set();
}

// make the pair for vertices of 0, 1 or 2 blend weights
int skinned_shader_pair_make(int weights)
{
    unsigned int unweighted[] = {
        DECLARATION_TOKEN_STREAM | 0,
        DECLARATION_FLOATS(VERTEX_INPUT_POSITION, 3),
        DECLARATION_FLOATS(VERTEX_INPUT_NORMAL, 3),
        DECLARATION_FLOATS(VERTEX_INPUT_TEXCOORD0, 2),
        DECLARATION_END,
    };
    unsigned int one_weight[] = {
        DECLARATION_TOKEN_STREAM | 0,
        DECLARATION_FLOATS(VERTEX_INPUT_POSITION, 3),
        DECLARATION_FLOATS(VERTEX_INPUT_WEIGHTS, 1),
        DECLARATION_FLOATS(VERTEX_INPUT_NORMAL, 3),
        DECLARATION_FLOATS(VERTEX_INPUT_TEXCOORD0, 2),
        DECLARATION_END,
    };
    unsigned int two_weights[] = {
        DECLARATION_TOKEN_STREAM | 0,
        DECLARATION_FLOATS(VERTEX_INPUT_POSITION, 3),
        DECLARATION_FLOATS(VERTEX_INPUT_WEIGHTS, 2),
        DECLARATION_FLOATS(VERTEX_INPUT_NORMAL, 3),
        DECLARATION_FLOATS(VERTEX_INPUT_TEXCOORD0, 2),
        DECLARATION_END,
    };
    switch (weights) {
    case 0:
        skinned_pair_unweighted =
            shader_pair_acquire(unweighted, skinned_program_unweighted, 0);
        return 0;
    case 1:
        skinned_pair_one_weight =
            shader_pair_acquire(one_weight, skinned_program_one_weight, 0);
        return 0;
    case 2:
        skinned_pair_two_weights =
            shader_pair_acquire(two_weights, skinned_program_two_weights, 0);
        return 0;
    }
    return E_FAIL;
}
