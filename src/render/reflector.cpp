#include <d3d8.h>
#include <d3dx8math.h>
#include <math.h>
#include <string.h>
#include "file/pointer_word.h"
#include "camera/view.h"
#include "d3d8/vertex_shader.h"
#include "game/play.h"
#include "map/frame.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "render/mirror.h"
#include "render/pass_states.h"
#include "render/reflector.h"
#include "render/shader.h"
#include "render/state_cache.h"
#include "system/main.h"

void reflector_mirror_states_set(Reflector *reflector);
void texture_stage_0_wrap_set(void);
ShaderPair *reflector_pair_mirror_and_screen_acquire(void);
ShaderPair *reflector_pair_screen_acquire(void);
void reflector_bump_kind_update(Reflector *reflector);

// one word for program type and length, followed by instructions
#define PROGRAM_WORDS(instructions)                                            \
    (1 + (instructions) * VERTEX_INSTRUCTION_WORDS)

unsigned int reflector_mirror_stage_1_declaration[5] = {
#include "render/reflector/reflector_mirror_stage_1_declaration.inc"
};

unsigned int reflector_mirror_stage_0_declaration[5] = {
#include "render/reflector/reflector_mirror_stage_0_declaration.inc"
};

unsigned int reflector_mirror_unbound_declaration[5] = {
#include "render/reflector/reflector_mirror_unbound_declaration.inc"
};

unsigned int reflector_mirror_stage_1_program[PROGRAM_WORDS(47)] = {
#include "render/reflector/reflector_mirror_stage_1_program.inc"
};

unsigned int reflector_mirror_stage_0_program[PROGRAM_WORDS(47)] = {
#include "render/reflector/reflector_mirror_stage_0_program.inc"
};

unsigned int reflector_mirror_unbound_program[PROGRAM_WORDS(50)] = {
#include "render/reflector/reflector_mirror_unbound_program.inc"
};

unsigned int reflector_bump_declaration[5] = {
#include "render/reflector/reflector_bump_declaration.inc"
};

unsigned int reflector_bump_program[PROGRAM_WORDS(26)] = {
#include "render/reflector/reflector_bump_program.inc"
};

Reflector reflectors[REFLECTORS];

Reflector *reflector_start(ModelFile *file, const ReflectorDesc *desc)
{
    unsigned int i;
    Reflector *reflector;
    if (reflector_find(file, desc->id)) {
        return 0;
    }
    for (reflector = reflectors, i = 0; i < REFLECTORS; i++, reflector++) {
        if (reflector->used == 0) {
            break;
        }
    }
    if (i == REFLECTORS) {
        return 0;
    }
    reflector->used = 1;
    reflector->id = desc->id;
    reflector->file = file;
    vector_copy(&reflector->point, &desc->point);
    vector_copy(&reflector->normal, &desc->normal);
    vector_copy(&reflector->color, &desc->color);
    vector_copy(&reflector->second_color, &desc->second_color);
    reflector->distortion = desc->distortion;
    reflector->fresnel_base = desc->fresnel_base;
    reflector->fresnel_scale = desc->fresnel_scale;
    reflector->mirror_id = desc->mirror_id;
    reflector->kind = desc->kind;
    reflector->bump_sizes[0] = desc->bump_sizes[0];
    reflector->bump_sizes[1] = desc->bump_sizes[1];
    reflector->bump_sizes[2] = desc->bump_sizes[2];
    vector_copy(&reflector->constant_c112, &desc->constant_c112);
    D3DXMatrixScaling(&reflector->bump_0_scale, 0.5F, 1.0F, 1.0F);
    // @bug memory: texture_index, updated_frame and bumps survive slot reuse.
    // while paused, reflector_bump_kind_update cannot refresh them and the old
    // index may exceed the texture array
    reflector->texture_count = desc->texture_count;
    reflector->textures = WORD_AS_POINTER(int *, desc->textures);
    reflector->stage_3_texture = desc->stage_3_texture;
    switch (desc->kind) {
    case REFLECTOR_MIRROR_STAGE_1:
        reflector->pair =
            shader_pair_acquire(reflector_mirror_stage_1_declaration,
                                reflector_mirror_stage_1_program, 0);
        break;
    case REFLECTOR_MIRROR_STAGE_0:
        reflector->pair =
            shader_pair_acquire(reflector_mirror_stage_0_declaration,
                                reflector_mirror_stage_0_program, 0);
        break;
    case REFLECTOR_MIRROR_UNBOUND:
        reflector->pair =
            shader_pair_acquire(reflector_mirror_unbound_declaration,
                                reflector_mirror_unbound_program, 0);
        break;
    case REFLECTOR_BUMP_MIRROR_AND_SCREEN:
        reflector->pair = reflector_pair_mirror_and_screen_acquire();
        break;
    case REFLECTOR_BUMP_SCREEN:
        reflector->pair = reflector_pair_screen_acquire();
        break;
    case REFLECTOR_WIRE:
        reflector->pair = shader_pair_acquire(0, 0, 0);
        break;
    }
    return reflector;
}

