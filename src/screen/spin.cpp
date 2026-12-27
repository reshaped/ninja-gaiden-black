#include <d3d8.h>
#include <d3d8types.h>
#include <string.h>
#include <xgraphics.h>
#include "math/angle.h"
#include "math/float_quotient.h"
#include "math/matrix_stack.h"
#include "render/color.h"
#include "render/graphics.h"
#include "render/state_cache.h"
#include "render/vertex.h"
#include "screen/screen.h"
#include "screen/spin.h"

int screen_spin_frame_draw(D3DSurface *target);
int screen_spin_captured_draw(void);
int screen_spin_feedback_draw(void);

// add offset to point. x must equal point.x and is ignored in place
static inline void point_add(ScreenPosition &point,
                             const ScreenPosition &offset, float x,
                             bool in_place = false)
{
    if (in_place) {
        point.x += offset.x;
    } else {
        point.x = x + offset.x;
    }
    point.y += offset.y;
    point.z += offset.z;
    point.w += offset.w;
}
// the same, with dx for offset.x
static inline void point_add_dx(ScreenPosition &point,
                                const ScreenPosition &offset, float x, float dx)
{
    float shift;
    memcpy(&shift, &dx, sizeof shift);
    point.x = shift + x;
    point.y += offset.y;
    point.z += offset.z;
    point.w += offset.w;
}

// a linear texture over the render target
D3DTexture screen_spin_alias;

void screen_spin_capture(void)
{
    screen_spin_alias_set();
    D3DSurface *target = D3DDevice_GetRenderTarget();
    D3DSurface *depth = D3DDevice_GetDepthStencilSurface();
    // @bug memory: the texture goes untested. where screen_buffers_create had
    // no room for it, it is null, and is read through here. screen_spin_tick
    // tests it only on later ticks
    //
    // @bug memory: the draw dereferences a null surface if allocation fails
    D3DSurface *surface =
        D3DTexture_GetSurfaceLevel2_inline(screen_spin_capture_texture, 0);
    D3DDevice_SetRenderTarget(surface, 0);
    screen_spin_frame_draw(surface);
    D3DResource_Release(surface);
    D3DDevice_SetRenderTarget(target, depth);
    D3DResource_Release(target);
    D3DResource_Release(depth);
}

// copy the frame over the whole of target. the corners of each quad here lie
// half a pixel up and left, on the edges of the target's pixels
int screen_spin_frame_draw(D3DSurface *target)
{
    render_states_default();
    D3DSURFACE_DESC target_description;
    D3DSurface_GetDesc(target, &target_description);
    D3DSURFACE_DESC alias_description;
    D3DTexture_GetLevelDesc(&screen_spin_alias, 0, &alias_description);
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
    texture_set_cached(0, &screen_spin_alias);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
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
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 0);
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

void screen_spin_alias_set(void)
{
    D3DSurface *target = D3DDevice_GetRenderTarget();
    D3DSURFACE_DESC description;
    D3DSurface_GetDesc(target, &description);
    memset(&screen_spin_alias, 0, sizeof(screen_spin_alias));
    XGSetTextureHeader(description.Width, description.Height, 1,
                       description.Format, &screen_spin_alias, target->Data,
                       description.Width * SCREEN_TARGET_PIXEL_BYTES);
    screen_spin_alias.Size = SCREEN_TARGET_SIZE;
    D3DResource_Release(target);
}

void screen_spin_draw(void)
{
    D3DSurface *target = D3DDevice_GetRenderTarget();
    D3DSurface *depth = D3DDevice_GetDepthStencilSurface();
    if (screen_spin_time < SCREEN_SPIN_HOLD_TIME) {
        screen_spin_captured_draw();
    }
    // @bug memory: a failed screen_buffers_create can leave
    // screen_spin_feedback_texture null for the next reads
    if (screen_spin_time != 0.0F) {
        screen_spin_feedback_draw();
    }
    // @bug memory: the draw dereferences a null surface if allocation fails
    D3DSurface *surface =
        D3DTexture_GetSurfaceLevel2_inline(screen_spin_feedback_texture, 0);
    D3DDevice_SetRenderTarget(surface, 0);
    screen_spin_frame_draw(surface);
    D3DResource_Release(surface);
    D3DDevice_SetRenderTarget(target, depth);
    D3DResource_Release(target);
    D3DResource_Release(depth);
}

