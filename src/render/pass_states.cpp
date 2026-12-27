// render state commands and their unused name tables

#include <d3d8.h>
#include <d3d8types.h>
#include "math/matrix.h"
#include "model/material.h"
#include "render/pass_states.h"
#include "render/state_cache.h"
#include "render/pass_states/text.inc"
#include "render/pass_states/values.inc"

struct StateValueName {
    unsigned int value;
    const char *name;
};

struct StateName {
    const char *name;
    StateValueName *values;
    unsigned int count; // of values
};

// a StateName's values and count
#define STATE_VALUE_NAMES(names) names, sizeof(names) / sizeof(names[0])

void state_command_apply(StateCommand *command);
void texture_stage_command_apply(int stage, StateCommand *command);

StateValueName blend_names[] = {
    {0, BLEND_NAMES_0_NAME_TEXT},
    {BLEND_NAMES_1_VALUE, BLEND_NAMES_1_NAME_TEXT},
    {BLEND_NAMES_2_VALUE, BLEND_NAMES_2_NAME_TEXT},
    {BLEND_NAMES_3_VALUE, BLEND_NAMES_3_NAME_TEXT},
    {BLEND_NAMES_4_VALUE, BLEND_NAMES_4_NAME_TEXT},
    {BLEND_NAMES_5_VALUE, BLEND_NAMES_5_NAME_TEXT},
    {BLEND_NAMES_6_VALUE, BLEND_NAMES_6_NAME_TEXT},
    {BLEND_NAMES_7_VALUE, BLEND_NAMES_7_NAME_TEXT},
    {BLEND_NAMES_8_VALUE, BLEND_NAMES_8_NAME_TEXT},
    {BLEND_NAMES_9_VALUE, BLEND_NAMES_9_NAME_TEXT},
    {BLEND_NAMES_10_VALUE, BLEND_NAMES_10_NAME_TEXT},
    {BLEND_NAMES_11_VALUE, BLEND_NAMES_11_NAME_TEXT},
    {BLEND_NAMES_12_VALUE, BLEND_NAMES_12_NAME_TEXT},
    {BLEND_NAMES_13_VALUE, BLEND_NAMES_13_NAME_TEXT},
    {BLEND_NAMES_14_VALUE, BLEND_NAMES_14_NAME_TEXT},
};

StateValueName cull_names[] = {
    {0, CULL_NAMES_0_NAME_TEXT},
    {CULL_NAMES_1_VALUE, CULL_NAMES_1_NAME_TEXT},
    {CULL_NAMES_2_VALUE, CULL_NAMES_2_NAME_TEXT},
};

StateValueName fill_names[] = {
    {FILL_NAMES_0_VALUE, FILL_NAMES_0_NAME_TEXT},
    {FILL_NAMES_1_VALUE, FILL_NAMES_1_NAME_TEXT},
    {FILL_NAMES_2_VALUE, FILL_NAMES_2_NAME_TEXT},
};

StateValueName depth_names[] = {
    {0, DEPTH_NAMES_0_NAME_TEXT},
    {DEPTH_NAMES_1_VALUE, DEPTH_NAMES_1_NAME_TEXT},
    {DEPTH_NAMES_2_VALUE, DEPTH_NAMES_2_NAME_TEXT},
};

// a texture stage's: its colour operations, alpha operations and arguments. no
// StateName lists the three
StateValueName color_op_names[] = {
    {COLOR_OP_NAMES_0_VALUE, COLOR_OP_NAMES_0_NAME_TEXT},
    {COLOR_OP_NAMES_1_VALUE, COLOR_OP_NAMES_1_NAME_TEXT},
    {COLOR_OP_NAMES_2_VALUE, COLOR_OP_NAMES_2_NAME_TEXT},
    {COLOR_OP_NAMES_3_VALUE, COLOR_OP_NAMES_3_NAME_TEXT},
    {COLOR_OP_NAMES_4_VALUE, COLOR_OP_NAMES_4_NAME_TEXT},
    {COLOR_OP_NAMES_5_VALUE, COLOR_OP_NAMES_5_NAME_TEXT},
    {COLOR_OP_NAMES_6_VALUE, COLOR_OP_NAMES_6_NAME_TEXT},
    {COLOR_OP_NAMES_7_VALUE, COLOR_OP_NAMES_7_NAME_TEXT},
    {COLOR_OP_NAMES_8_VALUE, COLOR_OP_NAMES_8_NAME_TEXT},
    {COLOR_OP_NAMES_9_VALUE, COLOR_OP_NAMES_9_NAME_TEXT},
    {COLOR_OP_NAMES_10_VALUE, COLOR_OP_NAMES_10_NAME_TEXT},
    {COLOR_OP_NAMES_11_VALUE, COLOR_OP_NAMES_11_NAME_TEXT},
    {COLOR_OP_NAMES_12_VALUE, COLOR_OP_NAMES_12_NAME_TEXT},
    {COLOR_OP_NAMES_13_VALUE, COLOR_OP_NAMES_13_NAME_TEXT},
    {COLOR_OP_NAMES_14_VALUE, COLOR_OP_NAMES_14_NAME_TEXT},
    {COLOR_OP_NAMES_15_VALUE, COLOR_OP_NAMES_15_NAME_TEXT},
    {COLOR_OP_NAMES_16_VALUE, COLOR_OP_NAMES_16_NAME_TEXT},
    {COLOR_OP_NAMES_17_VALUE, COLOR_OP_NAMES_17_NAME_TEXT},
    {COLOR_OP_NAMES_18_VALUE, COLOR_OP_NAMES_18_NAME_TEXT},
    {COLOR_OP_NAMES_19_VALUE, COLOR_OP_NAMES_19_NAME_TEXT},
    {COLOR_OP_NAMES_20_VALUE, COLOR_OP_NAMES_20_NAME_TEXT},
    {COLOR_OP_NAMES_21_VALUE, COLOR_OP_NAMES_21_NAME_TEXT},
    {COLOR_OP_NAMES_22_VALUE, COLOR_OP_NAMES_22_NAME_TEXT},
    {COLOR_OP_NAMES_23_VALUE, COLOR_OP_NAMES_23_NAME_TEXT},
};

