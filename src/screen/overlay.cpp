#include <d3d8.h>
#include <d3d8types.h>
#include <math.h>
#include <string.h>
#include <xgraphics.h>
#include "d3d8/device.h"
#include "math/ease.h"
#include "math/float_word.h"
#include "render/color.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "render/state_cache.h"
#include "render/vertex.h"
#include "screen/buffer.h"
#include "screen/overlay.h"
#include "screen/screen.h"
#include "system/compiler.h"
#include "system/main.h"

#define OVERLAY_FRAMES_DEFAULT 10
#define OVERLAY_DELAY_DEFAULT 0xf0 // in the alpha's units
#define OVERLAY_DECREMENT_DEFAULT 4

void screen_overlay_draw(ScreenOverlay *overlay);
void screen_overlay_place(void);

// the corners lie half a pixel up and left, on the edges of the pixels
static inline void quad_width_set(float width)
{
    screen_quad[0].x = -0.5F;
    screen_quad[1].x = width - 0.5F;
    screen_quad[2].x = -0.5F;
    screen_quad[3].x = width - 0.5F;
}

static inline void quad_height_set(float height)
{
    screen_quad[0].y = -0.5F;
    screen_quad[1].y = -0.5F;
    screen_quad[2].y = height - 0.5F;
    screen_quad[3].y = height - 0.5F;
}

static inline void quad_depth_set(void)
{
    for (int i = 0; i < 4; i++) {
        screen_quad[i].z = 0.0F;
    }
    for (int i = 0; i < 4; i++) {
        screen_quad[i].w = 1.0F;
    }
}

// a linear texture takes coordinates in texels, a swizzled one from 0 to 1
static inline void quad_uv_set(float u_scale, float v_scale)
{
    screen_quad[0].u = 0.0F * u_scale;
    screen_quad[0].v = 0.0F * v_scale;
    screen_quad[1].u = u_scale;
    screen_quad[1].v = screen_quad[0].v;
    screen_quad[2].u = screen_quad[0].u;
    screen_quad[2].v = v_scale;
    screen_quad[3].u = screen_quad[1].u;
    screen_quad[3].v = screen_quad[2].v;
}

static inline D3DSurface *surface_kept(D3DSurface *surface)
{
    D3DResource_AddRef(surface);
    return surface;
}

ScreenOverlay screen_overlay;

void screen_overlay_defaults_set(void)
{
    screen_overlay.ease.range[0] = 0.0F;
    screen_overlay.ease.curve = EASE_NONE;
    screen_overlay.ease.frame = 0;
    screen_overlay.ease.last_frame = 1;
    screen_overlay.ease.range[1] = 1.0F;
    screen_overlay.drawn_zoom_x = 1.0F;
    screen_overlay.drawn_zoom_y = 1.0F;
    screen_overlay.hold = 0;
    screen_overlay.fade_delay_left = 0;
    screen_overlay.decrement = OVERLAY_DECREMENT_DEFAULT;
    screen_overlay.started = 0;
    screen_overlay.place_index = -1;
    screen_overlay.placed = 0;
    screen_overlay.drawn_alpha = 0;
    screen_overlay.blend = SCREEN_OVERLAY_BLEND_SOURCE_ALPHA;
    screen_overlay.phase = SCREEN_OVERLAY_OFF;
    screen_overlay.captured = 0;
}