Reflector *reflector_find(ModelFile *file, int id)
{
    Reflector *reflector = reflectors;
    for (unsigned int i = 0; i < REFLECTORS; i++, reflector++) {
        if (reflector->used == 1 && reflector->file == file &&
            reflector->id == id) {
            return reflector;
        }
    }
    return 0;
}

void reflector_queue(ModelNode *node, int id)
{
    Reflector *reflector = reflectors;
    for (unsigned int i = 0; i < REFLECTORS; i++, reflector++) {
        if (reflector->used == 1 && reflector->id == id) {
            switch (reflector->kind) {
            case REFLECTOR_MIRROR_STAGE_1:
            case REFLECTOR_MIRROR_STAGE_0:
            case REFLECTOR_MIRROR_UNBOUND:
                shader_pair_queue(
                    reflector->pair, node, PASS_STATES_MESH, 0, 0,
                    STATE_MATERIAL_CALLBACK(reflector_mirror_states_set),
                    (StateWord)reflector,
                    STATE_CALLBACK(texture_stage_0_wrap_set),
                    (StateWord)reflector);
                break;
            case REFLECTOR_BUMP_MIRROR_AND_SCREEN:
            case REFLECTOR_BUMP_SCREEN:
                if (!world_paused) {
                    reflector_bump_kind_update(reflector);
                }
                shader_pair_queue(
                    reflector->pair, node, PASS_STATES_MESH,
                    STATE_CALLBACK(fog_states_save), (StateWord)reflector,
                    STATE_MATERIAL_CALLBACK(reflector_bump_states_set),
                    (StateWord)reflector,
                    STATE_CALLBACK(reflector_bump_states_restore),
                    (StateWord)reflector);
                break;
            case REFLECTOR_WIRE:
                shader_pair_queue(
                    reflector->pair, node, PASS_STATES_MESH, 0, 0,
                    STATE_MATERIAL_CALLBACK(reflector_wire_states_set),
                    (StateWord)reflector, STATE_CALLBACK(fill_solid_set),
                    (StateWord)reflector);
                break;
            }
            return;
        }
    }
}

// the vertex shader constants for a transposed matrix, in four registers
#define REFLECTOR_CONSTANT_CLIP 96 // onto the screen
#define REFLECTOR_CONSTANT_VIEW 100
#define REFLECTOR_CONSTANT_MIRRORED_CLIP 126 // onto the mirror's target

