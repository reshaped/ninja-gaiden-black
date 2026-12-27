// point, texture stage and transform updates, plus fog in the final combiner

#include <d3d8.h>
#include <d3d8types.h>
#include "d3d8/device.h"
#include "d3d8/format.h"
#include "d3d8/math.h"
#include "d3d8/own_draw.h"
#include "d3d8/pixel_shader.h"
#include "d3d8/push_buffer.h"
#include "d3d8/section.h"
#include "d3d8/send.h"
#include "d3d8/state.h"
#include "d3d8/vertex_shader.h"
#include "math/float.h"

// D3DTSS_TEXCOORDINDEX has the set of coordinates the stage reads in its low
// word, or a D3DTSS_TCI_ generation in its high
#define TEXCOORD_SET 0xffff
#define TEXCOORD_GENERATION 0xffff0000

// the minification in NV097_SET_TEXTURE_FILTER's word, by D3DTSS_MINFILTER less
// D3DTEXF_POINT, then by D3DTSS_MIPFILTER
unsigned int min_filter_modes[2][3] = {
#include "d3d8/send/states/min_filter_modes.inc"
};

#define NV097_SET_POINT_PARAMS 0xa30
#define NV097_SET_POINT_PARAMS_ENABLE 0x318
// takes eighths of a pixel, POINT_SIZE_MAX at most
#define NV097_SET_POINT_SIZE 0x43c
#define POINT_SIZE_SCALE 8.0F
#define POINT_SIZE_MAX 0x1ff
#define UNSCALED_POINT_SIZE_MAX 64.0F // in pixels of the render target

void point_states_send(D3DDevice *device)
{
    PushWord *put = push_begin(device);
    float min = bits_float(D3D__RenderState[D3DRS_POINTSIZE_MIN]);
    float max = bits_float(D3D__RenderState[D3DRS_POINTSIZE_MAX]);
    float size = bits_float(D3D__RenderState[D3DRS_POINTSIZE]);
    unsigned int scaled = D3D__RenderState[D3DRS_POINTSCALEENABLE];
    if (!scaled) {
        size *= device->line_scale;
        if (size < min) {
            size = min;
        }
        if (size > max) {
            size = max;
        }
        if (size > UNSCALED_POINT_SIZE_MAX) {
            size = UNSCALED_POINT_SIZE_MAX;
        }
    } else {
        float a = bits_float(D3D__RenderState[D3DRS_POINTSCALE_A]);
        float b = bits_float(D3D__RenderState[D3DRS_POINTSCALE_B]);
        float c = bits_float(D3D__RenderState[D3DRS_POINTSCALE_C]);
        // Direct3D computes point size as height * size / sqrt(a + b * d + c *
        // d^2) at distance d. the chip uses range as the numerator. multiply
        // each coefficient a, b and c by (range / (height * size))^2 to
        // compensate
        float range = max - min;
        float height = (float)device->viewport.Height;
        float q = range / (height * size);
        q = q * q;
        // @hack type: params writes the point values as floats. put could take
        // their bits without a float * cast
        float *params = (float *)(put + 1);
        put[0] = PUSH_COMMAND(NV097_SET_POINT_PARAMS, 8);
        params[0] = a * q;
        params[1] = b * q;
        params[2] = c * q;
        params[3] = range;
        params[4] = range;
        params[5] = range;
        // @bug arithmetic: nothing tests range, which is 0 where
        // D3DRS_POINTSIZE_MIN equals D3DRS_POINTSIZE_MAX
        params[6] = -(min / range);
        params[7] = min;
        put += 9;
    }
    command_write_two(put, PUSH_COMMAND(NV097_SET_POINT_PARAMS_ENABLE, 2),
                      scaled, D3D__RenderState[D3DRS_POINTSPRITEENABLE]);
    unsigned int eighths = float_truncate(size * POINT_SIZE_SCALE + 0.5F);
    if (eighths > POINT_SIZE_MAX) {
        eighths = POINT_SIZE_MAX;
    }
    device->put =
        command_write(put + 3, PUSH_COMMAND(NV097_SET_POINT_SIZE, 1), eighths);
}

