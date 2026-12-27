#include <d3d8.h>
#include <d3d8types.h>
#include <string.h>
#include <xgraphics.h>
#include "math/float_quotient.h"
#include "math/float_word.h"
#include "math/matrix_stack.h"
#include "render/color.h"
#include "render/graphics.h"
#include "render/state_cache.h"
#include "render/vertex.h"
#include "screen/buffer.h"
#include "screen/freeze.h"
#include "screen/screen.h"

void vertical_blank_wait_twice(void);
void screen_freeze_draw(void);
void screen_freeze_capture(void);

// a linear texture over the render target
D3DTexture screen_freeze_target_texture;

D3DTexture *screen_freeze_texture = 0; // screen buffer 0's

// the tint is white until FREEZE_TINT_START, and FREEZE_TINT_COLOR from there.
// its alpha then rises by FREEZE_TINT_ALPHA_STEP a step until FREEZE_TINT_END
#define FREEZE_TINT_START 3.0F
#define FREEZE_TINT_END 19.0F
#define FREEZE_TINT_COLOR 0xfff0a0
#define FREEZE_TINT_ALPHA_STEP (15 << 24)

void screen_freeze_advance(int capture, int steps_unqueued)
{
    screen_freeze_texture = screen_buffers[0].texture;
    screen_flags |= SCREEN_CAPTURED;
    vertical_blank_wait_twice();
    if (screen_freeze_time != 0.0F) {
        screen_freeze_draw();
    }
    if (capture) {
        screen_freeze_capture();
    }
    float steps = (float)steps_unqueued + 1.0F;
    screen_freeze_time += steps;
    screen_freeze_inset_u = screen_aspect();
    screen_freeze_inset_v = 1.0F;
    if (screen_freeze_time < FREEZE_TINT_START) {
        screen_freeze_tint = OPAQUE_WHITE;
    } else if (screen_freeze_time == FREEZE_TINT_START) {
        // @hack redundant: the next branch would produce the same initial tint
        screen_freeze_tint = FREEZE_TINT_COLOR;
    } else if (screen_freeze_time < FREEZE_TINT_END) {
        screen_freeze_tint =
            (unsigned int)FLOAT_WORD((screen_freeze_time - FREEZE_TINT_START)) *
                FREEZE_TINT_ALPHA_STEP +
            FREEZE_TINT_COLOR;
    }
}

void vertical_blank_wait_twice(void)
{
    D3DDevice_BlockUntilVerticalBlank();
    D3DDevice_BlockUntilVerticalBlank();
}

// the held frame is added until this time, and blended by alpha after
#define FREEZE_ADDED_STEPS 5.0F
// the black over it goes from clear here to opaque at SCREEN_FREEZE_STEPS
#define FREEZE_BLACK_START 60.0F
#define FREEZE_BLACK_STEPS (SCREEN_FREEZE_STEPS - FREEZE_BLACK_START)

// every quad over the screen here lies half a pixel up and left, on the edges
// of the target's pixels

