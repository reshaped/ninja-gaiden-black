// each ripple draws a strip that samples screen buffer 1 through a bump map

#include <d3d8.h>
#include <d3d8types.h>
#include <math.h>
#include <string.h>
#include <winerror.h>
#include <xgraphics.h>
#include "camera/view.h"
#include "math/angle.h"
#include "math/float.h"
#include "math/float_quotient.h"
#include "math/float_word.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "render/color.h"
#include "render/draw_queue.h"
#include "render/shader.h"
#include "render/state_cache.h"
#include "render/vertex_draw.h"
#include "screen/buffer.h"
#include "screen/ripple.h"
#include "system/main.h"

void ripple_draw(Ripple *ripple);
int ripple_strip_project(D3DResource **buffer, float alpha);
int ripple_pixel_shader_create(void);
int ripple_texture_create(D3DTexture **out, unsigned int width,
                          unsigned int height, unsigned int phase,
                          unsigned int phases);
int ripple_strip_buffer_create(D3DResource **out);

#define RIPPLE_WAVE_ANGLE (TURN_RADIANS / 16) // a wave is 16 texels long
#define RIPPLE_HEIGHT 8.0F // at the centre, in texels

// height in texels at distance from the centre. successive phases differ by
// phase_angle radians
static inline float ripple_height(float distance, float radius,
                                  unsigned int phase, float phase_angle)
{
    if (distance > radius) {
        return 0.0F;
    }
    float fall = (radius - distance) / radius;
    return sin((float)phase * phase_angle - distance * RIPPLE_WAVE_ANGLE) *
           fall * fall * RIPPLE_HEIGHT;
}

// texture index per step of a long ripple. short ripples use the last
// RIPPLE_SHORT_STEPS entries
extern const int ripple_textures_by_step[RIPPLE_LONG_STEPS] = {
#include "screen/ripple/ripple_textures_by_step.inc"
};

// what each of a ripple's buffers starts as
extern const EffectVertex ripple_strip_vertices[RIPPLE_STRIP_VERTICES] = {
#include "screen/ripple/ripple_strip_vertices.inc"
};

extern const float unread_3e9c70[5] = {
#include "screen/ripple/unread_3e9c70.inc"
};

D3DTexture *ripple_textures[RIPPLE_TEXTURES];

PixelShader *ripple_pixel_shader;

Ripple screen_ripples[RIPPLES];

// system_state.frame_count at the last start, or at ripples_init
//
// @bug logic: scene_command_random_seed makes the count 0 and leaves this as it
// is. no ripple then starts until the count has passed it again
unsigned int ripple_last_start;

#define RIPPLE_TEXTURE_SIDE 128

int ripples_init(void)
{
    ripple_last_start = system_state.frame_count;
    for (unsigned int i = 0; i < RIPPLES; i++) {
        Ripple *ripple = &screen_ripples[i];
        ripple->steps_left = RIPPLE_FREE;
        // @bug memory: the results go untested. a buffer the heap has no room
        // for is null, and its first draw locks it
        ripple_strip_buffer_create(&ripple->buffers[0]);
        ripple_strip_buffer_create(&ripple->buffers[1]);
        ripple->buffer = 0;
    }
    for (unsigned int phase = 0; phase < RIPPLE_TEXTURES; phase++) {
        ripple_texture_create(&ripple_textures[phase], RIPPLE_TEXTURE_SIDE,
                              RIPPLE_TEXTURE_SIDE, phase, RIPPLE_TEXTURES);
    }
    ripple_pixel_shader_create();
    return 1;
}

int ripple_start_long(const Matrix *matrix)
{
    if (ripple_last_start + RIPPLE_LONG_WAIT <= system_state.frame_count) {
        Ripple *ripple = screen_ripples;
        for (unsigned int i = 0; i < RIPPLES; i++, ripple++) {
            if (ripple->steps_left <= RIPPLE_FREE) {
                ripple->steps_left = RIPPLE_LONG_STEPS;
                matrix_copy(&ripple->matrix, matrix);
                ripple_last_start = system_state.frame_count;
                break;
            }
        }
    }
    return 1;
}

int ripple_start_short(const Matrix *matrix)
{
    if (ripple_last_start + RIPPLE_SHORT_WAIT <= system_state.frame_count) {
        Ripple *ripple = screen_ripples;
        for (unsigned int i = 0; i < RIPPLES; i++, ripple++) {
            if (ripple->steps_left <= RIPPLE_FREE) {
                ripple->steps_left = RIPPLE_SHORT_STEPS;
                matrix_copy(&ripple->matrix, matrix);
                ripple_last_start = system_state.frame_count;
                break;
            }
        }
    }
    return 1;
}

