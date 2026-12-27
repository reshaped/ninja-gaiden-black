// Direct3D saves render state and targets before drawing a triangle that covers
// the target, then restores them

#include <d3d8.h>
#include <d3d8types.h>
#include "d3d8/device.h"
#include "d3d8/format.h"
#include "d3d8/own_draw.h"
#include "d3d8/pixel_shader.h"
#include "d3d8/push_buffer.h"
#include "d3d8/render_target.h"
#include "d3d8/resource.h"
#include "d3d8/section.h"
#include "d3d8/send.h"
#include "d3d8/state.h"
#include "d3d8/vertex_shader.h"
#include "d3d8/own_draw/values.inc"

// the words of Direct3D's own vertex program: two instructions
#define OWN_PROGRAM_WORDS (2 * VERTEX_INSTRUCTION_WORDS)

// input 0's two floats
#define NV097_SET_VERTEX_DATA2F_M 0x1880
// byte stride between NV097_SET_VERTEX_DATA2F_M inputs
#define VERTEX_DATA2F_STRIDE 8

// load count words of a program into the chip at instruction address, but not
// into the device's copy. all the commands must fit in PUSH_MARGIN bytes, the
// room push_begin leaves
inline void vertex_program_load(unsigned int address, const unsigned int *words,
                                unsigned int count)
{
    D3DDevice *device = D3D__pDevice;
    PushWord *put = push_begin(device);
    put = command_write(put, PUSH_COMMAND(NV097_SET_TRANSFORM_PROGRAM_LOAD, 1),
                        address);
    device->put = vertex_program_write(put, words, count);
}

static inline void stage_state_change(unsigned int stage, int state,
                                      unsigned int value)
{
    if (value != D3D__TextureState[stage][state]) {
        D3DDevice_SetTextureStageStateNotInline(stage, state, value);
    }
}

static inline void vertex_data_2f_set(int input, float x, float y)
{
    D3DDevice *device = D3D__pDevice;
    PushWord *put = push_begin(device);
    put[0] = PUSH_COMMAND(
        NV097_SET_VERTEX_DATA2F_M + input * VERTEX_DATA2F_STRIDE, 2);
    ((float *)put)[1] = x;
    ((float *)put)[2] = y;
    device->put = put + 3;
}

RenderStateSetter render_state_setters[D3DRS_MAX - D3DRS_DEFERRED_MAX] = {
    D3DDevice_SetRenderState_PSTextureModes,
    D3DDevice_SetRenderState_VertexBlend,
    D3DDevice_SetRenderState_FogColor,
    D3DDevice_SetRenderState_FillMode,
    D3DDevice_SetRenderState_BackFillMode,
    D3DDevice_SetRenderState_TwoSidedLighting,
    D3DDevice_SetRenderState_NormalizeNormals,
    D3DDevice_SetRenderState_ZEnable,
    D3DDevice_SetRenderState_StencilEnable,
    D3DDevice_SetRenderState_StencilFail,
    D3DDevice_SetRenderState_FrontFace,
    D3DDevice_SetRenderState_CullMode,
    D3DDevice_SetRenderState_TextureFactor,
    D3DDevice_SetRenderState_ZBias,
    D3DDevice_SetRenderState_LogicOp,
    D3DDevice_SetRenderState_EdgeAntiAlias,
    D3DDevice_SetRenderState_MultiSampleAntiAlias,
    D3DDevice_SetRenderState_MultiSampleMask,
    D3DDevice_SetRenderState_MultiSampleMode,
    D3DDevice_SetRenderState_MultiSampleRenderTargetMode,
    D3DDevice_SetRenderState_ShadowFunc,
    D3DDevice_SetRenderState_LineWidth,
    D3DDevice_SetRenderState_SampleAlpha,
    D3DDevice_SetRenderState_Dxt1NoiseEnable,
    D3DDevice_SetRenderState_YuvEnable,
    D3DDevice_SetRenderState_OcclusionCullEnable,
    D3DDevice_SetRenderState_StencilCullEnable,
    D3DDevice_SetRenderState_RopZCmpAlwaysRead,
    D3DDevice_SetRenderState_RopZRead,
    D3DDevice_SetRenderState_DoNotCullUncompressed,
};

// nothing in the game reads unread_3d49a8 or unread_3d49b0
float unread_3d49a8 = UNREAD_FLOAT_INITIAL;

float unread_3d49b0[4] = {
#include "d3d8/own_draw/unread_3d49b0.inc"
};

StateValue own_stage_states[OWN_STAGE_STATES] = {
#include "d3d8/own_draw/own_stage_states.inc"
};

StateValue own_render_states[OWN_RENDER_STATES] = {
#include "d3d8/own_draw/own_render_states.inc"
};

