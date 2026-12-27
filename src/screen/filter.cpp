#include <d3d8.h>
#include <d3d8types.h>
#include <string.h>
#include <xgraphics.h>
#include "d3d8/render_target.h"
#include "d3d8/vertex_shader.h"
#include "math/matrix_stack.h"
#include "model/mesh.h"
#include "model/model.h"
#include "render/color.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "render/pass_states.h"
#include "render/shader.h"
#include "render/state_cache.h"
#include "render/vertex.h"
#include "screen/filter.h"
#include "screen/screen.h"
#include "system/main.h"

#define FILTER_PASS_TAPS 4
// pixel stride for halving the image along the pass direction
#define FILTER_PASS_STEP 2
#define TAPS_A_DRAW 4 // one for each texture stage

// the source taken x and y steps from each pixel, times weight
struct TextureTap {
    float weight; // from -1 to 1
    float x;
    float y;
};

// D3DFVF_XYZRHW | D3DFVF_TEX4
struct TapVertex {
    float position[4];
    float uv[TAPS_A_DRAW][2];
};

void screen_filter_target_begin(int);
void screen_filter_target_end(int);
int texture_taps_draw(D3DTexture *target, D3DTexture *source,
                      unsigned int count, const TextureTap *taps,
                      unsigned int step_x, unsigned int step_y, D3DRECT *to,
                      D3DRECT *from);
void screen_filter_texture_clear(void);
void screen_filter_alias_set(void);
void screen_filter_blur(void);
void screen_filter_glow(void);
void screen_filter_shade(void);

// filter the entire source into the target's upper left. divide width by step_x
// and height by step_y. return target
static inline D3DTexture *
texture_taps_into(D3DTexture *target, D3DTexture *source, unsigned int count,
                  const TextureTap *taps, unsigned int step_x,
                  unsigned int step_y)
{
    texture_taps_draw(target, source, count, taps, step_x, step_y, 0, 0);
    return target;
}

static inline bool format_is_swizzled(unsigned int format)
{
    switch (format) {
    case D3DFMT_L8:
    case D3DFMT_AL8:
    case D3DFMT_A1R5G5B5:
    case D3DFMT_X1R5G5B5:
    case D3DFMT_A4R4G4B4:
    case D3DFMT_R5G6B5:
    case D3DFMT_A8R8G8B8:
    case D3DFMT_X8R8G8B8:
    case D3DFMT_P8:
    case D3DFMT_A8:
    case D3DFMT_A8L8:
    case D3DFMT_R6G5B5:
    case D3DFMT_G8B8:
    case D3DFMT_R8B8:
    case D3DFMT_D24S8:
    case D3DFMT_F24S8:
    case D3DFMT_D16:
    case D3DFMT_F16:
    case D3DFMT_L16:
    case D3DFMT_V16U16:
    case D3DFMT_R5G5B5A1:
    case D3DFMT_R4G4B4A4:
    case D3DFMT_A8B8G8R8:
    case D3DFMT_B8G8R8A8:
    case D3DFMT_R8G8B8A8:
        return true;
    }
    return false;
}

Vector screen_filter_constant_0 = {
#include "screen/filter/screen_filter_constant_0.inc"
};

// the glow's colour, red, green and blue, from 0 to 1
Vector screen_filter_constant_1 = {
#include "screen/filter/screen_filter_constant_1.inc"
};

Vector screen_filter_tint = {
#include "screen/filter/screen_filter_tint.inc"
};

TextureTap screen_filter_taps_down[FILTER_PASS_TAPS] = {
#include "screen/filter/screen_filter_taps_down.inc"
};

TextureTap screen_filter_taps_across[FILTER_PASS_TAPS] = {
#include "screen/filter/screen_filter_taps_across.inc"
};

// a linear texture over the render target
D3DTexture screen_filter_alias;

D3DTexture *screen_filter_texture = 0;

D3DTexture *screen_filter_work_a = 0;

D3DTexture *screen_filter_work_b = 0;

D3DTexture *screen_filter_work_c = 0;

// the work texture the last blur ended in
D3DTexture *screen_filter_result = 0;

PixelShader *screen_filter_taps_shader = 0;
PixelShader *screen_filter_glow_shader = 0;
PixelShader *screen_filter_texture_shader = 0;
PixelShader *screen_filter_shade_shader = 0;

// the frame's, with a reference to each, while a mesh draws into
// screen_filter_texture
D3DSurface *screen_filter_saved_target = 0;
D3DSurface *screen_filter_saved_depth = 0;

int screen_filter_mode = SCREEN_FILTER_OFF;

// system_state.frame_count at screen_filter_texture's last clear
int screen_filter_cleared_frame = 0;

void screen_filter_reset(void)
{
    screen_filter_constant_0.x = 0.6F;
    screen_filter_constant_0.y = 0.6F;
    screen_filter_constant_0.z = 0.6F;
    screen_filter_constant_1.x = 0.6F;
    screen_filter_constant_1.y = 1.0F;
    screen_filter_constant_1.z = 0.95F;
    screen_filter_mode = SCREEN_FILTER_OFF;
    screen_filter_texture = 0;
    screen_filter_work_a = 0;
    screen_filter_work_b = 0;
    screen_filter_work_c = 0;
    screen_filter_tint.x = 0.7F;
    screen_filter_tint.y = 0.7F;
    screen_filter_tint.z = 0.7F;
}

PassStates *screen_filter_states_queue(Model *model, PassStates *states,
                                       int index)
{
    Mesh *mesh = model_mesh(model, index);
    if (steps_left().count) {
        return 0;
    }
    if (screen_filter_mode != SCREEN_FILTER_BLUR) {
        return 0;
    }
    if (!screen_filter_texture) {
        return 0;
    }
    if (system_state.frame_count != screen_filter_cleared_frame) {
        screen_filter_texture_clear();
    }
    screen_filter_cleared_frame = system_state.frame_count;
    for (unsigned int part = 0; part < mesh->part_count; part++) {
        PassStates *part_states = pass_states_find_or_add(&states, part);
        if (!part_states) {
            return states;
        }
        // @bug memory: the pool is tested for one command, and two are written.
        // with one left, the second lands past the pool's end
        StateCommand *command = state_command_next();
        if (!command) {
            return states;
        }
        command->kind = STATE_CALL;
        command->stage = STATE_STAGE_NONE;
        command->first = (StateWord)STATE_CALLBACK(screen_filter_target_begin);
        command->second = 0;
        command->next = part_states->draw;
        part_states->draw = command;
        command++;
        command->kind = STATE_CALL;
        command->stage = STATE_STAGE_NONE;
        command->first = (StateWord)STATE_CALLBACK(screen_filter_target_end);
        command->second = 0;
        command->next = part_states->after;
        part_states->after = command;
        command++;
        state_command_count = command - state_commands;
        if (state_command_count >= STATE_COMMANDS) {
            return states;
        }
    }
    return states;
}