// how a stage reads its texture
#define PS_TEXTUREMODES_NONE 0x0
#define PS_TEXTUREMODES_PROJECT2D 0x1
#define PS_TEXTUREMODES_PROJECT3D 0x2
#define PS_TEXTUREMODES_CUBEMAP 0x3
#define PS_TEXTUREMODES_PASSTHRU 0x4
#define PS_TEXTUREMODES_CLIPPLANE 0x5
#define PS_TEXTUREMODES_BUMPENVMAP 0x6
#define PS_TEXTUREMODES_BUMPENVMAP_LUM 0x7
#define PS_TEXTUREMODES_DOT_ZW 0xa
#define PS_TEXTUREMODES_DOT_STR_3D 0xd
#define PS_TEXTUREMODES_DOT_STR_CUBE 0xe
#define PS_TEXTUREMODES_DOTPRODUCT 0x11
// takes the four stages' modes, stage 0's lowest
#define NV097_SET_SHADER_STAGE_PROGRAM 0x1e70
#define TEXTURE_MODE_BITS 5
#define TEXTURE_MODE_MASK 0x1f

#define VOLUME_DIMENSIONS (3 << D3DFORMAT_DIMENSION_SHIFT)

// the mode a stage has without a pixel shader
static inline unsigned int stage_texture_mode(D3DDevice *device,
                                              unsigned int stage)
{
    unsigned int format = device->stage_formats[stage];
    unsigned int mode = PS_TEXTUREMODES_PROJECT2D;
    if (format & STAGE_FORMAT_NONE) {
        mode = PS_TEXTUREMODES_NONE;
    } else if (stage > 0 && D3D__TextureState[stage - 1][D3DTSS_COLOROP] ==
                                D3DTOP_BUMPENVMAP) {
        mode = PS_TEXTUREMODES_BUMPENVMAP;
    } else if (stage > 0 && D3D__TextureState[stage - 1][D3DTSS_COLOROP] ==
                                D3DTOP_BUMPENVMAPLUMINANCE) {
        mode = PS_TEXTUREMODES_BUMPENVMAP_LUM;
    } else if (format & D3DFORMAT_CUBEMAP) {
        mode = PS_TEXTUREMODES_CUBEMAP;
    } else if ((format & STAGE_FORMAT_DEPTH) ||
               (format & D3DFORMAT_DIMENSION_MASK) == VOLUME_DIMENSIONS) {
        mode = PS_TEXTUREMODES_PROJECT3D;
    }
    return mode;
}

// select a pixel shader mode for the stage's texture. treat depth textures as
// volumes alongside the 2D, volume and cube cases. with no texture, keep only
// modes that read none
// @hack link: replacing __forceinline with static inline leaves a call in
// texture_modes_send and changes dirty_state_send
static __forceinline unsigned int texture_mode_fit(unsigned int mode,
                                                   unsigned int format)
{
    if ((format & STAGE_FORMAT_NONE) && mode != PS_TEXTUREMODES_PASSTHRU &&
        mode != PS_TEXTUREMODES_CLIPPLANE && mode != PS_TEXTUREMODES_DOT_ZW &&
        mode != PS_TEXTUREMODES_DOTPRODUCT) {
        mode = PS_TEXTUREMODES_NONE;
    } else if (mode >= PS_TEXTUREMODES_PROJECT2D &&
               mode <= PS_TEXTUREMODES_CUBEMAP) {
        if (format & D3DFORMAT_CUBEMAP) {
            mode = PS_TEXTUREMODES_CUBEMAP;
        } else if (!(format & STAGE_FORMAT_DEPTH) &&
                   (format & D3DFORMAT_DIMENSION_MASK) != VOLUME_DIMENSIONS) {
            mode = PS_TEXTUREMODES_PROJECT2D;
        } else {
            mode = PS_TEXTUREMODES_PROJECT3D;
        }
    } else if (mode == PS_TEXTUREMODES_DOT_STR_3D ||
               mode == PS_TEXTUREMODES_DOT_STR_CUBE) {
        mode = (format & D3DFORMAT_CUBEMAP) ? PS_TEXTUREMODES_DOT_STR_CUBE
                                            : PS_TEXTUREMODES_DOT_STR_3D;
    }
    return mode;
}