void screen_overlay_start(int placement, const ScreenOverlayParams *params)
{
    // @hack link: pass a pointer to keep effect_request's zoom calculation
    // before this call
    ScreenOverlay *overlay = &screen_overlay;
    if (screen_flags & SCREEN_CAPTURED) {
        return;
    }
    if (params && params->version >= SCREEN_OVERLAY_PARAMS_VERSION) {
        overlay->placement = placement;
        overlay->frames = params->frames;
        overlay->curve = params->curve;
        overlay->alpha = params->alpha;
        overlay->fade_delay = params->fade_delay;
        if (params->version >= SCREEN_OVERLAY_PARAMS_BLEND_VERSION) {
            overlay->blend = params->blend;
        } else {
            overlay->blend = SCREEN_OVERLAY_BLEND_SOURCE_ALPHA;
        }
    } else {
        overlay->placement = placement;
        overlay->frames = OVERLAY_FRAMES_DEFAULT;
        overlay->curve = EASE_LINE;
        overlay->alpha = SCREEN_OVERLAY_START_ALPHA;
        overlay->fade_delay = OVERLAY_DELAY_DEFAULT;
        overlay->blend = SCREEN_OVERLAY_BLEND_SOURCE_ALPHA;
    }
    overlay->started = 1;
    overlay->phase = SCREEN_OVERLAY_SHOWN;
    overlay->ease.range[0] = 0.0F;
    overlay->ease.curve = overlay->curve;
    overlay->ease.range[1] = 1.0F;
    overlay->ease.frame = 0;
    overlay->ease.last_frame = overlay->frames;
    overlay->hold = -1;
    screen_flags |= SCREEN_OVERLAID;
    overlay->captured = 0;
}

void screen_overlay_step(void)
{
    ScreenOverlay *overlay = &screen_overlay;
    if (!(screen_flags & SCREEN_OVERLAID)) {
        return;
    }
    if (overlay->hold > 0) {
        overlay->hold--;
    } else if (overlay->hold == 0 && overlay->fade_delay_left) {
        overlay->fade_delay_left =
            overlay->fade_delay_left < overlay->decrement
                ? 0
                : overlay->fade_delay_left - overlay->decrement;
    } else if (overlay->phase == SCREEN_OVERLAY_FADING) {
        overlay->alpha = overlay->alpha < overlay->decrement
                             ? 0
                             : overlay->alpha - overlay->decrement;
        if (overlay->alpha <= 0) {
            screen_overlay_reset();
        }
    }
}

#define OVERLAY_ORDER 310 // in DRAW_LAST, before the overlay's capture

void screen_overlay_queue(void)
{
    if (screen_overlay.captured && !system_state.unk_f4) {
        DrawItem item;
        item.argument = (DrawArgument)&screen_overlay;
        item.function = DRAW_CALLBACK(screen_overlay_draw);
        item.key.order = OVERLAY_ORDER;
        draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_LAST);
    }
}

void screen_overlay_fade_out(unsigned char count)
{
    screen_overlay.phase = SCREEN_OVERLAY_FADING;
    screen_overlay.hold = 0;
    screen_overlay.decrement = screen_overlay.alpha / count;
}

int screen_overlay_reset(void)
{
    screen_flags &= ~SCREEN_OVERLAID;
    screen_overlay.phase = SCREEN_OVERLAY_OFF;
    screen_overlay.started = 0;
    screen_overlay.captured = 0;
    if (screen_overlay.hold) {
        screen_overlay.ease.range[0] = 0.0F;
        screen_overlay.ease.curve = EASE_NONE;
        screen_overlay.ease.frame = 0;
        screen_overlay.ease.last_frame = 1;
        screen_overlay.ease.range[1] = 1.0F;
        screen_overlay.drawn_zoom_x = 1.0F;
        screen_overlay.drawn_zoom_y = 1.0F;
        screen_overlay.fade_delay_left = 0;
        screen_overlay.decrement = OVERLAY_DECREMENT_DEFAULT;
        screen_overlay.started = 0;
        screen_overlay.place_index = -1;
        screen_overlay.placed = 0;
        screen_overlay.drawn_alpha = 0;
        screen_overlay.blend = SCREEN_OVERLAY_BLEND_SOURCE_ALPHA;
        screen_overlay.phase = SCREEN_OVERLAY_OFF;
        screen_overlay.captured = 0;
        screen_overlay.hold = 0;
        return 1;
    }
    return 0;
}

void screen_overlay_ease_apply(float value)
{
    float share;
    if (screen_overlay.ease.range[1] != 0.0F) {
        share = value / screen_overlay.ease.range[1];
    } else {
        share = 1.0F;
    }
    screen_overlay.drawn_alpha =
        (unsigned char)FLOAT_WORD((screen_overlay.alpha * share));
    // after easing ends, every draw restarts the delay. a fade out can only
    // begin if enough steps pass between draws. callers pass zero, unlike the
    // defaults
    screen_overlay.fade_delay_left = (int)(screen_overlay.fade_delay * share);
    screen_overlay.ease_value = value;
    screen_overlay.drawn_zoom_x = screen_overlay.zoom_x;
    screen_overlay.drawn_zoom_y = screen_overlay.zoom_y;
}