StateValueName alpha_op_names[] = {
    {ALPHA_OP_NAMES_0_VALUE, ALPHA_OP_NAMES_0_NAME_TEXT},
    {ALPHA_OP_NAMES_1_VALUE, ALPHA_OP_NAMES_1_NAME_TEXT},
    {ALPHA_OP_NAMES_2_VALUE, ALPHA_OP_NAMES_2_NAME_TEXT},
    {ALPHA_OP_NAMES_3_VALUE, ALPHA_OP_NAMES_3_NAME_TEXT},
    {ALPHA_OP_NAMES_4_VALUE, ALPHA_OP_NAMES_4_NAME_TEXT},
    {ALPHA_OP_NAMES_5_VALUE, ALPHA_OP_NAMES_5_NAME_TEXT},
    {ALPHA_OP_NAMES_6_VALUE, ALPHA_OP_NAMES_6_NAME_TEXT},
    {ALPHA_OP_NAMES_7_VALUE, ALPHA_OP_NAMES_7_NAME_TEXT},
    {ALPHA_OP_NAMES_8_VALUE, ALPHA_OP_NAMES_8_NAME_TEXT},
    {ALPHA_OP_NAMES_9_VALUE, ALPHA_OP_NAMES_9_NAME_TEXT},
    {ALPHA_OP_NAMES_10_VALUE, ALPHA_OP_NAMES_10_NAME_TEXT},
    {ALPHA_OP_NAMES_11_VALUE, ALPHA_OP_NAMES_11_NAME_TEXT},
    {ALPHA_OP_NAMES_12_VALUE, ALPHA_OP_NAMES_12_NAME_TEXT},
    {ALPHA_OP_NAMES_13_VALUE, ALPHA_OP_NAMES_13_NAME_TEXT},
    {ALPHA_OP_NAMES_14_VALUE, ALPHA_OP_NAMES_14_NAME_TEXT},
    {ALPHA_OP_NAMES_15_VALUE, ALPHA_OP_NAMES_15_NAME_TEXT},
    {ALPHA_OP_NAMES_16_VALUE, ALPHA_OP_NAMES_16_NAME_TEXT},
    {ALPHA_OP_NAMES_17_VALUE, ALPHA_OP_NAMES_17_NAME_TEXT},
    {ALPHA_OP_NAMES_18_VALUE, ALPHA_OP_NAMES_18_NAME_TEXT},
    {ALPHA_OP_NAMES_19_VALUE, ""},
};

StateValueName argument_names[] = {
    {0, ARGUMENT_NAMES_0_NAME_TEXT},
    {ARGUMENT_NAMES_1_VALUE, ARGUMENT_NAMES_1_NAME_TEXT},
    {ARGUMENT_NAMES_2_VALUE, ARGUMENT_NAMES_2_NAME_TEXT},
    {ARGUMENT_NAMES_3_VALUE, ARGUMENT_NAMES_3_NAME_TEXT},
    {ARGUMENT_NAMES_4_VALUE, ARGUMENT_NAMES_4_NAME_TEXT},
    {ARGUMENT_NAMES_5_VALUE, ARGUMENT_NAMES_5_NAME_TEXT},
};

StateValueName flag_names[] = {
    {FLAG_NAMES_0_VALUE, FLAG_NAMES_0_NAME_TEXT},
    {0, FLAG_NAMES_1_NAME_TEXT},
};