void texture_modes_send(D3DDevice *device)
{
    unsigned int modes;
    if (!device->pixel_shader) {
        modes = 0;
        for (int stage = D3DTSS_MAXSTAGES - 1; stage >= 0; stage--) {
            modes = (modes << TEXTURE_MODE_BITS) |
                    stage_texture_mode(device, stage);
        }
    } else {
        modes = device->texture_modes;
        if (device->texture_mode_adjust) {
            unsigned int fitted = 0;
            for (int stage = D3DTSS_MAXSTAGES - 1; stage >= 0; stage--) {
                fitted =
                    (fitted << TEXTURE_MODE_BITS) |
                    texture_mode_fit((modes >> (stage * TEXTURE_MODE_BITS)) &
                                         TEXTURE_MODE_MASK,
                                     device->stage_formats[stage]);
            }
            modes = fitted;
        }
    }
    PushWord *put = push_begin(device);
    device->put = command_write(
        put, PUSH_COMMAND(NV097_SET_SHADER_STAGE_PROGRAM, 1), modes);
}

#define NV097_SET_TEXTURE_ADDRESS 0x1b08
#define NV097_SET_TEXTURE_FILTER 0x1b14

// NV097_SET_TEXTURE_CONTROL0's word, sent after NV097_SET_TEXTURE_ADDRESS's
#define TEXTURE_CONTROL0_ENABLE 0x40000000 // the stage reads its texture
#define TEXTURE_CONTROL0_MAX_MIP_LEVEL_SHIFT 26
#define TEXTURE_CONTROL0_MAX_LOD_CLAMP 0x3ffc0
#define TEXTURE_CONTROL0_ANISOTROPY_SHIFT 4

// NV097_SET_TEXTURE_FILTER's word. its bias is signed, in 256ths of a level
#define FILTER_LOD_BIAS 0x1fff
#define LOD_BIAS_SCALE 256.0F
#define LOD_BIAS_LEAST -0x1000
#define LOD_BIAS_MOST 0xfff
#define FILTER_KERNEL_QUINCUNX 0x2000
#define FILTER_KERNEL_GAUSSIAN 0x4000
#define FILTER_MIN_CONVOLUTION 0x70000 // minify with the kernel
// D3DTEXF_POINT, D3DTEXF_LINEAR or FILTER_MAG_CONVOLUTION
#define FILTER_MAG_SHIFT 24
#define FILTER_MAG_CONVOLUTION 4