// draw into screen_filter_texture, with the frame's depth buffer
void screen_filter_target_begin(int)
{
    D3DDevice_SetScreenSpaceOffset(-0.5F, -0.5F);
    screen_filter_saved_target = D3DDevice_GetRenderTarget();
    screen_filter_saved_depth = D3DDevice_GetDepthStencilSurface();
    // @bug memory: releasing the surface dereferences null if allocation fails
    D3DSurface *surface = D3DTexture_GetSurfaceLevel2(screen_filter_texture, 0);
    D3DDevice_SetRenderTarget(surface, screen_filter_saved_depth);
    D3DResource_Release(surface);
}

// the screen's offset is left at 0, not put back
void screen_filter_target_end(int)
{
    D3DDevice_SetRenderTarget(screen_filter_saved_target,
                              screen_filter_saved_depth);
    if (screen_filter_saved_target) {
        D3DResource_Release(screen_filter_saved_target);
    }
    if (screen_filter_saved_depth) {
        D3DResource_Release(screen_filter_saved_depth);
    }
    D3DDevice_SetScreenSpaceOffset_inline(0.0F, 0.0F);
}

#define SIGNED_INPUT(input) ((input) | PS_INPUTMAPPING_SIGNED_IDENTITY)

// sum four taps in pairs with A * B + C * D. A and C supply weights, B and D
// the texture samples. combiner constants are unsigned, so negate the input for
// a negative weight
#define TAP_TEXTURES(first, channel)                                           \
    PS_COMBINERINPUTS(PS_REGISTER_ZERO | (channel),                            \
                      SIGNED_INPUT(PS_REGISTER_T0 + (first)) | (channel),      \
                      PS_REGISTER_ZERO | (channel),                            \
                      SIGNED_INPUT(PS_REGISTER_T0 + (first) + 1) | (channel))
#define TAP_WEIGHTS                                                            \
    PS_COMBINERINPUTS(SIGNED_INPUT(PS_REGISTER_C0), PS_REGISTER_ZERO,          \
                      SIGNED_INPUT(PS_REGISTER_C1), PS_REGISTER_ZERO)