void __stdcall screen_overlay_buffer_draw(ScreenOverlay *overlay,
                                          unsigned int color)
{
    for (int i = 0; i < 4; i++) {
        screen_quad[i].color = color;
    }
    render_state_set_cached_inline(D3DRS_ZWRITEENABLE, 0);
    render_state_set_cached_inline(D3DRS_TEXTUREFACTOR, OPAQUE_WHITE);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSU,
                                          D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSV,
                                          D3DTADDRESS_CLAMP);
    if (overlay->blend == SCREEN_OVERLAY_BLEND_SOURCE_ALPHA) {
        screen_quad_draw(screen_buffers[0].texture, screen_quad);
    } else {
        screen_quad_draw_blended(screen_buffers[0].texture, screen_quad,
                                 SCREEN_QUAD_FADED, &color);
    }
    texture_set_cached(0, 0);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    render_state_set_cached_inline(D3DRS_ZWRITEENABLE, 1);
}

void __stdcall screen_overlay_shown_frame_draw(ScreenOverlay *overlay,
                                               unsigned int factor,
                                               unsigned short width,
                                               unsigned short height)
{
    // the device swaps the memory behind the surfaces each frame
    overlay->shown_texture->Data = overlay->shown_buffer->Data;
    for (int i = 0; i < 4; i++) {
        screen_quad[i].color = OPAQUE_WHITE;
    }
    quad_width_set((float)width);
    quad_height_set((float)height);
    quad_depth_set();
    quad_uv_set((float)present_parameters.BackBufferWidth,
                (float)present_parameters.BackBufferHeight);
    render_state_set_cached_inline(D3DRS_ZWRITEENABLE, 0);
    render_state_set_cached_inline(D3DRS_TEXTUREFACTOR, OPAQUE_WHITE);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSU,
                                          D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSV,
                                          D3DTADDRESS_CLAMP);
    screen_quad_draw_blended(overlay->shown_texture, screen_quad,
                             SCREEN_QUAD_FADED, &factor);
    texture_set_cached(0, 0);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    render_state_set_cached_inline(D3DRS_ZWRITEENABLE, 1);
    quad_width_set((float)present_parameters.BackBufferWidth);
    quad_height_set((float)present_parameters.BackBufferHeight);
    quad_depth_set();
    quad_uv_set(1.0F, 1.0F);
}

void __stdcall screen_overlay_drawn_frame_draw(ScreenOverlay *overlay,
                                               unsigned int factor,
                                               unsigned short width,
                                               unsigned short height)
{
    overlay->drawn_texture->Data = overlay->drawn_buffer->Data;
    for (int i = 0; i < 4; i++) {
        screen_quad[i].color = OPAQUE_WHITE;
    }
    quad_width_set((float)width);
    quad_height_set((float)height);
    quad_depth_set();
    quad_uv_set((float)present_parameters.BackBufferWidth,
                (float)present_parameters.BackBufferHeight);
    render_state_set_cached_inline(D3DRS_ZWRITEENABLE, 0);
    render_state_set_cached_inline(D3DRS_TEXTUREFACTOR, OPAQUE_WHITE);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSU,
                                          D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSV,
                                          D3DTADDRESS_CLAMP);
    screen_quad_draw_blended(overlay->drawn_texture, screen_quad,
                             SCREEN_QUAD_FADED, &factor);
    texture_set_cached(0, 0);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    render_state_set_cached_inline(D3DRS_ZWRITEENABLE, 1);
    quad_width_set((float)present_parameters.BackBufferWidth);
    quad_height_set((float)present_parameters.BackBufferHeight);
    quad_depth_set();
    quad_uv_set(1.0F, 1.0F);
}

#define OVERLAY_POINT_DEFAULT 256.0F // across and down