unsigned int own_program[OWN_PROGRAM_WORDS] = {
#include "d3d8/own_draw/own_program.inc"
};

void own_states_set()
{
    D3DDevice *device = D3D__pDevice;
    for (unsigned int i = 0; i < OWN_RENDER_STATES; i++) {
        int state = own_render_states[i].state;
        unsigned int value = own_render_states[i].value;
        if ((state < D3DRS_SIMPLE_MAX && (D3D__pDevice->flags & DEVICE_PURE)) ||
            value != D3D__RenderState[state]) {
            D3DDevice_SetRenderStateNotInline(state, value);
        }
    }
    for (unsigned int i = 0; i < OWN_STAGE_STATES; i++) {
        stage_state_change(0, own_stage_states[i].state,
                           own_stage_states[i].value);
    }
    D3DDevice_SetPixelShader(0);
    // the texture is filtered as D3DRS_SWAPFILTER asks, from stage 0 alone
    unsigned int filter = D3D__RenderState[D3DRS_SWAPFILTER];
    stage_state_change(0, D3DTSS_MINFILTER, filter);
    stage_state_change(0, D3DTSS_MAGFILTER, filter);
    stage_state_change(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    dirty_state_send();
    vertex_program_load(0, own_program, OWN_PROGRAM_WORDS);
    PushWord *put = push_begin(device);
    put = command_write_two(put,
                            PUSH_COMMAND(NV097_SET_TRANSFORM_EXECUTION_MODE, 2),
                            EXECUTION_MODE_PROGRAM, 0);
    put = command_write(put, PUSH_COMMAND(NV097_SET_TRANSFORM_PROGRAM_START, 1),
                        0);
    put[0] = PUSH_COMMAND(NV097_SET_CLIP_MIN, 2);
    ((float *)put)[1] = 0.0F;
    ((float *)put)[2] = DEPTH_D24_MAX;
    device->put = put + 3;
}

void own_states_save(SavedDrawState *saved)
{
    D3DDevice *device = D3D__pDevice;
    saved->pixel_shader = device->pixel_shader;
    saved->vertex_shader_handle = device->vertex_shader_handle;
    saved->stage_1_color_op = D3D__TextureState[1][D3DTSS_COLOROP];
    for (unsigned int i = 0; i < OWN_RENDER_STATES; i++) {
        saved->render_states[i] = D3D__RenderState[own_render_states[i].state];
    }
    for (unsigned int i = 0; i < OWN_STAGE_STATES; i++) {
        saved->stage_states[i] =
            D3D__TextureState[0][own_stage_states[i].state];
    }
    if (saved->pixel_shader) {
        for (unsigned int i = 0; i < PIXEL_SHADER_STATES; i++) {
            saved->shader_states[i] = D3D__RenderState[i];
        }
        saved->texture_modes = D3D__RenderState[D3DRS_PSTEXTUREMODES];
    }
}

void __stdcall own_states_restore(const SavedDrawState *saved)
{
    D3DDevice *device = D3D__pDevice;
    D3DDevice_SetPixelShader(saved->pixel_shader);
    unsigned int pure = device->flags & DEVICE_PURE;
    stage_state_change(1, D3DTSS_COLOROP, saved->stage_1_color_op);
    for (unsigned int i = 0; i < OWN_RENDER_STATES; i++) {
        int state = own_render_states[i].state;
        unsigned int value = saved->render_states[i];
        if (state < D3DRS_SIMPLE_MAX && (D3D__pDevice->flags & DEVICE_PURE)) {
            continue;
        }
        if (value != D3D__RenderState[state]) {
            D3DDevice_SetRenderStateNotInline(state, value);
        }
    }
    for (unsigned int i = 0; i < OWN_STAGE_STATES; i++) {
        stage_state_change(0, own_stage_states[i].state,
                           saved->stage_states[i]);
    }
    if (!pure) {
        if (saved->pixel_shader) {
            for (unsigned int i = 0; i < PIXEL_SHADER_STATES; i++) {
                // a shader without a final combiner leaves both final combiner
                // states unchanged
                // @hack spelling: each pass reads definition and tests both
                // words before checking the range of i. the range test could
                // come first and definition could move outside the loop
                const D3DPIXELSHADERDEF *definition =
                    saved->pixel_shader->definition;
                if (!definition->PSFinalCombinerInputsABCD &&
                    !definition->PSFinalCombinerInputsEFG &&
                    i >= D3DRS_PSFINALCOMBINERINPUTSABCD &&
                    i <= D3DRS_PSFINALCOMBINERINPUTSEFG) {
                    continue;
                }
                D3DDevice_SetRenderStateNotInline(i, saved->shader_states[i]);
            }
            D3DDevice_SetRenderStateNotInline(D3DRS_PSTEXTUREMODES,
                                              saved->texture_modes);
        }
        vertex_program_load(0, device->program[0], OWN_PROGRAM_WORDS);
    }
    PushWord *put = push_begin(device);
    unsigned int flags = device->vertex_shader->flags;
    if (!(flags & (VERTEX_SHADER_PRETRANSFORMED | VERTEX_SHADER_PROGRAM))) {
        put = command_write(put,
                            PUSH_COMMAND(NV097_SET_TRANSFORM_EXECUTION_MODE, 1),
                            EXECUTION_MODE_FIXED);
    } else {
        put = command_write_two(
            put, PUSH_COMMAND(NV097_SET_TRANSFORM_EXECUTION_MODE, 2),
            EXECUTION_MODE_PROGRAM, flags & VERTEX_SHADER_EXECUTION_MODE);
        put = command_write(put,
                            PUSH_COMMAND(NV097_SET_TRANSFORM_PROGRAM_START, 1),
                            device->vertex_shader_address);
    }
    device->put = viewport_write(put, device);
}

void own_targets_set(D3DDevice *device)
{
    D3DDevice_SetRenderTarget(device->buffers[1], 0);
    D3DDevice_SetTexture(0, (D3DTexture *)device->buffers[0]);
    D3DDevice_SetTexture(1, 0);
    D3DDevice_SetTexture(2, 0);
    D3DDevice_SetTexture(3, 0);
}

void own_targets_save(D3DDevice *device)
{
    device->saved_render_target = device->render_target;
    D3DResource_AddRef(device->saved_render_target);
    device->saved_depth_buffer = device->depth_buffer;
    if (device->saved_depth_buffer) {
        D3DResource_AddRef(device->saved_depth_buffer);
    }
    for (unsigned int i = 0; i < D3DTSS_MAXSTAGES; i++) {
        device->saved_textures[i] = device->textures[i];
        if (device->saved_textures[i]) {
            D3DResource_AddRef(device->saved_textures[i]);
        }
    }
    device->saved_viewport = device->viewport;
}

void own_targets_restore(D3DDevice *device)
{
    D3DDevice_SetRenderTarget(device->saved_render_target,
                              device->saved_depth_buffer);
    D3DDevice_SetViewport(&device->saved_viewport);
    D3DResource_Release(device->saved_render_target);
    if (device->saved_depth_buffer) {
        D3DResource_Release(device->saved_depth_buffer);
    }
    for (unsigned int i = 0; i < D3DTSS_MAXSTAGES; i++) {
        D3DDevice_SetTexture(i, (D3DTexture *)device->saved_textures[i]);
        if (device->saved_textures[i]) {
            D3DResource_Release(device->saved_textures[i]);
        }
    }
}

// extend one leg TRIANGLE_SIDE * width to the right of the origin and the other
// TRIANGLE_SIDE * height down. the hypotenuse passes beyond the far corner so
// one triangle covers the target
#define TRIANGLE_SIDE 4.0F

void own_triangle_draw(D3DDevice *device)
{
    float scale_x = device->target_scale_x;
    float scale_y = device->target_scale_y;
    unsigned int width = surface_width(device->render_target);
    unsigned int height = surface_height(device->render_target);
    float offset_x = 0.0F;
    float offset_y = 0.0F;
    unsigned int filter = D3D__TextureState[0][D3DTSS_MINFILTER];
    if (filter == D3DTEXF_QUINCUNX || filter == D3DTEXF_GAUSSIANCUBIC) {
        if (scale_x == 2.0F) {
            offset_x = 0.5F;
        }
        if (scale_y == 2.0F) {
            offset_y = 0.5F;
        }
    }
    device = D3D__pDevice;
    dirty_state_send();
    PushWord *put = push_begin(device);
    put[0] = PUSH_COMMAND(NV097_SET_BEGIN_END, 1);
    put[1] = D3DPT_TRIANGLELIST;
    device->put = put + 2;
    device->flags |= DEVICE_FENCE_HELD;
    vertex_data_2f_set(VERTEX_INPUT_TEXCOORD0, offset_x, offset_y);
    vertex_data_2f_set(VERTEX_INPUT_POSITION, 0.0F, 0.0F);
    vertex_data_2f_set(VERTEX_INPUT_TEXCOORD0,
                       (float)width * scale_x * TRIANGLE_SIDE + offset_x,
                       offset_y);
    vertex_data_2f_set(VERTEX_INPUT_POSITION, (float)width * TRIANGLE_SIDE,
                       0.0F);
    vertex_data_2f_set(VERTEX_INPUT_TEXCOORD0, offset_x,
                       (float)height * scale_y * TRIANGLE_SIDE + offset_y);
    vertex_data_2f_set(VERTEX_INPUT_POSITION, 0.0F,
                       (float)height * TRIANGLE_SIDE);
    primitive_end();
}