void __stdcall stage_states_send(D3DDevice *device, unsigned int dirty)
{
    for (unsigned int stage = 0; stage < D3DTSS_MAXSTAGES;
         stage++, dirty >>= 1) {
        if (!(dirty & 1)) {
            continue;
        }
        unsigned int *states = D3D__TextureState[stage];
        // a byte each for u, v and w, u's lowest. the D3DWRAP_ bits of the
        // stage's coordinate set fall in the same bytes
        unsigned int address =
            (((states[D3DTSS_ADDRESSW] << 8) | states[D3DTSS_ADDRESSV]) << 8) |
            D3D__RenderState[D3DRS_WRAP0 +
                             (states[D3DTSS_TEXCOORDINDEX] & TEXCOORD_SET)] |
            states[D3DTSS_ADDRESSU];
        unsigned int control = (states[D3DTSS_MAXMIPLEVEL]
                                << TEXTURE_CONTROL0_MAX_MIP_LEVEL_SHIFT) |
                               states[D3DTSS_ALPHAKILL] |
                               states[D3DTSS_COLORKEYOP] |
                               TEXTURE_CONTROL0_MAX_LOD_CLAMP;
        if (device->textures[stage]) {
            control |= TEXTURE_CONTROL0_ENABLE;
        }
        unsigned int min = states[D3DTSS_MINFILTER];
        unsigned int mag = states[D3DTSS_MAGFILTER];
        unsigned int convolution = FILTER_KERNEL_QUINCUNX;
        if (min >= D3DTEXF_ANISOTROPIC || mag >= D3DTEXF_ANISOTROPIC) {
            if (min <= D3DTEXF_ANISOTROPIC && mag <= D3DTEXF_ANISOTROPIC) {
                unsigned int anisotropy = states[D3DTSS_MAXANISOTROPY];
                if (anisotropy == 0) {
                    min = D3DTEXF_POINT;
                    mag = D3DTEXF_POINT;
                } else {
                    anisotropy--;
                    min = D3DTEXF_LINEAR;
                    mag = D3DTEXF_LINEAR;
                }
                control |= anisotropy << TEXTURE_CONTROL0_ANISOTROPY_SHIFT;
            } else {
                if (min == D3DTEXF_GAUSSIANCUBIC ||
                    mag == D3DTEXF_GAUSSIANCUBIC) {
                    convolution = FILTER_KERNEL_GAUSSIAN;
                }
                convolution |= FILTER_MIN_CONVOLUTION;
                min = D3DTEXF_LINEAR;
                mag = FILTER_MAG_CONVOLUTION;
            }
        }
        device->stage_controls[stage] = control | TEXTURE_CONTROL0_ENABLE;
        int bias = float_truncate(
            (bits_float(states[D3DTSS_MIPMAPLODBIAS]) + device->scale_log) *
                LOD_BIAS_SCALE +
            0.5F);
        if (bias < LOD_BIAS_LEAST) {
            bias = LOD_BIAS_LEAST;
        } else if (bias > LOD_BIAS_MOST) {
            bias = LOD_BIAS_MOST;
        }
        // a bump operation's texture has signed offsets in green and blue
        unsigned int sign;
        if (states[D3DTSS_COLOROP] >= D3DTOP_BUMPENVMAP) {
            sign = D3DTSIGN_GSIGNED | D3DTSIGN_BSIGNED;
        } else {
            sign = states[D3DTSS_COLORSIGN];
        }
        unsigned int filter =
            (bias & FILTER_LOD_BIAS) |
            min_filter_modes[min - 1][states[D3DTSS_MIPFILTER]] |
            (mag << FILTER_MAG_SHIFT) | sign | convolution;
        PushWord *put = push_begin(device);
        put[0] = PUSH_COMMAND(NV097_SET_TEXTURE_ADDRESS, 2) +
                 stage * TEXTURE_STAGE_STRIDE;
        put[1] = address;
        put[2] = control;
        put[3] = PUSH_COMMAND(NV097_SET_TEXTURE_FILTER, 1) +
                 stage * TEXTURE_STAGE_STRIDE;
        put[4] = filter;
        device->put = put + 5;
    }
}

// the fog's factor comes from the vertex's specular alpha, its distance from
// the eye, or its depth
#define NV097_SET_FOG_GEN_MODE 0x2a0
#define NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA 0
#define NV097_SET_FOG_GEN_MODE_V_RADIAL 1
#define NV097_SET_FOG_GEN_MODE_V_PLANAR 2
#define NV097_SET_FOG_ENABLE 0x2a4
#define NV097_SET_FOG_MODE 0x29c
#define NV097_SET_FOG_MODE_V_LINEAR 0x2601
#define NV097_SET_FOG_MODE_V_EXP 0x800
#define NV097_SET_FOG_MODE_V_EXP2 0x801
// takes a bias, a scale, and 0. the chip takes 1 off a linear fog's bias
#define NV097_SET_FOG_PARAMS 0x9c0

// the bias of both exponential fogs, and the density's scale for each:
// -1 / (2 ln 256), and -1 / (2 sqrt(ln 256)), with ln 256 rounded to 5.5452
#define FOG_EXP_BIAS 1.5F
#define FOG_EXP_SCALE -0.0901680737733841F
#define FOG_EXP2_SCALE -0.21233002841472626F
// linear fog scale if the start and end distances coincide
#define FOG_EMPTY_RANGE_SCALE 8192.0F

// the final combiner's colour is A * B + (1 - A) * C + D, and its alpha is G
#define PS_FINALCOMBINERINPUTSABCD(a, b, c, d)                                 \
    ((a) << 24 | (b) << 16 | (c) << 8 | (d))
#define PS_FINALCOMBINERINPUTSEFG(e, f, g, setting)                            \
    ((e) << 24 | (f) << 16 | (g) << 8 | (setting))
#define PS_FINALCOMBINERSETTING_CLAMP_SUM 0x80

// @hack type: one struct holds the three states, and its start and end then
// take the bias and the scale. five locals could hold these values separately
struct FogStates {
    float start;
    float end;
    float density;
};

