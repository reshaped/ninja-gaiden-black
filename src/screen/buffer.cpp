#include <d3d8.h>
#include <d3d8types.h>
#include "math/float_word.h"
#include "render/color.h"
#include "render/draw_queue.h"
#include "render/state_cache.h"
#include "screen/buffer.h"
#include "screen/dissolve.h"
#include "screen/overlay.h"
#include "screen/screen.h"
#include "screen/buffer/values.inc"

// the sides of screen buffers 0 and 1
#define BUFFER_LARGE_SIDE 512
#define BUFFER_SMALL_SIDE 256

void screen_capture_draw(void);
void screen_overlay_capture_draw(void);
void screen_small_capture_draw(void);

// nonzero selects BLEND_MODE_ALPHA factors in screen_target_begin. never set
int screen_target_blend = SCREEN_TARGET_BLEND_INITIAL;

// the frame's, which each capture sets back
D3DSurface *screen_render_target;
D3DSurface *screen_depth_buffer;

ScreenBuffer screen_buffers[SCREEN_BUFFERS];

// clear the target and set up capture states
//
// @bug memory: when surface allocation fails, the null target leaves the
// previous target active for both the clear and the draw
void screen_target_begin(D3DSurface *target, D3DSurface *depth,
                         unsigned int color)
{
    D3DDevice_SetRenderTarget(target, depth);
    D3DDevice_Clear(0, 0, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL,
                    color, 1.0F, 0);
    render_state_set_cached_inline(D3DRS_DITHERENABLE, 1);
    render_state_set_cached_inline(D3DRS_ZENABLE, D3DZB_FALSE);
    render_state_set_cached_inline(D3DRS_ZWRITEENABLE, 0);
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 0);
    render_state_set_cached_inline(D3DRS_FOGENABLE, 0);
    render_state_set_cached_inline(D3DRS_STENCILENABLE, 0);
    render_state_set_cached_inline(D3DRS_STENCILREF, 0);
    render_state_set_cached_inline(D3DRS_ALPHATESTENABLE, 0);
    if (screen_target_blend) {
        render_state_set_cached_inline(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
        render_state_set_cached_inline(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    }
}

// @bug memory: a texture the heap has no room for is null, and the captures
// read through it
void screen_buffers_create(void)
{
    unsigned int widths[SCREEN_BUFFERS] = {BUFFER_LARGE_SIDE,
                                           BUFFER_SMALL_SIDE};
    unsigned int heights[SCREEN_BUFFERS] = {BUFFER_LARGE_SIDE,
                                            BUFFER_SMALL_SIDE};
    for (int i = 0; i < SCREEN_BUFFERS; i++) {
        screen_buffers[i].texture =
            texture_create(widths[i], heights[i], D3DFMT_A8R8G8B8);
    }
    screen_render_target = D3DDevice_GetRenderTarget();
    screen_depth_buffer = D3DDevice_GetDepthStencilSurface();
}

#define CLEAR_ORDER 127 // in DRAW_MIDDLE. the rest are in DRAW_LAST
#define CAPTURE_ORDER 295
#define OVERLAY_CAPTURE_ORDER 315 // after the overlay's own draw

void screen_captures_queue(void)
{
    if (steps_left().count) {
        return;
    }
    DrawItem item;
    if (screen_flags & SCREEN_CAPTURED) {
        if (!screen_clear_pending) {
            return;
        }
        item.argument = 0;
        item.function = DRAW_CALLBACK(screen_capture_draw);
        item.key.order = CLEAR_ORDER;
        draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_MIDDLE);
        return;
    }
    if (screen_flags & SCREEN_OVERLAID) {
        item.argument = 0;
        item.function = DRAW_CALLBACK(screen_overlay_capture_draw);
        item.key.order = OVERLAY_CAPTURE_ORDER;
        draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_LAST);
    } else if (screen_flags) {
        item.argument = 0;
        item.function = DRAW_CALLBACK(screen_capture_draw);
        item.key.order = CAPTURE_ORDER;
        draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_LAST);
    }
    item.argument = 0;
    item.function = DRAW_CALLBACK(screen_small_capture_draw);
    item.key.order = SCREEN_BUFFER_1_ORDER;
    draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_MIDDLE);
}