void reflector_mirror_states_set(Reflector *reflector)
{
    if (reflector->mirror_id != REFLECTOR_NO_MIRROR) {
        Mirror *mirror = mirror_find_id(reflector->mirror_id);
        // @bug logic: a missing mirror leaves the previous draw's shader
        // constants active
        if (!mirror) {
            return;
        }
        // @bug memory: mirror_target is null if the target pool was full
        D3DTexture *texture = mirror->mirror_target->color_texture;
        switch (reflector->kind) {
        case REFLECTOR_MIRROR_STAGE_1:
            texture_set_cached(1, texture);
            texture_set_cached(2, 0);
            texture_stage_state_set_cached_inline(2, D3DTSS_COLOROP,
                                                  D3DTOP_DISABLE);
            texture_stage_state_set_cached_inline(2, D3DTSS_ALPHAOP,
                                                  D3DTOP_DISABLE);
            break;
        case REFLECTOR_MIRROR_STAGE_0:
            texture_set_cached(0, texture);
            break;
        }
    }
    Vector c104 = {1.0F, 1.0F, 1.0F, 1.0F};
    Vector c105 = {0.5F, 0.5F, 0.5F, 0.5F};
    Vector c106 = {0.0F, 0.0F, 0.0F, 0.0F};
    Vector c107 = {0.0F, 0.0F, -2.0F, 0.0F};
    Vector c108 = {0.0F, 0.0F, 1.0F, 0.0F};
    Vector c109 = reflector->color;
    Vector c110 = reflector->second_color;
    Vector c111 = {1.0F, -1.0F, 1.0F, 1.0F};
    Vector c112 = {0.5F, -0.5F, 0.5F, 0.5F};
    Vector c113 = {reflector->distortion, reflector->distortion,
                   reflector->distortion, 0.0F};
    Vector c114 = {0.0F, 1.0F, 0.0F, 0.0F};
    Vector c115 = reflector->color;
    Vector c116 = reflector->second_color;
    Vector c117 = {0.0F, 0.0F, -1.0F, 0.0F};
    Vector c118 = {1.0F, 0.5F, 3.0F, 0.15F};
    Vector c119 = {1.0F, reflector->fresnel_scale, reflector->fresnel_base,
                   0.0F};
    __declspec(align(16)) Matrix work;
    matrix_copy_inline(&work, &matrix_current);
    matrix_copy_inline(&matrix_current,
                       &map_frames[map_frame_current].to_world);
    Vector point;
    matrix_transform_point(&matrix_current, &point.x, &reflector->point.x);
    Vector normal;
    matrix_transform_direction(&matrix_current, &normal.x,
                               &reflector->normal.x);
    matrix_copy_inline(&matrix_current, &work);
    camera_mirrored_matrices(&reflector->view, &reflector->projection, &normal,
                             &point.x);
    D3DDevice_SetVertexShaderConstant1(104, &c104.x);
    D3DDevice_SetVertexShaderConstant1(105, &c105.x);
    D3DDevice_SetVertexShaderConstant1(106, &c106.x);
    D3DDevice_SetVertexShaderConstant1(107, &c107.x);
    D3DDevice_SetVertexShaderConstant1(108, &c108.x);
    D3DDevice_SetVertexShaderConstant1(109, &c109.x);
    D3DDevice_SetVertexShaderConstant1(110, &c110.x);
    D3DDevice_SetVertexShaderConstant1(111, &c111.x);
    D3DDevice_SetVertexShaderConstant1(112, &c112.x);
    D3DDevice_SetVertexShaderConstant1(113, &c113.x);
    D3DDevice_SetVertexShaderConstant1(114, &c114.x);
    D3DDevice_SetVertexShaderConstant1(115, &c115.x);
    D3DDevice_SetVertexShaderConstant1(116, &c116.x);
    D3DDevice_SetVertexShaderConstant1(117, &c117.x);
    D3DDevice_SetVertexShaderConstant1(118, &c118.x);
    D3DDevice_SetVertexShaderConstant1(119, &c119.x);
    work = *state_cache.transforms[D3DTS_WORLD];
    __declspec(align(16)) Matrix view;
    __declspec(align(16)) Matrix clip;
    D3DXMatrixMultiply(&view, &work, &camera_matrices.view);
    D3DXMatrixMultiply(&clip, &view, &camera_matrices.projection);
    D3DXMatrixTranspose(&clip, &clip);
    D3DDevice_SetVertexShaderConstant4(REFLECTOR_CONSTANT_CLIP, clip.m);
    D3DXMatrixTranspose(&view, &view);
    D3DDevice_SetVertexShaderConstant4(REFLECTOR_CONSTANT_VIEW, view.m);
    D3DXMatrixMultiply(&view, &work, &reflector->view);
    D3DXMatrixMultiply(&clip, &view, &reflector->projection);
    D3DXMatrixTranspose(&clip, &clip);
    D3DDevice_SetVertexShaderConstant4(REFLECTOR_CONSTANT_MIRRORED_CLIP,
                                       clip.m);
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 1);
    render_state_set_cached_inline(D3DRS_LIGHTING, 0);
    // @bug memory: state_cache retains the address of the local work matrix.
    // the next part can reuse that address for matrix_current and read it back
    // as the world transform. the cache then skips later updates at that
    // address
    transform_set_cached(D3DTS_WORLD, &work);
}