// the final combiner starts with R0 and adds the specular colour if
// D3DRS_SPECULARENABLE is set. fog alpha blends the result with the fog colour
void fog_send(D3DDevice *device)
{
    passthrough_program_load(device);
    // @hack spelling: both branches send the final combiner. the send could
    // move below them
    if (D3D__RenderState[D3DRS_FOGENABLE]) {
        unsigned int table = D3D__RenderState[D3DRS_FOGTABLEMODE];
        FogStates fog;
        fog.start = bits_float(D3D__RenderState[D3DRS_FOGSTART]);
        fog.end = bits_float(D3D__RenderState[D3DRS_FOGEND]);
        fog.density = bits_float(D3D__RenderState[D3DRS_FOGDENSITY]);
        unsigned int generation = D3D__RenderState[D3DRS_RANGEFOGENABLE]
                                      ? NV097_SET_FOG_GEN_MODE_V_RADIAL
                                      : NV097_SET_FOG_GEN_MODE_V_PLANAR;
        unsigned int mode;
        if (table == D3DFOG_NONE) {
            fog.start = 1.0F;
            fog.end = 1.0F;
            mode = NV097_SET_FOG_MODE_V_LINEAR;
            generation = NV097_SET_FOG_GEN_MODE_V_SPEC_ALPHA;
        } else if (table == D3DFOG_LINEAR) {
            float scale;
            if (fog.end != fog.start) {
                scale = 1.0F / (fog.end - fog.start);
            } else {
                scale = FOG_EMPTY_RANGE_SCALE;
            }
            mode = NV097_SET_FOG_MODE_V_LINEAR;
            fog.start = fog.end * scale + 1.0F;
            fog.end = -scale;
        } else {
            fog.start = FOG_EXP_BIAS;
            if (table == D3DFOG_EXP) {
                fog.end = fog.density * FOG_EXP_SCALE;
                mode = NV097_SET_FOG_MODE_V_EXP;
            } else {
                fog.end = fog.density * FOG_EXP2_SCALE;
                mode = NV097_SET_FOG_MODE_V_EXP2;
            }
        }
        PushWord *put = push_begin(device);
        // @hack type: params writes the floats through a float pointer. put
        // could store the same bits
        float *params = (float *)(put + 6);
        put[0] = PUSH_COMMAND(NV097_SET_FOG_GEN_MODE, 2);
        put[1] = generation;
        put[2] = 1;
        put[3] = PUSH_COMMAND(NV097_SET_FOG_MODE, 1);
        put[4] = mode;
        put[5] = PUSH_COMMAND(NV097_SET_FOG_PARAMS, 3);
        params[0] = fog.start;
        params[1] = fog.end;
        put[8] = 0;
        if (device->pixel_shader && device->shader_final_inputs) {
            device->put = put + 9;
            return;
        }
        device->put = command_write_two(
            put + 9, PUSH_COMMAND(NV097_SET_COMBINER_SPECULAR_FOG_CW0, 2),
            D3D__RenderState[D3DRS_SPECULARENABLE]
                ? PS_FINALCOMBINERINPUTSABCD(PS_REGISTER_FOG | PS_CHANNEL_ALPHA,
                                             PS_REGISTER_V1R0_SUM,
                                             PS_REGISTER_FOG, PS_REGISTER_ZERO)
                : PS_FINALCOMBINERINPUTSABCD(PS_REGISTER_FOG | PS_CHANNEL_ALPHA,
                                             PS_REGISTER_R0, PS_REGISTER_FOG,
                                             PS_REGISTER_ZERO),
            PS_FINALCOMBINERINPUTSEFG(PS_REGISTER_ZERO, PS_REGISTER_ZERO,
                                      PS_REGISTER_R0 | PS_CHANNEL_ALPHA,
                                      PS_FINALCOMBINERSETTING_CLAMP_SUM));
    } else {
        PushWord *put = push_begin(device);
        put[0] = PUSH_COMMAND(NV097_SET_FOG_ENABLE, 1);
        put[1] = 0;
        if (device->pixel_shader && device->shader_final_inputs) {
            device->put = put + 2;
            return;
        }
        device->put = command_write_two(
            put + 2, PUSH_COMMAND(NV097_SET_COMBINER_SPECULAR_FOG_CW0, 2),
            D3D__RenderState[D3DRS_SPECULARENABLE]
                ? PS_FINALCOMBINERINPUTSABCD(PS_REGISTER_ZERO, PS_REGISTER_ZERO,
                                             PS_REGISTER_ZERO,
                                             PS_REGISTER_V1R0_SUM)
                : PS_FINALCOMBINERINPUTSABCD(PS_REGISTER_ZERO, PS_REGISTER_ZERO,
                                             PS_REGISTER_ZERO, PS_REGISTER_R0),
            PS_FINALCOMBINERINPUTSEFG(PS_REGISTER_ZERO, PS_REGISTER_ZERO,
                                      PS_REGISTER_R0 | PS_CHANNEL_ALPHA,
                                      PS_FINALCOMBINERSETTING_CLAMP_SUM));
    }
}