// each draw adds SPIN_TURN_RATE for every step since SPIN_TURN_START
#define SPIN_TURN_START 10.0F
#define SPIN_TURN_RATE (ANGLE_TURN / 2048)
#define SPIN_GROWTH 0.02F // of the frame's size a step

// draw the captured frame about the screen's centre
int screen_spin_captured_draw(void)
{
    D3DTexture *texture = screen_spin_capture_texture;
    render_states_default();
    D3DSurface *target = D3DDevice_GetRenderTarget();
    D3DSURFACE_DESC target_description;
    D3DSurface_GetDesc(target, &target_description);
    D3DResource_Release(target);
    // @hack redundant: the texture's description, which nothing reads
    D3DSURFACE_DESC texture_description;
    D3DTexture_GetLevelDesc(texture, 0, &texture_description);
    // @hack type: the target's sides are converted and negated as ints, not
    // with (float) and -(float) on the unsigned sides
    float left = (float)-(int)target_description.Width * 0.5F;
    ScreenVertex quad[4];
    quad[0].u = 0.0F;
    quad[0].v = 0.0F;
    quad[1].u = 1.0F;
    quad[1].v = 0.0F;
    quad[2].u = 0.0F;
    quad[2].v = 1.0F;
    quad[3].u = 1.0F;
    quad[3].v = 1.0F;
    quad[0].position = ScreenPosition(
        left, (float)-(int)target_description.Height * 0.5F, 1.0F, 1.0F);
    quad[1].position = ScreenPosition(
        (float)(int)target_description.Width * 0.5F,
        (float)-(int)target_description.Height * 0.5F, 1.0F, 1.0F);
    // @hack spelling: the lower left corner is built in a local, x stored
    // before bottom is computed, not with ScreenPosition(left, bottom,
    // 1.0F, 1.0F)
    ScreenPosition lower_left;
    lower_left.x = left;
    float bottom = (float)(int)target_description.Height * 0.5F;
    lower_left.y = bottom;
    lower_left.z = 1.0F;
    lower_left.w = 1.0F;
    quad[2].position = lower_left;
    quad[3].position = ScreenPosition(
        (float)(int)target_description.Width * 0.5F, bottom, 1.0F, 1.0F);
    matrix_push_base();
    if (screen_spin_time > SPIN_TURN_START) {
        matrix_rotate_z(screen_spin_angle);
        screen_spin_angle +=
            (int)(screen_spin_time - SPIN_TURN_START) * SPIN_TURN_RATE;
        screen_spin_angle &= ANGLE_TURN - 1;
    }
    // @hack spelling: matrix_scale_inline written out, with y's scale
    // recomputed through a reference, not matrix_scale_inline(scale_x,
    // scale_x, 0.0F)
    float scale_x = screen_spin_time * SPIN_GROWTH + 1.0F;
    float scale_y;
    float &vertical = scale_y;
    vertical = screen_spin_time * SPIN_GROWTH + 1.0F;
    float scale[3] = {scale_x, scale_y, 0.0F};
    float *m = matrix_current.m;
    m[0] = scale[0] * m[0];
    m[4] = scale[1] * m[4];
    m[8] = scale[2] * m[8];
    m[1] = scale[0] * m[1];
    m[5] = scale[1] * m[5];
    m[9] = scale[2] * m[9];
    m[2] = scale[0] * m[2];
    m[6] = scale[1] * m[6];
    m[10] = scale[2] * m[10];
    matrix_current_transform_point_in_place(&quad[0].position.x);
    matrix_current_transform_point_in_place(&quad[1].position.x);
    matrix_current_transform_point_in_place(&quad[2].position.x);
    matrix_current_transform_point_in_place(&quad[3].position.x);
    matrix_pop(1);
    ScreenPosition centre((float)(int)target_description.Width * 0.5F - 0.5F,
                          bottom - 0.5F, 0.0F, 0.0F);
    point_add(quad[0].position, centre, 0.0F, true);
    point_add(quad[1].position, centre, quad[1].position.x);
    point_add(quad[2].position, centre, quad[2].position.x);
    point_add_dx(quad[3].position, centre, quad[3].position.x, centre.x);
    pixel_shader_set_cached(0);
    texture_set_cached(0, texture);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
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
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 0);
    render_state_set_cached_inline(D3DRS_BLENDOP, D3DBLENDOP_ADD);
    render_state_set_cached_inline(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    render_state_set_cached_inline(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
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

// the trail brightens to white by SPIN_TRAIL_PEAK. after SCREEN_SPIN_HOLD_TIME
// it fades to black over SPIN_TRAIL_FALL_STEPS
#define SPIN_TRAIL_PEAK 60.0F
#define SPIN_TRAIL_FALL_STEPS 90.0F

// add screen_spin_feedback_texture to the screen in the trail's grey
int screen_spin_feedback_draw(void)
{
    D3DTexture *texture = screen_spin_feedback_texture;
    render_states_default();
    D3DSurface *target = D3DDevice_GetRenderTarget();
    D3DSURFACE_DESC target_description;
    D3DSurface_GetDesc(target, &target_description);
    D3DResource_Release(target);
    // @hack redundant: the texture's description, which nothing reads
    D3DSURFACE_DESC texture_description;
    D3DTexture_GetLevelDesc(texture, 0, &texture_description);
    // @hack type: the target's sides are converted to float through int, not
    // straight from unsigned
    ScreenVertex quad[4];
    quad[0].position = ScreenPosition(-0.5F, -0.5F, 1.0F, 1.0F);
    quad[1].position = ScreenPosition(
        (float)(int)target_description.Width - 0.5F, -0.5F, 1.0F, 1.0F);
    quad[2].position = ScreenPosition(
        -0.5F, (float)(int)target_description.Height - 0.5F, 1.0F, 1.0F);
    quad[3].position = ScreenPosition(
        (float)(int)target_description.Width - 0.5F,
        (float)(int)target_description.Height - 0.5F, 1.0F, 1.0F);
    quad[0].u = 0.0F;
    quad[0].v = 0.0F;
    quad[1].u = 1.0F;
    quad[1].v = 0.0F;
    quad[2].u = 0.0F;
    quad[2].v = 1.0F;
    quad[3].u = 1.0F;
    quad[3].v = 1.0F;
    // @hack spelling: each arm packs a grey. the test could choose only the
    // level, with one pack after it
    unsigned int factor;
    if (screen_spin_time < SCREEN_SPIN_HOLD_TIME) {
        float level = FLOAT_QUOTIENT(screen_spin_time, SPIN_TRAIL_PEAK);
        float grey[4] = {level, level, level, 1.0F};
        factor = color_pack_unit_up(grey);
    } else {
        float level = FLOAT_QUOTIENT(
            (SCREEN_SPIN_HOLD_TIME + SPIN_TRAIL_FALL_STEPS - screen_spin_time),
            SPIN_TRAIL_FALL_STEPS);
        float grey[4] = {level, level, level, 1.0F};
        factor = color_pack_unit_up(grey);
    }
    render_state_set_cached_inline(D3DRS_TEXTUREFACTOR, factor);
    pixel_shader_set_cached(0);
    texture_set_cached(0, texture);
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
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 1);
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
    D3DDevice_DrawVerticesUP(D3DPT_QUADSTRIP, 4, quad, sizeof(ScreenVertex));
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    return 0;
}