// a pending clear goes first, and a capture then waits for the next frame
void screen_capture_draw(void)
{
    if (screen_clear_pending) {
        // @bug memory: the surface is never released, and holds the texture
        D3DSurface *surface =
            D3DTexture_GetSurfaceLevel2_inline(screen_buffers[0].texture, 0);
        // @hack spelling: color_pack can replace the casts on each channel
        unsigned int color =
            ((unsigned char)FLOAT_WORD(screen_clear_color.c[3]) << 24) |
            ((unsigned char)FLOAT_WORD(screen_clear_color.c[0]) << 16) |
            ((unsigned char)FLOAT_WORD(screen_clear_color.c[1]) << 8) |
            (unsigned char)FLOAT_WORD(screen_clear_color.c[2]);
        screen_target_begin(surface, 0, color);
        D3DDevice_SetRenderTarget(screen_render_target, screen_depth_buffer);
        screen_clear_pending = 0;
    } else if (screen_flags & SCREEN_DISSOLVING) {
        if (screen_dissolve.capture) {
            D3DSurface *surface = D3DTexture_GetSurfaceLevel2_inline(
                screen_buffers[0].texture, 0);
            screen_target_begin(surface, 0, 0);
            if (surface) {
                D3DResource_Release(surface);
            }
            screen_overlay_shown_frame_draw(&screen_overlay, OPAQUE_WHITE,
                                            BUFFER_LARGE_SIDE,
                                            BUFFER_LARGE_SIDE);
            D3DDevice_SetRenderTarget(screen_render_target,
                                      screen_depth_buffer);
            screen_dissolve.capture = 0;
        }
    } else if (screen_flags & SCREEN_FILLED) {
        if (screen_dissolve.capture) {
            D3DSurface *surface = D3DTexture_GetSurfaceLevel2_inline(
                screen_buffers[0].texture, 0);
            screen_target_begin(surface, 0, 0);
            if (surface) {
                D3DResource_Release(surface);
            }
            screen_overlay_shown_frame_draw(&screen_overlay, OPAQUE_WHITE,
                                            BUFFER_LARGE_SIDE,
                                            BUFFER_LARGE_SIDE);
            D3DDevice_SetRenderTarget(screen_render_target,
                                      screen_depth_buffer);
            screen_dissolve.capture = 0;
        }
    } else if (screen_flags & SCREEN_CAPTURING_SMALL) {
        D3DSurface *surface =
            D3DTexture_GetSurfaceLevel2_inline(screen_buffers[0].texture, 0);
        screen_target_begin(surface, 0, 0);
        if (surface) {
            D3DResource_Release(surface);
        }
        screen_overlay_drawn_frame_draw(&screen_overlay, OPAQUE_WHITE,
                                        BUFFER_SMALL_SIDE, BUFFER_SMALL_SIDE);
        D3DDevice_SetRenderTarget(screen_render_target, screen_depth_buffer);
    }
}

// the overlay is already in the frame this captures, which gives the trail
void screen_overlay_capture_draw(void)
{
    D3DSurface *surface =
        D3DTexture_GetSurfaceLevel2_inline(screen_buffers[0].texture, 0);
    screen_target_begin(surface, 0, 0);
    if (surface) {
        D3DResource_Release(surface);
    }
    screen_overlay_drawn_frame_draw(&screen_overlay, OPAQUE_WHITE,
                                    BUFFER_LARGE_SIDE, BUFFER_LARGE_SIDE);
    screen_overlay.captured = 1;
    D3DDevice_SetRenderTarget(screen_render_target, screen_depth_buffer);
}

void screen_small_capture_draw(void)
{
    D3DSurface *surface =
        D3DTexture_GetSurfaceLevel2_inline(screen_buffers[1].texture, 0);
    screen_target_begin(surface, 0, 0);
    if (surface) {
        D3DResource_Release(surface);
    }
    screen_overlay_drawn_frame_draw(&screen_overlay, OPAQUE_WHITE,
                                    BUFFER_SMALL_SIDE, BUFFER_SMALL_SIDE);
    D3DDevice_SetRenderTarget(screen_render_target, screen_depth_buffer);
}