void screen_freeze_draw(void)
{
    D3DTexture *texture = screen_freeze_texture;
    render_states_default();
    D3DSurface *target = D3DDevice_GetRenderTarget();
    D3DSURFACE_DESC description;
    D3DSurface_GetDesc(target, &description);
    D3DResource_Release(target);
    ScreenVertex quad[4];
    quad[0].position = ScreenPosition(-0.5F, -0.5F, 1.0F, 1.0F);
    quad[1].position =
        ScreenPosition((float)description.Width - 0.5F, -0.5F, 1.0F, 1.0F);
    quad[2].position =
        ScreenPosition(-0.5F, (float)description.Height - 0.5F, 1.0F, 1.0F);
    quad[3].position =
        ScreenPosition((float)description.Width - 0.5F,
                       (float)description.Height - 0.5F, 1.0F, 1.0F);
    quad[0].u = 0.0F;
    quad[0].v = 0.0F;
    quad[1].u = 1.0F;
    quad[1].v = 0.0F;
    quad[2].u = 0.0F;
    quad[2].v = 1.0F;
    quad[3].u = 1.0F;
    quad[3].v = 1.0F;
    render_state_set_cached_inline(D3DRS_TEXTUREFACTOR, screen_freeze_tint);
    world_set_cached(&matrix_base);
    texture_set_cached(0, texture);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLORARG2, D3DTA_TFACTOR);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAARG2, D3DTA_TFACTOR);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached_inline(0, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
    texture_stage_state_set_cached_inline(0, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
    texture_stage_state_set_cached_inline(0, D3DTSS_MAXMIPLEVEL, 0);
    texture_stage_state_set_cached_inline(0, D3DTSS_MIPFILTER, D3DTEXF_NONE);
    texture_stage_state_set_cached_inline(0, D3DTSS_TEXTURETRANSFORMFLAGS,
                                          D3DTTFF_DISABLE);
    texture_stage_state_set_cached_inline(0, D3DTSS_TEXCOORDINDEX, 0);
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
    if (screen_freeze_time < FREEZE_ADDED_STEPS) {
        render_state_set_cached_inline(D3DRS_SRCBLEND, D3DBLEND_ONE);
        render_state_set_cached_inline(D3DRS_DESTBLEND, D3DBLEND_ONE);
    } else {
        render_state_set_cached_inline(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
        render_state_set_cached_inline(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    }
    render_state_set_cached_inline(D3DRS_ZENABLE, D3DZB_FALSE);
    render_state_set_cached_inline(D3DRS_ALPHATESTENABLE, 0);
    render_state_set_cached(D3DRS_LIGHTING, 0);
    render_state_set_cached(D3DRS_FOGENABLE, 0);
    render_state_set_cached_inline(D3DRS_STENCILENABLE, 0);
    render_state_set_cached(D3DRS_FILLMODE, D3DFILL_SOLID);
    vertex_shader_set_cached_inline(D3DFVF_XYZRHW | D3DFVF_TEX1);
    pixel_shader_set_cached(0);
    D3DDevice_DrawVerticesUP(D3DPT_QUADSTRIP, 4, quad, sizeof(ScreenVertex));
    if (screen_freeze_time > FREEZE_BLACK_START) {
        ScreenColorVertex black[4];
        black[0].position = ScreenPosition(-0.5F, -0.5F, 1.0F, 1.0F);
        black[1].position =
            ScreenPosition((float)description.Width - 0.5F, -0.5F, 1.0F, 1.0F);
        black[2].position =
            ScreenPosition(-0.5F, (float)description.Height - 0.5F, 1.0F, 1.0F);
        black[3].position =
            ScreenPosition((float)description.Width - 0.5F,
                           (float)description.Height - 0.5F, 1.0F, 1.0F);
        // @bug arithmetic: the alpha has no ceiling. a frame of several steps
        // can take the time past SCREEN_FREEZE_STEPS by the last draw. at 181
        // the alpha is 257, which the shift cuts to 1, and the black is all but
        // clear
        unsigned int color =
            (unsigned int)FLOAT_WORD(
                (255.0F *
                 (FLOAT_QUOTIENT((screen_freeze_time - FREEZE_BLACK_START),
                                 FREEZE_BLACK_STEPS))))
            << 24;
        black[0].color = color;
        black[1].color = color;
        black[2].color = color;
        black[3].color = color;
        texture_set_cached(0, 0);
        vertex_shader_set_cached_inline(D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
        pixel_shader_set_cached(0);
        D3DDevice_DrawVerticesUP(D3DPT_QUADSTRIP, 4, black,
                                 sizeof(ScreenColorVertex));
    }
}

void screen_freeze_capture(void)
{
    D3DTexture *texture = screen_freeze_texture;
    render_states_default();
    D3DSurface *target = D3DDevice_GetRenderTarget();
    D3DSurface *depth = D3DDevice_GetDepthStencilSurface();
    D3DSURFACE_DESC target_description;
    D3DSurface_GetDesc(target, &target_description);
    memset(&screen_freeze_target_texture, 0,
           sizeof(screen_freeze_target_texture));
    XGSetTextureHeader(target_description.Width, target_description.Height, 1,
                       target_description.Format, &screen_freeze_target_texture,
                       target->Data,
                       target_description.Width * SCREEN_TARGET_PIXEL_BYTES);
    screen_freeze_target_texture.Size = SCREEN_TARGET_SIZE;
    // @bug memory: a failed allocation leaves a null surface for the
    // description lookup
    D3DSurface *surface = D3DTexture_GetSurfaceLevel2_inline(texture, 0);
    D3DDevice_SetRenderTarget(surface, 0);
    D3DSURFACE_DESC description;
    D3DSurface_GetDesc(surface, &description);
    ScreenVertex quad[4];
    // the target's texture is linear, so its coordinates count texels
    quad[0].position = ScreenPosition(-0.5F, -0.5F, 1.0F, 1.0F);
    quad[0].u = screen_freeze_inset_u;
    quad[0].v = screen_freeze_inset_v;
    quad[1].position =
        ScreenPosition((float)description.Width - 0.5F, -0.5F, 1.0F, 1.0F);
    quad[1].u = (float)target_description.Width - screen_freeze_inset_u;
    quad[1].v = screen_freeze_inset_v;
    quad[2].position =
        ScreenPosition(-0.5F, (float)description.Height - 0.5F, 1.0F, 1.0F);
    quad[2].u = screen_freeze_inset_u;
    quad[2].v = (float)target_description.Height - screen_freeze_inset_v;
    quad[3].position =
        ScreenPosition((float)description.Width - 0.5F,
                       (float)description.Height - 0.5F, 1.0F, 1.0F);
    quad[3].u = (float)target_description.Width - screen_freeze_inset_u;
    quad[3].v = (float)target_description.Height - screen_freeze_inset_v;
    world_set_cached(&matrix_base);
    texture_set_cached(0, &screen_freeze_target_texture);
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
    texture_stage_state_set_cached_inline(0, D3DTSS_TEXTURETRANSFORMFLAGS,
                                          D3DTTFF_DISABLE);
    texture_stage_state_set_cached_inline(0, D3DTSS_TEXCOORDINDEX, 0);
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
    render_state_set_cached(D3DRS_FOGENABLE, 0);
    render_state_set_cached_inline(D3DRS_STENCILENABLE, 0);
    render_state_set_cached(D3DRS_FILLMODE, D3DFILL_SOLID);
    vertex_shader_set_cached_inline(D3DFVF_XYZRHW | D3DFVF_TEX1);
    pixel_shader_set_cached(0);
    D3DDevice_DrawVerticesUP(D3DPT_QUADSTRIP, 4, quad, sizeof(ScreenVertex));
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    D3DDevice_SetRenderTarget(target, depth);
    D3DResource_Release(surface);
    D3DResource_Release(target);
    D3DResource_Release(depth);
}