int ripples_step(void)
{
    for (int i = 0; i < RIPPLES; i++) {
        if (screen_ripples[i].steps_left > RIPPLE_FREE) {
            screen_ripples[i].steps_left--;
        }
    }
    return 1;
}

int ripples_queue(void)
{
    if (!state_cache.transforms[D3DTS_PROJECTION]) {
        return 0;
    }
    for (unsigned int i = 0; i < RIPPLES; i++) {
        Ripple *ripple = &screen_ripples[i];
        if (ripple->steps_left > RIPPLE_FREE) {
            DrawItem item;
            item.argument = (DrawArgument)ripple;
            item.function = DRAW_CALLBACK(ripple_draw);
            item.key.order = RIPPLE_ORDER;
            draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_MIDDLE);
        }
    }
    return 1;
}

#define RIPPLE_BUMP_SCALE 0.1F // at the start of a long ripple
// fade as the camera approaches. keep the thresholds one unit apart because the
// distance difference directly sets alpha
#define RIPPLE_CLOSE_FADE_START 3.0F
#define RIPPLE_CLOSE_FADE_END 2.0F

// a long ripple must have stepped once before it is drawn, or its texture's
// index is read from before ripple_textures_by_step
void ripple_draw(Ripple *ripple)
{
    int texture =
        ripple_textures_by_step[RIPPLE_LONG_STEPS - 1 - ripple->steps_left];
    render_state_set_cached_inline(D3DRS_ZENABLE, D3DZB_TRUE);
    render_state_set_cached_inline(D3DRS_ZWRITEENABLE, 0);
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 1);
    render_state_set_cached_inline(D3DRS_ALPHATESTENABLE, 1);
    render_state_set_cached_inline(D3DRS_CULLMODE, D3DCULL_NONE);
    render_state_set_cached_inline(D3DRS_LIGHTING, 0);
    render_state_set_cached_inline(D3DRS_FOGENABLE, 0);
    render_state_set_cached_inline(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    render_state_set_cached_inline(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    transform_set_cached(D3DTS_WORLD, &ripple->matrix);
    transform_set_cached(D3DTS_WORLD1, &ripple->matrix);
    transform_set_cached(D3DTS_WORLD2, &ripple->matrix);
    texture_set_cached(0, ripple_textures[texture]);
    texture_set_cached(1, screen_buffers[1].texture);
    texture_set_cached(2, 0);
    texture_stage_state_set_cached_inline(2, D3DTSS_COLOROP, D3DTOP_DISABLE);
    texture_stage_state_set_cached_inline(2, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    texture_set_cached(3, 0);
    texture_stage_state_set_cached_inline(3, D3DTSS_COLOROP, D3DTOP_DISABLE);
    texture_stage_state_set_cached_inline(3, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    render_state_set_cached_inline(D3DRS_TEXTUREFACTOR, OPAQUE_WHITE);
    texture_stage_state_set_cached(0, D3DTSS_MINFILTER, D3DTEXF_POINT);
    texture_stage_state_set_cached(0, D3DTSS_MAGFILTER, D3DTEXF_POINT);
    texture_stage_state_set_cached(1, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
    texture_stage_state_set_cached(1, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
    texture_stage_state_set_cached(1, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached(1, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
    unsigned int scale = float_bits(
        (FLOAT_QUOTIENT(ripple->steps_left, (float)RIPPLE_LONG_STEPS)) *
        RIPPLE_BUMP_SCALE);
    texture_stage_state_set_cached_inline(1, D3DTSS_BUMPENVMAT00, scale);
    texture_stage_state_set_cached_inline(1, D3DTSS_BUMPENVMAT01, 0);
    texture_stage_state_set_cached_inline(1, D3DTSS_BUMPENVMAT10, 0);
    texture_stage_state_set_cached_inline(1, D3DTSS_BUMPENVMAT11, scale);
    texture_stage_state_set_cached(0, D3DTSS_TEXTURETRANSFORMFLAGS,
                                   D3DTTFF_DISABLE);
    texture_stage_state_set_cached_inline(0, D3DTSS_TEXCOORDINDEX, 0);
    texture_stage_state_set_cached(1, D3DTSS_TEXTURETRANSFORMFLAGS,
                                   D3DTTFF_DISABLE);
    texture_stage_state_set_cached_inline(1, D3DTSS_TEXCOORDINDEX, 1);
    // @hack type: steps_left * 3 is compared as unsigned, not signed
    float alpha =
        (unsigned int)(ripple->steps_left * 3) > RIPPLE_LONG_STEPS
            ? 1.0F
            : FLOAT_QUOTIENT((ripple->steps_left * 3.0F), RIPPLE_LONG_STEPS);
    float distance =
        vector_distance(&camera.position, (const Vector *)&ripple->matrix._41);
    if (distance < RIPPLE_CLOSE_FADE_START) {
        alpha *= level_clamp(distance - RIPPLE_CLOSE_FADE_END);
    }
    ripple->buffer = !ripple->buffer;
    ripple_strip_project(&ripple->buffers[ripple->buffer], alpha);
    vertex_shader_set_cached_inline(D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX3);
    pixel_shader_set_cached(ripple_pixel_shader);
    D3DDevice_SetStreamSource(0, ripple->buffers[ripple->buffer],
                              sizeof(EffectVertex));
    D3DDevice_DrawVertices(D3DPT_TRIANGLESTRIP, 0, RIPPLE_STRIP_VERTICES);
    pixel_shader_set_cached(0);
    render_state_set_cached(D3DRS_ALPHATESTENABLE, 0);
}

// give each vertex the point of screen buffer 1 that lies behind it as its
// second texture coordinates, and scale its colour's low byte by alpha, from 0
// to 1. the pixel shader takes that byte as the alpha
int ripple_strip_project(D3DResource **buffer, float alpha)
{
    __declspec(align(16)) Matrix saved;
    Matrix transform;
    matrix_copy_inline(&saved, &matrix_current);
    transform = *state_cache.transforms[D3DTS_PROJECTION];
    matrix_copy_inline(&matrix_current, &transform);
    transform = *state_cache.transforms[D3DTS_VIEW];
    matrix_product(&matrix_current, &transform, &matrix_current);
    transform = *state_cache.transforms[D3DTS_WORLD];
    matrix_product(&matrix_current, &transform, &matrix_current);
    EffectVertex *vertex = (EffectVertex *)vertex_buffer_lock(*buffer);
    const EffectVertex *from = ripple_strip_vertices;
    Vector point;
    for (int i = 0; i < RIPPLE_STRIP_VERTICES; i++, vertex++, from++) {
        point.x = vertex->x;
        point.y = vertex->y;
        point.z = vertex->z;
        point.w = 1.0F;
        matrix_current_transform_point_in_place(&point.x);
        // point.w is the depth to divide by. the near plane plus the projected
        // z comes close to it
        float scale = 1.0F / (camera.view_near + point.z);
        point.x = scale * point.x;
        point.y = scale * point.y;
        vertex->u1 = (point.x + 1.0F) * 0.5F;
        vertex->v1 = 0.5F - point.y * 0.5F;
        unsigned int color = from->color;
        unsigned int low = (unsigned int)FLOAT_WORD(((color & 0xff) * alpha));
        // @hack redundant: alpha already keeps low below 256
        vertex->color = (color & 0xffffff00) | (low & 0xff);
    }
    matrix_copy_inline(&matrix_current, &saved);
    return 0;
}

// stage 1 reads screen buffer 1 at points moved by stage 0's slopes, and its
// colour is drawn with the blue of the vertex as the alpha. it returns 0
int ripple_pixel_shader_create(void)
{
    D3DPIXELSHADERDEF definition;
    memset(&definition, 0, sizeof(definition));
    definition.PSTextureModes =
        PS_TEXTUREMODES(PS_TEXTUREMODES_PROJECT2D, PS_TEXTUREMODES_BUMPENVMAP,
                        PS_TEXTUREMODES_NONE, PS_TEXTUREMODES_NONE);
    // @hack redundant: three stores of the 0 that memset left
    definition.PSDotMapping = 0;
    definition.PSInputTexture = 0;
    definition.PSCompareMode = 0;
    definition.PSCombinerCount = PS_COMBINERCOUNT(1, 0);
    definition.PSRGBInputs[0] =
        PS_COMBINERINPUTS(PS_REGISTER_T0 + 1, PS_REGISTER_ONE, PS_REGISTER_ZERO,
                          PS_REGISTER_ZERO);
    definition.PSAlphaInputs[0] =
        PS_COMBINERINPUTS(PS_REGISTER_ONE | PS_CHANNEL_ALPHA, PS_REGISTER_V0,
                          PS_REGISTER_ZERO, PS_REGISTER_ZERO);
    definition.PSRGBOutputs[0] = PS_COMBINEROUTPUTS(
        PS_REGISTER_R0, PS_REGISTER_DISCARD, PS_REGISTER_DISCARD, 0);
    definition.PSAlphaOutputs[0] = PS_COMBINEROUTPUTS(
        PS_REGISTER_R0, PS_REGISTER_DISCARD, PS_REGISTER_DISCARD, 0);
    definition.PSFinalCombinerInputsABCD = PS_COMBINERINPUTS(
        PS_REGISTER_ZERO, PS_REGISTER_R0, PS_REGISTER_R0, PS_REGISTER_ZERO);
    definition.PSFinalCombinerInputsEFG = PS_COMBINERINPUTS(
        PS_REGISTER_ZERO, PS_REGISTER_ZERO, PS_REGISTER_R0 | PS_CHANNEL_ALPHA,
        PS_FINALCOMBINERSETTING_CLAMP_SUM);
    D3DDevice_CreatePixelShader(&definition, &ripple_pixel_shader);
    return 0;
}

#define RIPPLE_SLOPE_SCALE (127.0F / HALF_TURN_RADIANS) // to a signed byte
#define RIPPLE_SLOPE_STRENGTH 0.4F

// square V8U8 slope map. the low byte measures the drop to the right and the
// high byte the rise toward the next row. the return value is always zero
int ripple_texture_create(D3DTexture **out, unsigned int width,
                          unsigned int height, unsigned int phase,
                          unsigned int phases)
{
    if (device_create_texture(width, height, D3DFMT_V8U8, out) < 0) {
        return 0;
    }
    // two bytes per texel leave half the buffer unused
    //
    // @bug memory: allocation failure leaves a null buffer for the loop to
    // write through
    unsigned short *slopes = (unsigned short *)operator new(width * height * 4);
    unsigned short *at = slopes;
    unsigned int centre = width / 2;
    float phase_angle = TURN_RADIANS / (float)phases;
    for (unsigned int y = 0; y < height; y++) {
        for (unsigned int x = 0; x < width; x++) {
            unsigned int dy2 = (y - centre) * (y - centre);
            float radius = (float)centre;
            unsigned int right = x == width - 1 ? x : x + 1;
            unsigned int below = y == height - 1 ? y : y + 1;
            unsigned int dx2 = (x - centre) * (x - centre);
            float here = (sqrt((float)(dx2 + dy2)));
            float across =
                (sqrt((float)((right - centre) * (right - centre) + dy2)));
            float down =
                (sqrt((float)((below - centre) * (below - centre) + dx2)));
            float height_here = ripple_height(here, radius, phase, phase_angle);
            float height_across =
                ripple_height(across, radius, phase, phase_angle);
            float height_down = ripple_height(down, radius, phase, phase_angle);
            float u = (atan(height_here - height_across) * RIPPLE_SLOPE_SCALE) *
                      RIPPLE_SLOPE_STRENGTH;
            float v = (atan(height_here - height_down) * -RIPPLE_SLOPE_SCALE) *
                      RIPPLE_SLOPE_STRENGTH;
            unsigned char low =
                (unsigned char)FLOAT_WORD((u >= 0.0F ? u : u + 256.0F));
            unsigned char high =
                (unsigned char)FLOAT_WORD((v >= 0.0F ? v : v + 256.0F));
            *at++ = (unsigned short)(high << 8 | low);
        }
    }
    D3DTexture *texture = *out;
    D3DResource_BlockUntilNotBusy(texture);
    unsigned int data, pitch, slice, format, size;
    texture_level_layout(texture, 0, 0, &data, &pitch, &slice, &format, &size);
#ifdef NGB_ARM64
    void *dest = ngb::graphics_data(texture, data, slice);
    XGSwizzleRect(slopes, pitch, 0, dest, width, height, 0,
                  sizeof(unsigned short));
#else
    XGSwizzleRect(slopes, pitch, 0, (void *)data, width, height, 0,
                  sizeof(unsigned short));
#endif
    operator delete(slopes);
    return 0;
}

// make *out a vertex buffer of ripple_strip_vertices. it returns 0, or E_FAIL
// with *out null
int ripple_strip_buffer_create(D3DResource **out)
{
    if (D3DDevice_CreateVertexBuffer(sizeof(ripple_strip_vertices), 0, 0, 0,
                                     out) < 0) {
        return E_FAIL;
    }
    EffectVertex *to = (EffectVertex *)vertex_buffer_lock(*out);
    const EffectVertex *from = ripple_strip_vertices;
    int i = 0;
    do {
        to->x = from->x;
        to->y = from->y;
        to->z = from->z;
        to->color = from->color;
        to->u = from->u;
        to->v = from->v;
        to->u1 = from->u1;
        to->v1 = from->v1;
        to++;
        from++;
        i++;
    } while (i < RIPPLE_STRIP_VERTICES);
    return 0;
}