void texture_stage_0_wrap_set(void)
{
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
}

// stage 0's texture bends the lookups of stages 1 to 3
#define REFLECTOR_BUMP_TEXTURE_MODES                                           \
    PS_TEXTUREMODES(PS_TEXTUREMODES_PROJECT2D, PS_TEXTUREMODES_BUMPENVMAP,     \
                    PS_TEXTUREMODES_BUMPENVMAP, PS_TEXTUREMODES_BUMPENVMAP)
// the mirror on stage 1 and the screen on stage 2, mixed by stage 3's alpha.
// only the screen's share is fogged
ShaderPair *reflector_pair_mirror_and_screen_acquire(void)
{
    D3DPIXELSHADERDEF definition;
    memset(&definition, 0, sizeof(definition));
    // @hack redundant: both shader setups repeat zero stores after memset
    definition.PSCombinerCount = PS_COMBINERCOUNT(
        2, PS_COMBINERCOUNT_UNIQUE_C0 | PS_COMBINERCOUNT_UNIQUE_C1 |
               PS_COMBINERCOUNT_MUX_MSB);
    definition.PSTextureModes = REFLECTOR_BUMP_TEXTURE_MODES;
    definition.PSInputTexture = 0;
    definition.PSDotMapping = 0;
    definition.PSCompareMode = 0;
    definition.PSRGBInputs[0] = PS_COMBINERINPUTS(
        (PS_REGISTER_T0 + 3) | PS_CHANNEL_ALPHA |
            PS_INPUTMAPPING_SIGNED_IDENTITY,
        (PS_REGISTER_T0 + 1) | PS_INPUTMAPPING_SIGNED_IDENTITY,
        PS_REGISTER_ZERO, PS_REGISTER_ZERO);
    definition.PSAlphaInputs[0] = 0;
    definition.PSRGBOutputs[0] = PS_COMBINEROUTPUTS(
        PS_REGISTER_R0, PS_REGISTER_DISCARD, PS_REGISTER_DISCARD, 0);
    definition.PSAlphaOutputs[0] = 0;
    definition.PSConstant0[0] = 0;
    definition.PSConstant1[0] = 0;
    definition.PSRGBInputs[1] = PS_COMBINERINPUTS(
        (PS_REGISTER_T0 + 2) | PS_INPUTMAPPING_SIGNED_IDENTITY,
        (PS_REGISTER_T0 + 3) | PS_CHANNEL_ALPHA |
            PS_INPUTMAPPING_UNSIGNED_INVERT,
        PS_REGISTER_ZERO, PS_REGISTER_ZERO);
    definition.PSAlphaInputs[1] = 0;
    definition.PSRGBOutputs[1] = PS_COMBINEROUTPUTS(
        PS_REGISTER_R1, PS_REGISTER_DISCARD, PS_REGISTER_DISCARD, 0);
    definition.PSAlphaOutputs[1] = 0;
    definition.PSConstant0[1] = 0;
    definition.PSConstant1[1] = 0;
    definition.PSFinalCombinerInputsABCD =
        PS_COMBINERINPUTS(PS_REGISTER_FOG | PS_CHANNEL_ALPHA, PS_REGISTER_R1,
                          PS_REGISTER_FOG, PS_REGISTER_R0);
    definition.PSFinalCombinerInputsEFG =
        PS_COMBINERINPUTS(PS_REGISTER_ZERO, PS_REGISTER_ZERO,
                          (PS_REGISTER_T0 + 2) | PS_CHANNEL_ALPHA,
                          PS_FINALCOMBINERSETTING_CLAMP_SUM);
    definition.PSFinalCombinerConstant0 = 0;
    definition.PSFinalCombinerConstant1 = 0;
    definition.PSC0Mapping = NO_CONSTANTS;
    definition.PSC1Mapping = NO_CONSTANTS;
    definition.PSFinalCombinerConstants = NO_FINAL_CONSTANTS;
    // @bug logic: shader pairs use addresses as keys.
    // reflector_pair_screen_acquire can reuse this stack address for a
    // different definition and receive this still-active pair
    return shader_pair_acquire(reflector_bump_declaration,
                               reflector_bump_program, &definition);
}