// methods for stage 0. consecutive stages are 4 bytes apart for the enable
// command and sizeof(D3DMATRIX) bytes apart for the matrix
#define NV097_SET_TEXTURE_MATRIX_ENABLE 0x420
#define NV097_SET_TEXTURE_MATRIX 0x6c0

// in D3DTSS_TEXTURETRANSFORMFLAGS, how many coordinates the transform gives
#define TRANSFORM_COUNT 0xff

// how many coordinates go in and out, and whether the last divides the rest
#define TRANSFORM_KEY(inputs, outputs, projected)                              \
    ((inputs) << 8 | (outputs) << 4 | (projected))

static inline void matrix_row_set(float *row, float a, float b, float c,
                                  float d)
{
    row[0] = a;
    row[1] = b;
    row[2] = c;
    row[3] = d;
}

// each hardware matrix row corresponds to a Direct3D column and produces s, t,
// r or q. for input (s, t, 0, 1), put the translation from the third Direct3D
// row in the fourth input position. a projected transform sends its last output
// to q
void __stdcall texture_transforms_send(D3DDevice *device)
{
    if (device->vertex_shader->flags &
        (VERTEX_SHADER_PRETRANSFORMED | VERTEX_SHADER_PROGRAM)) {
        return;
    }
    // @hack redundant: D3DSCM_NORESERVEDCONSTANTS masked off, though
    // constant_mode never holds it
    if ((device->constant_mode & ~D3DSCM_NORESERVEDCONSTANTS) ==
        D3DSCM_192CONSTANTS) {
        return;
    }
    for (unsigned int stage = 0; stage < D3DTSS_MAXSTAGES; stage++) {
        unsigned int flags =
            D3D__TextureState[stage][D3DTSS_TEXTURETRANSFORMFLAGS];
        PushWord *put = push_begin(device);
        // @hack spelling: repeat the command store on both paths. one store
        // before the test covers both
        if (flags == D3DTTFF_DISABLE) {
            put[0] = PUSH_COMMAND(NV097_SET_TEXTURE_MATRIX_ENABLE, 1) +
                     stage * sizeof(PushWord);
            put[1] = 0;
            device->put = put + 2;
            continue;
        }
        unsigned int index = D3D__TextureState[stage][D3DTSS_TEXCOORDINDEX];
        unsigned int generation = index & TEXCOORD_GENERATION;
        unsigned int inputs;
        if (generation) {
            inputs = 3;
        } else {
            unsigned int set = index & TEXCOORD_SET;
            inputs =
                (device->vertex_shader->texcoord_counts >> (set * 8)) & 0xff;
            if (!inputs) {
                inputs = 2;
            }
        }
        const float (*m)[4] = device->transforms[D3DTS_TEXTURE0 + stage].m;
        put[0] = PUSH_COMMAND(NV097_SET_TEXTURE_MATRIX_ENABLE, 1) +
                 stage * sizeof(PushWord);
        // @hack spelling: outputs and key sit between the put[0] and put[1]
        // stores, though one key expression above put[0], with no outputs
        // local, could replace them
        unsigned int outputs = flags & TRANSFORM_COUNT;
        unsigned int key =
            TRANSFORM_KEY(inputs, outputs, (flags & D3DTTFF_PROJECTED) != 0);
        put[1] = 1;
        put[2] = PUSH_COMMAND(NV097_SET_TEXTURE_MATRIX, 16) +
                 stage * sizeof(D3DMATRIX);
        // @hack type: rows is a float pointer into put for the matrix floats.
        // put can take their bits directly
        float *rows = (float *)(put + 3);
        put += 19;
        switch (key) {
        case TRANSFORM_KEY(2, 2, 0):
            matrix_row_set(rows + 0, m[0][0], m[1][0], 0.0F, m[2][0]);
            matrix_row_set(rows + 4, m[0][1], m[1][1], 0.0F, m[2][1]);
            matrix_row_set(rows + 8, 0.0F, 0.0F, 0.0F, 0.0F);
            matrix_row_set(rows + 12, 0.0F, 0.0F, 0.0F, 1.0F);
            break;
        case TRANSFORM_KEY(2, 3, 0):
            matrix_row_set(rows + 0, m[0][0], m[1][0], 0.0F, m[2][0]);
            matrix_row_set(rows + 4, m[0][1], m[1][1], 0.0F, m[2][1]);
            matrix_row_set(rows + 8, m[0][2], m[1][2], 0.0F, m[2][2]);
            matrix_row_set(rows + 12, 0.0F, 0.0F, 0.0F, 1.0F);
            break;
        case TRANSFORM_KEY(2, 3, 1):
            matrix_row_set(rows + 0, m[0][0], m[1][0], 0.0F, m[2][0]);
            matrix_row_set(rows + 4, m[0][1], m[1][1], 0.0F, m[2][1]);
            matrix_row_set(rows + 8, 0.0F, 0.0F, 0.0F, 0.0F);
            matrix_row_set(rows + 12, m[0][2], m[1][2], 0.0F, m[2][2]);
            break;
        case TRANSFORM_KEY(2, 4, 1):
            matrix_row_set(rows + 0, m[0][0], m[1][0], 0.0F, m[2][0]);
            matrix_row_set(rows + 4, m[0][1], m[1][1], 0.0F, m[2][1]);
            matrix_row_set(rows + 8, m[0][2], m[1][2], 0.0F, m[2][2]);
            matrix_row_set(rows + 12, m[0][3], m[1][3], 0.0F, m[2][3]);
            break;
        case TRANSFORM_KEY(3, 2, 0):
            matrix_row_set(rows + 0, m[0][0], m[1][0], m[2][0], m[3][0]);
            matrix_row_set(rows + 4, m[0][1], m[1][1], m[2][1], m[3][1]);
            matrix_row_set(rows + 8, 0.0F, 0.0F, 0.0F, 0.0F);
            matrix_row_set(rows + 12, 0.0F, 0.0F, 0.0F, 1.0F);
            break;
        case TRANSFORM_KEY(3, 3, 0):
            matrix_row_set(rows + 0, m[0][0], m[1][0], m[2][0], m[3][0]);
            matrix_row_set(rows + 4, m[0][1], m[1][1], m[2][1], m[3][1]);
            matrix_row_set(rows + 8, m[0][2], m[1][2], m[2][2], m[3][2]);
            matrix_row_set(rows + 12, 0.0F, 0.0F, 0.0F, 1.0F);
            break;
        case TRANSFORM_KEY(3, 3, 1):
            matrix_row_set(rows + 0, m[0][0], m[1][0], m[2][0], m[3][0]);
            matrix_row_set(rows + 4, m[0][1], m[1][1], m[2][1], m[3][1]);
            matrix_row_set(rows + 8, 0.0F, 0.0F, 0.0F, 0.0F);
            matrix_row_set(rows + 12, m[0][2], m[1][2], m[2][2], m[3][2]);
            break;
        case TRANSFORM_KEY(3, 4, 1):
            matrix_row_set(rows + 0, m[0][0], m[1][0], m[2][0], m[3][0]);
            matrix_row_set(rows + 4, m[0][1], m[1][1], m[2][1], m[3][1]);
            matrix_row_set(rows + 8, m[0][2], m[1][2], m[2][2], m[3][2]);
            matrix_row_set(rows + 12, m[0][3], m[1][3], m[2][3], m[3][3]);
            break;
        default:
            __assume(0);
        }
        device->put = put;
    }
}