void __stdcall screen_overlay_init(ScreenOverlay *overlay)
{
    D3DDevice *device = D3D__pDevice;
    overlay->shown_buffer = surface_kept(device->buffers[1]);
    overlay->drawn_buffer = surface_kept(device->buffers[0]);
    D3DSURFACE_DESC description;
    memset(&overlay->shown_view, 0, sizeof(overlay->shown_view));
    D3DSurface_GetDesc(overlay->shown_buffer, &description);
    XGSetTextureHeader(description.Width, description.Height, 1,
                       description.Format, &overlay->shown_view,
                       overlay->shown_buffer->Data,
                       description.Width * SCREEN_TARGET_PIXEL_BYTES);
    overlay->shown_texture = &overlay->shown_view;
    overlay->shown_view.Size = SCREEN_TARGET_SIZE;
    memset(&overlay->drawn_view, 0, sizeof(overlay->drawn_view));
    D3DSurface_GetDesc(overlay->drawn_buffer, &description);
    XGSetTextureHeader(description.Width, description.Height, 1,
                       description.Format, &overlay->drawn_view,
                       overlay->drawn_buffer->Data,
                       description.Width * SCREEN_TARGET_PIXEL_BYTES);
    overlay->unk_74 = 0.1F;
    overlay->drawn_view.Size = SCREEN_TARGET_SIZE;
    overlay->drawn_texture = &overlay->drawn_view;
    overlay->curve = EASE_LINE;
    overlay->frames = OVERLAY_FRAMES_DEFAULT;
    overlay->zoom_point_x = OVERLAY_POINT_DEFAULT;
    overlay->zoom_point_y = OVERLAY_POINT_DEFAULT;
    overlay->alpha = SCREEN_OVERLAY_START_ALPHA;
    overlay->fade_delay = OVERLAY_DELAY_DEFAULT;
    overlay->zoom_x = 1.0F;
    overlay->zoom_y = 1.0F;
    overlay->shift_angle = 0.0F;
    overlay->shift_distance = 1.0F;
    overlay->ease.frame = 0;
    overlay->ease.curve = EASE_NONE;
    overlay->ease.range[0] = 0.0F;
    overlay->ease.range[1] = 1.0F;
    // @hack redundant: a barrier and a separate pointer for ease.last_frame.
    // writing the stores directly in this order needs neither
    _WriteBarrier();
    int *frames = &overlay->ease.last_frame;
    *frames = 1;
    overlay->hold = 0;
    overlay->fade_delay_left = 0;
    overlay->started = 0;
    overlay->placed = 0;
    overlay->drawn_alpha = 0;
    overlay->phase = SCREEN_OVERLAY_OFF;
    overlay->captured = 0;
    overlay->drawn_zoom_x = 1.0F;
    overlay->drawn_zoom_y = 1.0F;
    overlay->decrement = OVERLAY_DECREMENT_DEFAULT;
    overlay->place_index = -1;
    overlay->blend = SCREEN_OVERLAY_BLEND_SOURCE_ALPHA;
}

void screen_overlay_draw(ScreenOverlay *overlay)
{
    // placing the quad steps the ease, so this takes the last draw's alpha
    unsigned int color = D3DCOLOR_ARGB(overlay->drawn_alpha, 0xff, 0xff, 0xff);
    screen_overlay_place();
    screen_overlay_buffer_draw(overlay, color);
    screen_overlay.captured = 0;
}