// the screen on stage 2, fogged
ShaderPair *reflector_pair_screen_acquire(void)
{
    D3DPIXELSHADERDEF definition;
    memset(&definition, 0, sizeof(definition));
    definition.PSCombinerCount = PS_COMBINERCOUNT(
        1, PS_COMBINERCOUNT_UNIQUE_C0 | PS_COMBINERCOUNT_UNIQUE_C1 |
               PS_COMBINERCOUNT_MUX_MSB);
    definition.PSTextureModes = REFLECTOR_BUMP_TEXTURE_MODES;
    definition.PSInputTexture = 0;
    definition.PSDotMapping = 0;
    definition.PSCompareMode = 0;
    definition.PSRGBInputs[0] = PS_COMBINERINPUTS(
        (PS_REGISTER_T0 + 2) | PS_INPUTMAPPING_SIGNED_IDENTITY, PS_REGISTER_ONE,
        PS_REGISTER_ZERO, PS_REGISTER_ZERO);
    definition.PSAlphaInputs[0] = 0;
    definition.PSRGBOutputs[0] = PS_COMBINEROUTPUTS(
        PS_REGISTER_R0, PS_REGISTER_DISCARD, PS_REGISTER_DISCARD, 0);
    definition.PSAlphaOutputs[0] = 0;
    definition.PSConstant0[0] = 0;
    definition.PSConstant1[0] = 0;
    definition.PSFinalCombinerInputsABCD =
        PS_COMBINERINPUTS(PS_REGISTER_FOG | PS_CHANNEL_ALPHA, PS_REGISTER_R0,
                          PS_REGISTER_FOG, PS_REGISTER_ZERO);
    definition.PSFinalCombinerInputsEFG =
        PS_COMBINERINPUTS(PS_REGISTER_ZERO, PS_REGISTER_ZERO,
                          (PS_REGISTER_T0 + 2) | PS_CHANNEL_ALPHA,
                          PS_FINALCOMBINERSETTING_CLAMP_SUM);
    definition.PSFinalCombinerConstant0 = 0;
    definition.PSFinalCombinerConstant1 = 0;
    definition.PSC0Mapping = NO_CONSTANTS;
    definition.PSC1Mapping = NO_CONSTANTS;
    definition.PSFinalCombinerConstants = NO_FINAL_CONSTANTS;
    return shader_pair_acquire(reflector_bump_declaration,
                               reflector_bump_program, &definition);
}

// align the bump maps with the camera heading. advance the texture once per
// unpaused frame
void reflector_bump_kind_update(Reflector *reflector)
{
    Matrix scale_0;
    D3DXMatrixScaling(&scale_0, reflector->bump_sizes[0],
                      reflector->bump_sizes[0], reflector->bump_sizes[0]);
    Matrix scale_1;
    D3DXMatrixScaling(&scale_1, reflector->bump_sizes[1],
                      reflector->bump_sizes[1], reflector->bump_sizes[1]);
    Matrix scale_2;
    D3DXMatrixScaling(&scale_2, reflector->bump_sizes[2],
                      reflector->bump_sizes[2], reflector->bump_sizes[2]);
    D3DVECTOR direction;
    direction.x = camera.target.x - camera.position.x;
    direction.z = camera.target.z - camera.position.z;
    Matrix turn;
    D3DXMatrixRotationZ(&turn, atan2(direction.z, -direction.x) -
                                   QUARTER_TURN_RADIANS);
    D3DXMatrixMultiply(&reflector->bumps[0], &scale_0, &turn);
    D3DXMatrixMultiply(&reflector->bumps[0], &reflector->bumps[0],
                       &reflector->bump_0_scale);
    D3DXMatrixMultiply(&reflector->bumps[1], &scale_1, &turn);
    D3DXMatrixMultiply(&reflector->bumps[2], &scale_2, &turn);
    if (!world_paused && system_state.frame_count != reflector->updated_frame) {
        if (reflector->texture_count > 0) {
            reflector->texture_index =
                (reflector->texture_index + 1) % reflector->texture_count;
        }
        reflector->updated_frame = system_state.frame_count;
    }
}