// sum taps in groups of TAPS_A_DRAW. tap offsets are multiples of step_x and
// step_y in pixels. null from selects the whole source. null to starts at the
// top left, with from's width divided by step_x and its height by step_y.
// leaves the screen offset at zero
int texture_taps_draw(D3DTexture *target, D3DTexture *source,
                      unsigned int count, const TextureTap *taps,
                      unsigned int step_x, unsigned int step_y, D3DRECT *to,
                      D3DRECT *from)
{
    D3DDevice_SetScreenSpaceOffset_inline(-0.5F, -0.5F);
    D3DSurface *saved_target = D3DDevice_GetRenderTarget();
    D3DSurface *saved_depth = D3DDevice_GetDepthStencilSurface();
    // @bug memory: releasing the surface dereferences null if allocation fails
    D3DSurface *surface = D3DTexture_GetSurfaceLevel2(target, 0);
    D3DDevice_SetRenderTarget(surface, 0);
    D3DResource_Release(surface);
    D3DSURFACE_DESC source_description;
    D3DTexture_GetLevelDesc(source, 0, &source_description);
    // @hack redundant: neither the target description nor the far corner copied
    // to default_to is used
    D3DSURFACE_DESC target_description;
    D3DTexture_GetLevelDesc(target, 0, &target_description);
    D3DRECT whole_source;
    whole_source.x1 = 0;
    whole_source.y1 = 0;
    whole_source.x2 = source_description.Width;
    whole_source.y2 = source_description.Height;
    if (!from) {
        from = &whole_source;
    }
    D3DRECT default_to;
    default_to.x1 = 0;
    default_to.y1 = 0;
    default_to.x2 = target_description.Width;
    default_to.y2 = target_description.Height;
    if (!to) {
        default_to.x2 = (from->x2 - from->x1) / step_x;
        default_to.y2 = (from->y2 - from->y1) / step_y;
        to = &default_to;
    }
    render_states_default();
    render_state_set_cached_inline(D3DRS_LIGHTING, 0);
    render_state_set_cached_inline(D3DRS_FILLMODE, D3DFILL_SOLID);
    render_state_set_cached_inline(D3DRS_ALPHATESTENABLE, 0);
    render_state_set_cached_inline(D3DRS_ZENABLE, D3DZB_FALSE);
    render_state_set_cached_inline(D3DRS_STENCILENABLE, 0);
    render_state_set_cached_inline(D3DRS_FOGENABLE, 0);
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 0);
    render_state_set_cached_inline(D3DRS_BLENDOP, D3DBLENDOP_ADD);
    render_state_set_cached_inline(D3DRS_SRCBLEND, D3DBLEND_ONE);
    render_state_set_cached_inline(D3DRS_DESTBLEND, D3DBLEND_ONE);
    for (unsigned int stage = 0; stage < TAPS_A_DRAW; stage++) {
        texture_set_cached(stage, source);
        texture_stage_state_set_cached_inline(stage, D3DTSS_COLOROP,
                                              D3DTOP_DISABLE);
        texture_stage_state_set_cached_inline(stage, D3DTSS_ALPHAOP,
                                              D3DTOP_DISABLE);
        texture_stage_state_set_cached_inline(
            stage, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
        texture_stage_state_set_cached_inline(stage, D3DTSS_TEXCOORDINDEX,
                                              stage);
        texture_stage_state_set_cached(stage, D3DTSS_ADDRESSU,
                                       D3DTADDRESS_CLAMP);
        texture_stage_state_set_cached(stage, D3DTSS_ADDRESSV,
                                       D3DTADDRESS_CLAMP);
        texture_stage_state_set_cached(stage, D3DTSS_MAXMIPLEVEL, 0);
        texture_stage_state_set_cached(stage, D3DTSS_MIPFILTER, D3DTEXF_NONE);
        texture_stage_state_set_cached(stage, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
        texture_stage_state_set_cached(stage, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
        texture_stage_state_set_cached(stage, D3DTSS_COLORKEYOP, 0);
        texture_stage_state_set_cached(stage, D3DTSS_COLORSIGN, 0);
        texture_stage_state_set_cached(stage, D3DTSS_ALPHAKILL, 0);
    }
    pixel_shader_set_cached(screen_filter_taps_shader);
    vertex_shader_set_cached_inline(D3DFVF_XYZRHW | D3DFVF_TEX4);
    float target_left = (float)to->x1;
    float target_top = (float)to->y1;
    float target_right = (float)to->x2;
    float target_bottom = (float)to->y2;
    TapVertex quad[4] = {{{target_left, target_top, 1.0F, 1.0F}},
                         {{target_right, target_top, 1.0F, 1.0F}},
                         {{target_left, target_bottom, 1.0F, 1.0F}},
                         {{target_right, target_bottom, 1.0F, 1.0F}}};
    D3DDevice_SetScissors(1, 0, to);
    float step_u = (float)step_x;
    float step_v = (float)step_y;
    float left = (float)from->x1;
    float right = (float)from->x2;
    float top = (float)from->y1;
    float bottom = (float)from->y2;
    // swizzled textures use normalized coordinates. linear textures use texels
    if (format_is_swizzled(source_description.Format)) {
        float texel_u = 1.0F / (float)source_description.Width;
        float texel_v = 1.0F / (float)source_description.Height;
        step_u *= texel_u;
        step_v *= texel_v;
        left *= texel_u;
        top *= texel_v;
        right *= texel_u;
        bottom *= texel_v;
    }
    unsigned int factors[TAPS_A_DRAW];
    unsigned int inputs[TAPS_A_DRAW];
    unsigned int tap_stage = 0;
    const TextureTap *tap = taps;
    for (unsigned int i = 0; i < count; i++, tap++) {
        // @hack spelling: each arm packs its own colour and works out its own
        // input, not one amount and one sign chosen by the test
        float weight = tap->weight;
        if (weight < 0.0F) {
            float amount = -weight;
            float color[4] = {amount, amount, amount, amount};
            factors[tap_stage] = color_pack_unit(color);
            unsigned int input =
                (tap_stage & 1) ? PS_REGISTER_C1 : PS_REGISTER_C0;
            inputs[tap_stage] = input | PS_INPUTMAPPING_SIGNED_NEGATE;
        } else {
            float color[4] = {weight, weight, weight, weight};
            factors[tap_stage] = color_pack_unit(color);
            unsigned int input =
                (tap_stage & 1) ? PS_REGISTER_C1 : PS_REGISTER_C0;
            inputs[tap_stage] = input | PS_INPUTMAPPING_SIGNED_IDENTITY;
        }
        float u = tap->x * step_u;
        float v = tap->y * step_v;
        quad[0].uv[tap_stage][0] = u + left;
        quad[0].uv[tap_stage][1] = v + top;
        quad[1].uv[tap_stage][0] = u + right;
        quad[1].uv[tap_stage][1] = v + top;
        quad[2].uv[tap_stage][0] = u + left;
        quad[2].uv[tap_stage][1] = v + bottom;
        quad[3].uv[tap_stage][0] = u + right;
        quad[3].uv[tap_stage][1] = v + bottom;
        tap_stage++;
        if (tap_stage == TAPS_A_DRAW || i == count - 1) {
            for (; tap_stage < TAPS_A_DRAW; tap_stage++) {
                factors[tap_stage] = 0;
                inputs[tap_stage] = 0;
                texture_set_cached(tap_stage, 0);
            }
            render_state_set_cached(D3DRS_PSCONSTANT0_0, factors[0]);
            render_state_set_cached(D3DRS_PSCONSTANT1_0, factors[1]);
            render_state_set_cached(D3DRS_PSCONSTANT0_1, factors[2]);
            render_state_set_cached(D3DRS_PSCONSTANT1_1, factors[3]);
            unsigned int stage_0_inputs = inputs[0] << 24 | inputs[1] << 8;
            render_state_set_cached(D3DRS_PSRGBINPUTS0,
                                    stage_0_inputs |
                                        TAP_TEXTURES(0, PS_CHANNEL_RGB));
            render_state_set_cached(D3DRS_PSALPHAINPUTS0,
                                    stage_0_inputs |
                                        TAP_TEXTURES(0, PS_CHANNEL_ALPHA));
            unsigned int stage_1_inputs = inputs[2] << 24 | inputs[3] << 8;
            render_state_set_cached(D3DRS_PSRGBINPUTS1,
                                    stage_1_inputs |
                                        TAP_TEXTURES(2, PS_CHANNEL_RGB));
            render_state_set_cached(D3DRS_PSALPHAINPUTS1,
                                    stage_1_inputs |
                                        TAP_TEXTURES(2, PS_CHANNEL_ALPHA));
            D3DDevice_DrawVerticesUP(D3DPT_TRIANGLESTRIP, 4, quad,
                                     sizeof(TapVertex));
            render_state_set_cached(D3DRS_ALPHABLENDENABLE, 1);
            tap_stage = 0;
        }
    }
    for (unsigned int stage = 0; stage < TAPS_A_DRAW; stage++) {
        texture_set_cached(stage, 0);
        texture_stage_state_set_cached_inline(stage, D3DTSS_COLOROP,
                                              D3DTOP_DISABLE);
        texture_stage_state_set_cached_inline(stage, D3DTSS_ALPHAOP,
                                              D3DTOP_DISABLE);
        texture_stage_state_set_cached(stage, D3DTSS_MIPMAPLODBIAS, 0);
        texture_stage_state_set_cached(stage, D3DTSS_ADDRESSU,
                                       D3DTADDRESS_WRAP);
        texture_stage_state_set_cached(stage, D3DTSS_ADDRESSV,
                                       D3DTADDRESS_WRAP);
    }
    D3DDevice_SetRenderTarget(saved_target, saved_depth);
    if (saved_target) {
        D3DResource_Release(saved_target);
    }
    if (saved_depth) {
        D3DResource_Release(saved_depth);
    }
    D3DDevice_SetScreenSpaceOffset(0.0F, 0.0F);
    return 0;
}

int screen_filter_draw(void)
{
    if (steps_left().count) {
        return 0;
    }
    screen_filter_alias_set();
    switch (screen_filter_mode) {
    case SCREEN_FILTER_BLUR:
        screen_filter_blur();
        break;
    case SCREEN_FILTER_GLOW:
        screen_filter_glow();
        break;
    case SCREEN_FILTER_SHADE:
        screen_filter_shade();
        break;
    }
    return 0;
}

#define EXPANDED_INPUT(input) ((input) | PS_INPUTMAPPING_EXPAND_NORMAL)
#define ALPHA_INPUT(input) ((input) | PS_CHANNEL_ALPHA)
#define AB_TO(output)                                                          \
    PS_COMBINEROUTPUTS(output, PS_REGISTER_DISCARD, PS_REGISTER_DISCARD, 0)
#define SUM_TO(output)                                                         \
    PS_COMBINEROUTPUTS(PS_REGISTER_DISCARD, PS_REGISTER_DISCARD, output, 0)
#define STAGE_CONSTANTS_UNIQUE                                                 \
    (PS_COMBINERCOUNT_UNIQUE_C0 | PS_COMBINERCOUNT_UNIQUE_C1 |                 \
     PS_COMBINERCOUNT_MUX_MSB)
// PSC0Mapping or PSC1Mapping: the shader constants that stages 0 and 1 take
#define STAGE_CONSTANTS(stage_0, stage_1)                                      \
    (0xffffff00 | (stage_1) << 4 | (stage_0))
// the final combiner gives R0's colour and alpha
#define FINAL_COLOR_R0                                                         \
    PS_COMBINERINPUTS(PS_REGISTER_ZERO, PS_REGISTER_ZERO, PS_REGISTER_ZERO,    \
                      PS_REGISTER_R0)
#define FINAL_ALPHA_R0                                                         \
    PS_COMBINERINPUTS(PS_REGISTER_ZERO, PS_REGISTER_ZERO,                      \
                      ALPHA_INPUT(PS_REGISTER_R0),                             \
                      PS_FINALCOMBINERSETTING_CLAMP_SUM)
#define STAGE_0_TEXTURE_MODES                                                  \
    PS_TEXTUREMODES(PS_TEXTUREMODES_PROJECT2D, PS_TEXTUREMODES_NONE,           \
                    PS_TEXTUREMODES_NONE, PS_TEXTUREMODES_NONE)
#define TAP_WEIGHT_QUARTER 0x40404040

// @hack redundant: the clear already zeroes each definition, then the code
// stores those zeros again
void screen_filter_shaders_create(void)
{
    if (screen_filter_taps_shader) {
        return;
    }
    D3DPIXELSHADERDEF definition;
    // texture_taps_draw sets the first two stages' inputs and constants again
    // for each draw
    memset(&definition, 0, sizeof(definition));
    definition.PSCombinerCount = PS_COMBINERCOUNT(3, STAGE_CONSTANTS_UNIQUE);
    definition.PSTextureModes =
        PS_TEXTUREMODES(PS_TEXTUREMODES_PROJECT2D, PS_TEXTUREMODES_PROJECT2D,
                        PS_TEXTUREMODES_PROJECT2D, PS_TEXTUREMODES_PROJECT2D);
    definition.PSInputTexture = 0;
    definition.PSDotMapping = 0;
    definition.PSCompareMode = 0;
    definition.PSRGBInputs[0] = TAP_WEIGHTS | TAP_TEXTURES(0, PS_CHANNEL_RGB);
    definition.PSAlphaInputs[0] =
        TAP_WEIGHTS | TAP_TEXTURES(0, PS_CHANNEL_ALPHA);
    definition.PSRGBOutputs[0] = SUM_TO(PS_REGISTER_R0);
    definition.PSAlphaOutputs[0] = SUM_TO(PS_REGISTER_R0);
    definition.PSConstant0[0] = TAP_WEIGHT_QUARTER;
    definition.PSConstant1[0] = TAP_WEIGHT_QUARTER;
    definition.PSRGBInputs[1] = TAP_WEIGHTS | TAP_TEXTURES(2, PS_CHANNEL_RGB);
    definition.PSAlphaInputs[1] =
        TAP_WEIGHTS | TAP_TEXTURES(2, PS_CHANNEL_ALPHA);
    definition.PSRGBOutputs[1] = SUM_TO(PS_REGISTER_R1);
    definition.PSAlphaOutputs[1] = SUM_TO(PS_REGISTER_R1);
    definition.PSConstant0[1] = TAP_WEIGHT_QUARTER;
    definition.PSConstant1[1] = TAP_WEIGHT_QUARTER;
    definition.PSRGBInputs[2] = PS_COMBINERINPUTS(
        PS_REGISTER_R0, PS_REGISTER_ONE, PS_REGISTER_R1, PS_REGISTER_ONE);
    definition.PSAlphaInputs[2] = PS_COMBINERINPUTS(
        ALPHA_INPUT(PS_REGISTER_R0), ALPHA_INPUT(PS_REGISTER_ONE),
        ALPHA_INPUT(PS_REGISTER_R1), ALPHA_INPUT(PS_REGISTER_ONE));
    definition.PSRGBOutputs[2] = SUM_TO(PS_REGISTER_R0);
    definition.PSAlphaOutputs[2] = SUM_TO(PS_REGISTER_R0);
    definition.PSConstant0[2] = 0;
    definition.PSConstant1[2] = 0;
    definition.PSFinalCombinerInputsABCD = FINAL_COLOR_R0;
    definition.PSFinalCombinerInputsEFG = FINAL_ALPHA_R0;
    definition.PSFinalCombinerConstant0 = 0;
    definition.PSFinalCombinerConstant1 = 0;
    definition.PSC0Mapping = STAGE_CONSTANTS(0, 2);
    definition.PSC1Mapping = STAGE_CONSTANTS(1, 3);
    definition.PSFinalCombinerConstants = NO_FINAL_CONSTANTS;
    D3DDevice_CreatePixelShader(&definition, &screen_filter_taps_shader);

    // screen_filter_constant_0 weights RGB to get brightness.
    // screen_filter_constant_1 tints the result
    memset(&definition, 0, sizeof(definition));
    definition.PSCombinerCount = PS_COMBINERCOUNT(2, STAGE_CONSTANTS_UNIQUE);
    definition.PSTextureModes = STAGE_0_TEXTURE_MODES;
    definition.PSInputTexture = 0;
    definition.PSDotMapping = 0;
    definition.PSCompareMode = 0;
    definition.PSRGBInputs[0] = PS_COMBINERINPUTS(
        SIGNED_INPUT(PS_REGISTER_T0), SIGNED_INPUT(PS_REGISTER_C0),
        PS_REGISTER_ZERO, PS_REGISTER_ZERO);
    definition.PSAlphaInputs[0] = 0;
    definition.PSRGBOutputs[0] = PS_COMBINEROUTPUTS(
        PS_REGISTER_R1, PS_REGISTER_DISCARD, PS_REGISTER_DISCARD,
        PS_COMBINEROUTPUT_AB_DOT_PRODUCT | PS_COMBINEROUTPUT_AB_BLUE_TO_ALPHA);
    definition.PSAlphaOutputs[0] = 0;
    definition.PSConstant0[0] = 0;
    definition.PSConstant1[0] = 0;
    definition.PSRGBInputs[1] = PS_COMBINERINPUTS(
        SIGNED_INPUT(PS_REGISTER_C0), SIGNED_INPUT(PS_REGISTER_R1),
        PS_REGISTER_ZERO, PS_REGISTER_ZERO);
    definition.PSAlphaInputs[1] = PS_COMBINERINPUTS(
        ALPHA_INPUT(SIGNED_INPUT(PS_REGISTER_C0)), SIGNED_INPUT(PS_REGISTER_R1),
        ALPHA_INPUT(PS_REGISTER_ZERO), ALPHA_INPUT(PS_REGISTER_ZERO));
    definition.PSRGBOutputs[1] = AB_TO(PS_REGISTER_R0);
    definition.PSAlphaOutputs[1] = AB_TO(PS_REGISTER_R0);
    definition.PSConstant0[1] = 0;
    definition.PSConstant1[1] = 0;
    definition.PSC0Mapping = STAGE_CONSTANTS(0, 1);
    definition.PSC1Mapping = STAGE_CONSTANTS(NO_CONSTANT, NO_CONSTANT);
    definition.PSFinalCombinerConstants = NO_FINAL_CONSTANTS;
    D3DDevice_CreatePixelShader(&definition, &screen_filter_glow_shader);

    // twice the part of the texture above a half
    memset(&definition, 0, sizeof(definition));
    definition.PSCombinerCount = PS_COMBINERCOUNT(1, STAGE_CONSTANTS_UNIQUE);
    definition.PSTextureModes = STAGE_0_TEXTURE_MODES;
    definition.PSInputTexture = 0;
    definition.PSDotMapping = 0;
    definition.PSCompareMode = 0;
    definition.PSRGBInputs[0] =
        PS_COMBINERINPUTS(EXPANDED_INPUT(PS_REGISTER_T0), PS_REGISTER_ONE,
                          PS_REGISTER_ZERO, PS_REGISTER_ZERO);
    definition.PSAlphaInputs[0] = PS_COMBINERINPUTS(
        ALPHA_INPUT(EXPANDED_INPUT(PS_REGISTER_T0)),
        ALPHA_INPUT(PS_REGISTER_ONE), ALPHA_INPUT(PS_REGISTER_ZERO),
        ALPHA_INPUT(PS_REGISTER_ZERO));
    definition.PSRGBOutputs[0] = AB_TO(PS_REGISTER_R0);
    definition.PSAlphaOutputs[0] = AB_TO(PS_REGISTER_R0);
    definition.PSConstant0[0] = 0;
    definition.PSConstant1[0] = 0;
    definition.PSFinalCombinerInputsABCD = FINAL_COLOR_R0;
    definition.PSFinalCombinerInputsEFG = FINAL_ALPHA_R0;
    definition.PSFinalCombinerConstant0 = 0;
    definition.PSFinalCombinerConstant1 = 0;
    definition.PSC0Mapping = STAGE_CONSTANTS(NO_CONSTANT, NO_CONSTANT);
    definition.PSC1Mapping = STAGE_CONSTANTS(NO_CONSTANT, NO_CONSTANT);
    definition.PSFinalCombinerConstants = NO_FINAL_CONSTANTS;
    D3DDevice_CreatePixelShader(&definition, &screen_filter_texture_shader);

    // add screen_filter_constant_0 to the texture sample, then expand each
    // channel with 2*x - 1
    memset(&definition, 0, sizeof(definition));
    definition.PSCombinerCount = PS_COMBINERCOUNT(2, STAGE_CONSTANTS_UNIQUE);
    definition.PSTextureModes = STAGE_0_TEXTURE_MODES;
    definition.PSInputTexture = 0;
    definition.PSDotMapping = 0;
    definition.PSCompareMode = 0;
    definition.PSRGBInputs[0] =
        PS_COMBINERINPUTS(SIGNED_INPUT(PS_REGISTER_T0), PS_REGISTER_ONE,
                          SIGNED_INPUT(PS_REGISTER_C0), PS_REGISTER_ONE);
    definition.PSAlphaInputs[0] = PS_COMBINERINPUTS(
        ALPHA_INPUT(SIGNED_INPUT(PS_REGISTER_T0)), ALPHA_INPUT(PS_REGISTER_ONE),
        ALPHA_INPUT(SIGNED_INPUT(PS_REGISTER_C0)),
        ALPHA_INPUT(PS_REGISTER_ONE));
    definition.PSRGBOutputs[0] = SUM_TO(PS_REGISTER_R1);
    definition.PSAlphaOutputs[0] = SUM_TO(PS_REGISTER_R1);
    definition.PSConstant0[0] = 0;
    definition.PSConstant1[0] = 0;
    definition.PSRGBInputs[1] =
        PS_COMBINERINPUTS(EXPANDED_INPUT(PS_REGISTER_R1), PS_REGISTER_ONE,
                          PS_REGISTER_ZERO, PS_REGISTER_ZERO);
    definition.PSAlphaInputs[1] = PS_COMBINERINPUTS(
        ALPHA_INPUT(EXPANDED_INPUT(PS_REGISTER_R1)),
        ALPHA_INPUT(PS_REGISTER_ONE), ALPHA_INPUT(PS_REGISTER_ZERO),
        ALPHA_INPUT(PS_REGISTER_ZERO));
    definition.PSRGBOutputs[1] = AB_TO(PS_REGISTER_R0);
    definition.PSAlphaOutputs[1] = AB_TO(PS_REGISTER_R0);
    definition.PSConstant0[1] = 0;
    definition.PSConstant1[1] = 0;
    definition.PSFinalCombinerInputsABCD = FINAL_COLOR_R0;
    definition.PSFinalCombinerInputsEFG = FINAL_ALPHA_R0;
    definition.PSFinalCombinerConstant0 = 0;
    definition.PSFinalCombinerConstant1 = 0;
    definition.PSC0Mapping = STAGE_CONSTANTS(0, NO_CONSTANT);
    definition.PSC1Mapping = STAGE_CONSTANTS(NO_CONSTANT, NO_CONSTANT);
    definition.PSFinalCombinerConstants = NO_FINAL_CONSTANTS;
    D3DDevice_CreatePixelShader(&definition, &screen_filter_shade_shader);
}

void screen_filter_texture_clear(void)
{
    D3DSurface *target = D3DDevice_GetRenderTarget();
    screen_filter_saved_target = target;
    // @hack redundant: the render target's description, which nothing reads
    D3DSURFACE_DESC description;
    D3DSurface_GetDesc(target, &description);
    screen_filter_saved_depth = D3DDevice_GetDepthStencilSurface();
    // @bug memory: releasing the surface dereferences null if allocation fails
    D3DSurface *surface =
        D3DTexture_GetSurfaceLevel2_inline(screen_filter_texture, 0);
    D3DDevice_SetRenderTarget(surface, screen_filter_saved_depth);
    D3DDevice_Clear(0, 0, D3DCLEAR_TARGET, 0, 1.0F, 0);
    D3DResource_Release(surface);
    D3DDevice_SetRenderTarget(screen_filter_saved_target,
                              screen_filter_saved_depth);
    if (screen_filter_saved_target) {
        D3DResource_Release(screen_filter_saved_target);
    }
    if (screen_filter_saved_depth) {
        D3DResource_Release(screen_filter_saved_depth);
    }
}

// the blur occupies the upper left of this texture. divide each frame dimension
// by FILTER_PASS_STEP for the output size
#define BLUR_RESULT_WIDTH 512.0F
#define BLUR_RESULT_HEIGHT 256.0F

// add the filter result to the frame with twice the tint. return 1 if no result
// exists, 0 otherwise
int screen_filter_result_draw(void)
{
    if (!screen_filter_result) {
        return 1;
    }
    D3DTexture *texture = screen_filter_result;
    render_states_default();
    D3DSurface *target = D3DDevice_GetRenderTarget();
    D3DSURFACE_DESC target_description;
    D3DSurface_GetDesc(target, &target_description);
    D3DResource_Release(target);
    // @hack redundant: the texture's description, which nothing reads
    D3DSURFACE_DESC texture_description;
    D3DTexture_GetLevelDesc(texture, 0, &texture_description);
    ScreenVertex quad[4];
    quad[0].position = ScreenPosition(-0.5F, -0.5F, 1.0F, 1.0F);
    quad[1].position = ScreenPosition((float)target_description.Width - 0.5F,
                                      -0.5F, 1.0F, 1.0F);
    quad[2].position = ScreenPosition(
        -0.5F, (float)target_description.Height - 0.5F, 1.0F, 1.0F);
    quad[3].position =
        ScreenPosition((float)target_description.Width - 0.5F,
                       (float)target_description.Height - 0.5F, 1.0F, 1.0F);
    quad[0].u = quad[0].v = quad[1].v = quad[2].u = 0.0F;
    if (screen_filter_mode != SCREEN_FILTER_BLUR) {
        quad[1].u = 1.0F;
        quad[2].v = 1.0F;
        quad[3].u = 1.0F;
        quad[3].v = 1.0F;
    } else {
        quad[1].u = (float)target_description.Width /
                    (FILTER_PASS_STEP * BLUR_RESULT_WIDTH);
        quad[2].v = (float)target_description.Height /
                    (FILTER_PASS_STEP * BLUR_RESULT_HEIGHT);
        quad[3].u = (float)target_description.Width /
                    (FILTER_PASS_STEP * BLUR_RESULT_WIDTH);
        quad[3].v = (float)target_description.Height /
                    (FILTER_PASS_STEP * BLUR_RESULT_HEIGHT);
    }
    world_set_cached(&matrix_base);
    pixel_shader_set_cached(0);
    texture_set_cached(0, texture);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLOROP, D3DTOP_MODULATE2X);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLORARG2, D3DTA_TFACTOR);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSU,
                                          D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSV,
                                          D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached_inline(0, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
    texture_stage_state_set_cached_inline(0, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
    texture_stage_state_set_cached_inline(0, D3DTSS_MAXMIPLEVEL, 0);
    texture_stage_state_set_cached_inline(0, D3DTSS_MIPFILTER, D3DTEXF_NONE);
    for (int stage = 1; stage < D3DTSS_MAXSTAGES; stage++) {
        texture_set_cached(stage, 0);
        texture_stage_state_set_cached_inline(stage, D3DTSS_COLOROP,
                                              D3DTOP_DISABLE);
        texture_stage_state_set_cached_inline(stage, D3DTSS_ALPHAOP,
                                              D3DTOP_DISABLE);
        texture_stage_state_set_cached_inline(stage, D3DTSS_MIPMAPLODBIAS, 0);
    }
    float color[4] = {screen_filter_tint.x, screen_filter_tint.y,
                      screen_filter_tint.z, 1.0F};
    render_state_set_cached_inline(D3DRS_TEXTUREFACTOR,
                                   color_pack_unit_up(color));
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 1);
    render_state_set_cached_inline(D3DRS_BLENDOP, D3DBLENDOP_ADD);
    render_state_set_cached_inline(D3DRS_SRCBLEND, D3DBLEND_ONE);
    render_state_set_cached_inline(D3DRS_DESTBLEND, D3DBLEND_ONE);
    render_state_set_cached_inline(D3DRS_ZENABLE, D3DZB_FALSE);
    render_state_set_cached_inline(D3DRS_ALPHATESTENABLE, 0);
    render_state_set_cached_inline(D3DRS_LIGHTING, 0);
    render_state_set_cached_inline(D3DRS_FOGENABLE, 0);
    render_state_set_cached_inline(D3DRS_STENCILENABLE, 0);
    render_state_set_cached(D3DRS_FILLMODE, D3DFILL_SOLID);
    vertex_shader_set_cached_inline(D3DFVF_XYZRHW | D3DFVF_TEX1);
    D3DDevice_DrawVerticesUP(D3DPT_QUADSTRIP, 4, quad, sizeof(ScreenVertex));
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    return 0;
}

// have stage 0 alone texture a pixel shader's draw, clamped and filtered
static __forceinline void shaded_draw_stages_set(void)
{
    texture_stage_state_set_cached_inline(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLORARG2, D3DTA_TFACTOR);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSU,
                                          D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSV,
                                          D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached_inline(0, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
    texture_stage_state_set_cached_inline(0, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
    texture_stage_state_set_cached_inline(0, D3DTSS_MAXMIPLEVEL, 0);
    texture_stage_state_set_cached_inline(0, D3DTSS_MIPFILTER, D3DTEXF_NONE);
    for (int stage = 1; stage < D3DTSS_MAXSTAGES; stage++) {
        texture_set_cached(stage, 0);
        texture_stage_state_set_cached_inline(stage, D3DTSS_COLOROP,
                                              D3DTOP_DISABLE);
        texture_stage_state_set_cached_inline(stage, D3DTSS_ALPHAOP,
                                              D3DTOP_DISABLE);
        texture_stage_state_set_cached_inline(stage, D3DTSS_MIPMAPLODBIAS, 0);
    }
}

// draw the frame over the whole of target through shader, with
// screen_filter_constant_0 and screen_filter_constant_1 for its constants
int screen_filter_frame_draw_shaded(D3DSurface *target, PixelShader *shader)
{
    render_states_default();
    D3DSURFACE_DESC target_description;
    D3DSurface_GetDesc(target, &target_description);
    D3DSURFACE_DESC alias_description;
    D3DTexture_GetLevelDesc(&screen_filter_alias, 0, &alias_description);
    ScreenVertex quad[4];
    quad[0].position = ScreenPosition(-0.5F, -0.5F, 1.0F, 1.0F);
    quad[0].u = 0.0F;
    quad[0].v = 0.0F;
    quad[1].position = ScreenPosition((float)target_description.Width - 0.5F,
                                      -0.5F, 1.0F, 1.0F);
    quad[1].u = (float)alias_description.Width;
    quad[1].v = 0.0F;
    quad[2].position = ScreenPosition(
        -0.5F, (float)target_description.Height - 0.5F, 1.0F, 1.0F);
    quad[2].u = 0.0F;
    quad[2].v = (float)alias_description.Height;
    quad[3].position =
        ScreenPosition((float)target_description.Width - 0.5F,
                       (float)target_description.Height - 0.5F, 1.0F, 1.0F);
    quad[3].u = (float)alias_description.Width;
    quad[3].v = (float)alias_description.Height;
    world_set_cached(&matrix_base);
    texture_set_cached(0, &screen_filter_alias);
    shaded_draw_stages_set();
    float white[4] = {1.0F, 1.0F, 1.0F, 1.0F};
    render_state_set_cached_inline(D3DRS_TEXTUREFACTOR,
                                   color_pack_unit_up(white));
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 0);
    render_state_set_cached_inline(D3DRS_BLENDOP, D3DBLENDOP_ADD);
    render_state_set_cached_inline(D3DRS_SRCBLEND, D3DBLEND_ONE);
    render_state_set_cached_inline(D3DRS_DESTBLEND, D3DBLEND_ONE);
    render_state_set_cached_inline(D3DRS_ZENABLE, D3DZB_FALSE);
    render_state_set_cached_inline(D3DRS_ALPHATESTENABLE, 0);
    render_state_set_cached_inline(D3DRS_LIGHTING, 0);
    render_state_set_cached(D3DRS_FOGENABLE, 0);
    render_state_set_cached_inline(D3DRS_STENCILENABLE, 0);
    render_state_set_cached(D3DRS_FILLMODE, D3DFILL_SOLID);
    vertex_shader_set_cached_inline(D3DFVF_XYZRHW | D3DFVF_TEX1);
    pixel_shader_set_cached(shader);
    D3DDevice_SetPixelShaderConstant(0, &screen_filter_constant_0.x, 1);
    D3DDevice_SetPixelShaderConstant(1, &screen_filter_constant_1.x, 1);
    D3DDevice_DrawVerticesUP(D3DPT_QUADSTRIP, 4, quad, sizeof(ScreenVertex));
    pixel_shader_set_cached(0);
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    return 0;
}

// draw screen_filter_texture, which must be swizzled, over the whole of target
// through screen_filter_texture_shader
int screen_filter_texture_draw_shaded(D3DSurface *target)
{
    D3DTexture *texture = screen_filter_texture;
    render_states_default();
    D3DSURFACE_DESC target_description;
    D3DSurface_GetDesc(target, &target_description);
    // @hack redundant: the texture's description, which nothing reads
    D3DSURFACE_DESC texture_description;
    D3DTexture_GetLevelDesc(texture, 0, &texture_description);
    ScreenVertex quad[4];
    quad[0].position = ScreenPosition(-0.5F, -0.5F, 1.0F, 1.0F);
    quad[0].u = 0.0F;
    quad[0].v = 0.0F;
    quad[1].position = ScreenPosition((float)target_description.Width - 0.5F,
                                      -0.5F, 1.0F, 1.0F);
    quad[1].u = 1.0F;
    quad[1].v = 0.0F;
    quad[2].position = ScreenPosition(
        -0.5F, (float)target_description.Height - 0.5F, 1.0F, 1.0F);
    quad[2].u = 0.0F;
    quad[2].v = 1.0F;
    quad[3].position =
        ScreenPosition((float)target_description.Width - 0.5F,
                       (float)target_description.Height - 0.5F, 1.0F, 1.0F);
    quad[3].u = 1.0F;
    quad[3].v = 1.0F;
    world_set_cached(&matrix_base);
    texture_set_cached(0, texture);
    shaded_draw_stages_set();
    float white[4] = {1.0F, 1.0F, 1.0F, 1.0F};
    render_state_set_cached_inline(D3DRS_TEXTUREFACTOR,
                                   color_pack_unit_up(white));
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 0);
    render_state_set_cached_inline(D3DRS_BLENDOP, D3DBLENDOP_ADD);
    render_state_set_cached_inline(D3DRS_SRCBLEND, D3DBLEND_ONE);
    render_state_set_cached_inline(D3DRS_DESTBLEND, D3DBLEND_ONE);
    render_state_set_cached_inline(D3DRS_ZENABLE, D3DZB_FALSE);
    render_state_set_cached_inline(D3DRS_ALPHATESTENABLE, 0);
    render_state_set_cached_inline(D3DRS_LIGHTING, 0);
    render_state_set_cached(D3DRS_FOGENABLE, 0);
    render_state_set_cached_inline(D3DRS_STENCILENABLE, 0);
    render_state_set_cached(D3DRS_FILLMODE, D3DFILL_SOLID);
    vertex_shader_set_cached_inline(D3DFVF_XYZRHW | D3DFVF_TEX1);
    pixel_shader_set_cached(screen_filter_texture_shader);
    D3DDevice_DrawVerticesUP(D3DPT_QUADSTRIP, 4, quad, sizeof(ScreenVertex));
    pixel_shader_set_cached(0);
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    return 0;
}

void screen_filter_alias_set(void)
{
    D3DSurface *target = D3DDevice_GetRenderTarget();
    D3DSURFACE_DESC description;
    D3DSurface_GetDesc(target, &description);
    memset(&screen_filter_alias, 0, sizeof(screen_filter_alias));
    XGSetTextureHeader(description.Width, description.Height, 1,
                       description.Format, &screen_filter_alias, target->Data,
                       description.Width * SCREEN_TARGET_PIXEL_BYTES);
    screen_filter_alias.Size = SCREEN_TARGET_SIZE;
    D3DResource_Release(target);
}

void screen_filter_blur(void)
{
    if (!screen_filter_texture) {
        return;
    }
    D3DTexture *across = texture_taps_into(
        screen_filter_work_a, screen_filter_texture, FILTER_PASS_TAPS,
        screen_filter_taps_across, FILTER_PASS_STEP, 1);
    screen_filter_result =
        texture_taps_into(screen_filter_work_b, across, FILTER_PASS_TAPS,
                          screen_filter_taps_down, 1, FILTER_PASS_STEP);
    screen_filter_result_draw();
}

void screen_filter_glow(void)
{
    if (!screen_filter_texture) {
        return;
    }
    D3DSurface *target = D3DDevice_GetRenderTarget();
    D3DSurface *depth = D3DDevice_GetDepthStencilSurface();
    screen_filter_frame_draw_shaded(target, screen_filter_glow_shader);
    // @bug memory: the draw dereferences a null surface if allocation fails
    D3DSurface *surface =
        D3DTexture_GetSurfaceLevel2_inline(screen_filter_texture, 0);
    D3DDevice_SetRenderTarget(surface, 0);
    // apply the weights and tint again to the brightness pass
    screen_filter_frame_draw_shaded(surface, screen_filter_glow_shader);
    D3DResource_Release(surface);
    // @bug memory: the draw dereferences a null surface if allocation fails
    surface = D3DTexture_GetSurfaceLevel2_inline(screen_filter_work_a, 0);
    D3DDevice_SetRenderTarget(surface, 0);
    screen_filter_texture_draw_shaded(surface);
    D3DResource_Release(surface);
    D3DDevice_SetRenderTarget(target, depth);
    D3DResource_Release(target);
    D3DResource_Release(depth);
    D3DTexture *down = texture_taps_into(
        screen_filter_work_b, screen_filter_work_a, FILTER_PASS_TAPS,
        screen_filter_taps_down, 1, FILTER_PASS_STEP);
    screen_filter_result =
        texture_taps_into(screen_filter_work_c, down, FILTER_PASS_TAPS,
                          screen_filter_taps_across, FILTER_PASS_STEP, 1);
    screen_filter_result_draw();
}

void screen_filter_shade(void)
{
    D3DSurface *target = D3DDevice_GetRenderTarget();
    D3DSurface *depth = D3DDevice_GetDepthStencilSurface();
    // @bug memory: the draw dereferences a null surface if allocation fails
    D3DSurface *surface =
        D3DTexture_GetSurfaceLevel2_inline(screen_filter_work_a, 0);
    D3DDevice_SetRenderTarget(surface, 0);
    screen_filter_frame_draw_shaded(surface, screen_filter_shade_shader);
    D3DResource_Release(surface);
    D3DDevice_SetRenderTarget(target, depth);
    D3DResource_Release(target);
    D3DResource_Release(depth);
    D3DTexture *down = texture_taps_into(
        screen_filter_work_b, screen_filter_work_a, FILTER_PASS_TAPS,
        screen_filter_taps_down, 1, FILTER_PASS_STEP);
    screen_filter_result =
        texture_taps_into(screen_filter_work_c, down, FILTER_PASS_TAPS,
                          screen_filter_taps_across, FILTER_PASS_STEP, 1);
    screen_filter_result_draw();
}

void screen_filter_texture_prepare(void)
{
    // @bug memory: nothing drops this reference to the render target. the next
    // save writes over screen_filter_saved_target
    D3DSurface *target = D3DDevice_GetRenderTarget();
    screen_filter_saved_target = target;
    D3DSURFACE_DESC description;
    D3DSurface_GetDesc(target, &description);
    // @bug memory: a failed allocation leaves a null surface for the Data
    // access
    //
    // @bug memory: the surface reference leaks
    D3DSurface *surface =
        D3DTexture_GetSurfaceLevel2_inline(screen_filter_texture, 0);
    XGSetTextureHeader(description.Width, description.Height, 1,
                       D3DFMT_LIN_A8R8G8B8, screen_filter_texture,
                       surface->Data,
                       description.Width * SCREEN_TARGET_PIXEL_BYTES);
}
