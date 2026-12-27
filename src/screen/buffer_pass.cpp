// draw DRAW_GROUP_BUFFER over the frame captured in screen buffer 1

#include <d3d8.h>
#include <d3d8types.h>
#include "render/draw_queue.h"
#include "render/state_cache.h"
#include "screen/buffer.h"

#define BUFFER_PASS_ORDER (SCREEN_BUFFER_1_ORDER + 1)

void buffer_pass_draw(int argument);

// the frame's, with a reference to each, while the pass draws
D3DSurface *buffer_pass_saved_depth;
D3DSurface *buffer_pass_saved_target;

int buffer_pass_on;

void buffer_pass_queue(void)
{
    if (steps_left().count) {
        return;
    }
    DrawItem item;
    item.argument = 0;
    item.function = DRAW_CALLBACK(buffer_pass_draw);
    item.key.order = BUFFER_PASS_ORDER;
    draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_MIDDLE);
}

// draw into screen buffer 1 with no depth buffer, blending on
void buffer_pass_begin(void)
{
    D3DSurface *surface =
        D3DTexture_GetSurfaceLevel2_inline(screen_buffers[1].texture, 0);
    // @hack redundant: the depth test turned on, which is turned off below
    // before anything draws
    render_state_set_cached_inline(D3DRS_ZENABLE, D3DZB_TRUE);
    buffer_pass_saved_target = D3DDevice_GetRenderTarget();
    buffer_pass_saved_depth = D3DDevice_GetDepthStencilSurface();
    // @bug memory: when surface allocation fails, the null target leaves the
    // frame's active, and the pass draws over the frame
    D3DDevice_SetRenderTarget(surface, 0);
    if (surface) {
        D3DResource_Release(surface);
    }
    render_state_set_cached_inline(D3DRS_DITHERENABLE, 1);
    render_state_set_cached_inline(D3DRS_ZENABLE, D3DZB_FALSE);
    render_state_set_cached_inline(D3DRS_ZWRITEENABLE, 0);
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 1);
    render_state_set_cached_inline(D3DRS_FOGENABLE, 0);
    render_state_set_cached_inline(D3DRS_STENCILENABLE, 0);
    render_state_set_cached_inline(D3DRS_STENCILREF, 0);
    render_state_set_cached_inline(D3DRS_ALPHATESTENABLE, 0);
}

void buffer_pass_end(void)
{
    D3DDevice_SetRenderTarget(buffer_pass_saved_target,
                              buffer_pass_saved_depth);
    if (buffer_pass_saved_target) {
        D3DResource_Release(buffer_pass_saved_target);
        buffer_pass_saved_target = 0;
    }
    if (buffer_pass_saved_depth) {
        D3DResource_Release(buffer_pass_saved_depth);
        buffer_pass_saved_depth = 0;
    }
}

void buffer_pass_draw(int argument)
{
    if (buffer_pass_on == 1) {
        buffer_pass_begin();
        draw_queue_run(DRAW_GROUP_BUFFER);
        buffer_pass_end();
    }
}