StateValueName blend_op_names[] = {
    {BLEND_OP_NAMES_0_VALUE, BLEND_OP_NAMES_0_NAME_TEXT},
    {BLEND_OP_NAMES_1_VALUE, BLEND_OP_NAMES_1_NAME_TEXT},
    {BLEND_OP_NAMES_2_VALUE, BLEND_OP_NAMES_2_NAME_TEXT},
    {BLEND_OP_NAMES_3_VALUE, BLEND_OP_NAMES_3_NAME_TEXT},
    {BLEND_OP_NAMES_4_VALUE, BLEND_OP_NAMES_4_NAME_TEXT},
    {BLEND_OP_NAMES_5_VALUE, BLEND_OP_NAMES_5_NAME_TEXT},
    {BLEND_OP_NAMES_6_VALUE, BLEND_OP_NAMES_6_NAME_TEXT},
};

StateName render_state_names[] = {
    {RENDER_STATE_NAMES_0_NAME_TEXT, STATE_VALUE_NAMES(flag_names)},
    {RENDER_STATE_NAMES_1_NAME_TEXT, STATE_VALUE_NAMES(flag_names)},
    {RENDER_STATE_NAMES_2_NAME_TEXT, STATE_VALUE_NAMES(flag_names)},
    {RENDER_STATE_NAMES_3_NAME_TEXT, STATE_VALUE_NAMES(flag_names)},
    {RENDER_STATE_NAMES_4_NAME_TEXT, STATE_VALUE_NAMES(depth_names)},
    {RENDER_STATE_NAMES_5_NAME_TEXT, STATE_VALUE_NAMES(cull_names)},
    {RENDER_STATE_NAMES_6_NAME_TEXT, STATE_VALUE_NAMES(blend_names)},
    {RENDER_STATE_NAMES_7_NAME_TEXT, STATE_VALUE_NAMES(blend_names)},
    {RENDER_STATE_NAMES_8_NAME_TEXT, STATE_VALUE_NAMES(fill_names)},
    {RENDER_STATE_NAMES_9_NAME_TEXT, STATE_VALUE_NAMES(blend_op_names)},
};

void world_set_cached(const Matrix *matrix)
{
    // @hack link: expanding transform_set_cached here changes fs01_draw, which
    // inlines this function
    if (state_cache.transforms[D3DTS_WORLD] != matrix) {
        state_cache.transforms[D3DTS_WORLD] = matrix;
        D3DDevice::SetTransform(D3DTS_WORLD, (const D3DMATRIX *)matrix);
    }
}

void state_commands_apply(StateCommand *command)
{
    for (; command; command = command->next) {
        if (command->stage < 0) {
            state_command_apply(command);
        } else {
            texture_stage_command_apply(command->stage, command);
        }
    }
}

TextureStage *material_stage(Material *material, unsigned int index)
{
    if (index >= material->stage_count) {
        return 0;
    }
    TextureStage *stages = material->stages;
    if (material->lit) {
        stages = (TextureStage *)((char *)stages + sizeof(MeshLighting));
    }
    return &stages[index];
}

void state_commands_apply_with(StateCommand *command, void *material)
{
    for (; command; command = command->next) {
        if (command->stage == STATE_STAGE_MATERIAL) {
            switch (command->kind) {
            case STATE_CALL:
                ((StateCommandCall)command->first)(command->second);
                break;
            case STATE_CALL_WITH_MATERIAL:
                ((StateCommandMaterialCall)command->first)(command->second,
                                                           material);
                break;
            }
        } else if (command->stage == STATE_STAGE_NONE) {
            state_command_apply(command);
        } else {
            texture_stage_command_apply(command->stage, command);
        }
    }
}

void state_command_apply(StateCommand *command)
{
    switch (command->kind) {
    case STATE_TRANSFORM:
        transform_set_cached(command->first, (const Matrix *)command->second);
        break;
    case STATE_RENDER_TARGET:
        D3DDevice_SetRenderTarget((D3DSurface *)command->first,
                                  (D3DSurface *)command->second);
        break;
    case STATE_VIEWPORT:
        D3DDevice_SetViewport((const D3DVIEWPORT8 *)command->first);
        break;
    case STATE_RENDER_STATE:
        render_state_set_cached(command->first, command->second);
        break;
    case STATE_VERTEX_SHADER:
        vertex_shader_set_cached_inline(command->first);
        break;
    case STATE_PIXEL_SHADER:
        pixel_shader_set_cached((PixelShader *)command->first);
        break;
    case STATE_MATERIAL:
        material_set_cached((const D3DMATERIAL8 *)command->first);
        break;
    case STATE_CALL:
        ((StateCommandCall)command->first)(command->second);
        break;
    }
}

void texture_stage_command_apply(int stage, StateCommand *command)
{
    switch (command->kind) {
    case STATE_TEXTURE_STAGE_STATE:
        texture_stage_state_set_cached(stage, command->first, command->second);
        break;
    case STATE_TEXTURE_TRANSFORM:
        transform_set_cached(D3DTS_TEXTURE0 + stage,
                             (const Matrix *)command->second);
        break;
    case STATE_TEXTURE:
        texture_set_cached(stage, (D3DTexture *)command->first);
        break;
    }
}