// step the ease, and place screen_quad
void screen_overlay_place(void)
{
    if (!(screen_flags & SCREEN_OVERLAID)) {
        return;
    }
    screen_overlay.place_index++;
    screen_overlay.placed = 1;
    float value;
    if (ease_step(&screen_overlay.ease, &value) &
        (EASE_STEP_BEFORE_LAST | EASE_STEP_LAST | EASE_STEP_PAST)) {
        screen_overlay_ease_apply(value);
    }
    switch (screen_overlay.placement) {
    case SCREEN_OVERLAY_PLACE_ZOOMED_CENTRE: {
        quad_width_set((float)present_parameters.BackBufferWidth);
        quad_height_set((float)present_parameters.BackBufferHeight);
        quad_depth_set();
        // a zoom of z shows the middle 1 / z of the picture
        screen_quad[0].u = (screen_overlay.drawn_zoom_x - 1.0F) /
                           screen_overlay.drawn_zoom_x * 0.5F;
        screen_quad[0].v = (screen_overlay.drawn_zoom_y - 1.0F) /
                           screen_overlay.drawn_zoom_y * 0.5F;
        const float &zoom_x = screen_overlay.drawn_zoom_x;
        const float &zoom_y = screen_overlay.drawn_zoom_y;
        screen_quad[1].u = 1.0F - (zoom_x - 1.0F) / zoom_x * 0.5F;
        screen_quad[1].v = screen_quad[0].v;
        screen_quad[2].u = screen_quad[0].u;
        screen_quad[3].u = screen_quad[1].u;
        screen_quad[2].v = 1.0F - (zoom_y - 1.0F) / zoom_y * 0.5F;
        screen_quad[3].v = screen_quad[2].v;
        break;
    }
    case SCREEN_OVERLAY_PLACE_SHIFTED: {
        float width = (float)present_parameters.BackBufferWidth;
        ScreenOverlay *overlay = &screen_overlay;
        screen_quad[0].x =
            cos(screen_overlay.shift_angle) * screen_overlay.shift_distance -
            0.5F;
        screen_quad[2].x = screen_quad[0].x;
        screen_quad[1].x = screen_quad[0].x + width;
        screen_quad[3].x = screen_quad[0].x + width;
        // y runs down the screen, so the angle's sine is negated
        screen_quad[0].y =
            -(sin(overlay->shift_angle) * overlay->shift_distance) - 0.5F;
        screen_quad[1].y = screen_quad[0].y;
        screen_quad[2].y =
            screen_quad[0].y + (float)present_parameters.BackBufferHeight;
        screen_quad[3].y =
            screen_quad[0].y + (float)present_parameters.BackBufferHeight;
        quad_depth_set();
        quad_uv_set(1.0F, 1.0F);
        break;
    }
    case SCREEN_OVERLAY_PLACE_ZOOMED_POINT: {
        float u = screen_overlay.zoom_point_x /
                  (float)present_parameters.BackBufferWidth;
        float v = screen_overlay.zoom_point_y /
                  (float)present_parameters.BackBufferHeight;
        if (screen_overlay.drawn_zoom_x == 0.0F ||
            screen_overlay.drawn_zoom_y == 0.0F) {
            screen_overlay.drawn_zoom_x = 1.0F;
            screen_overlay.drawn_zoom_y = 1.0F;
        }
        float width = (float)present_parameters.BackBufferWidth;
        screen_quad[0].x = -0.5F;
        screen_quad[1].x = width - 0.5F;
        screen_quad[2].x = -0.5F;
        screen_quad[3].x = width - 0.5F;
        screen_quad[0].y = -0.5F;
        screen_quad[1].y = -0.5F;
        screen_quad[2].y = (float)present_parameters.BackBufferHeight - 0.5F;
        screen_quad[3].y = (float)present_parameters.BackBufferHeight - 0.5F;
        quad_depth_set();
        // the zoom keeps the pixel at (u, v) fixed on the screen
        const float &zoom_x = screen_overlay.drawn_zoom_x;
        const float &zoom_y = screen_overlay.drawn_zoom_y;
        screen_quad[0].u = (zoom_x - 1.0F) / zoom_x * u;
        screen_quad[0].v = (zoom_y - 1.0F) / zoom_y * v;
        screen_quad[1].u = 1.0F - (1.0F - u) / screen_overlay.drawn_zoom_x *
                                      (screen_overlay.drawn_zoom_x - 1.0F);
        screen_quad[1].v = screen_quad[0].v;
        screen_quad[2].u = screen_quad[0].u;
        screen_quad[2].v = 1.0F - (1.0F - v) / screen_overlay.drawn_zoom_y *
                                      (screen_overlay.drawn_zoom_y - 1.0F);
        screen_quad[3].u = screen_quad[1].u;
        screen_quad[3].v = screen_quad[2].v;
        break;
    }
    }
}
