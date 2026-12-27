// a dock's pass, which lays each frame's screen over the next while the camera
// is under water

#include <d3d8.h>
#include <d3d8types.h>
#include <string.h>
#include <xgraphics.h>
#include "camera/water.h"
#include "game/play.h"
#include "lighting/fog.h"
#include "map/request.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "render/color.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "render/state_cache.h"
#include "render/vertex.h"
#include "screen/grid.h"
#include "screen/screen.h"
#include "stage/dock.h"

struct ScrollVertex {
    ScreenPosition position;
    float scrolled_u;
    float scrolled_v;
    float texture_u;
    float texture_v;
};

void dock_pass_draw(Dock *dock);
int dock_pass_texture_clear(DockPass *pass);
int dock_pass_scroll_draw(DockPass *pass);
int dock_pass_texture_copy(DockPass *pass);

static inline bool puzzle_is_running(void)
{
    for (unsigned int i = 0; i < PUZZLES; i++) {
        if (puzzle_results[i] == PUZZLE_RUNNING) {
            return true;
        }
    }
    return false;
}

// a header over the render target's pixels, which only the copy draws from
D3DTexture dock_target_texture;

DrawItem dock_draw_item;

int dock_draw_again = 0;

void dock_pass_set(Stage *stage, D3DTexture *scrolled, D3DTexture *texture)
{
    dock_pass_set_inline(stage, scrolled, texture);
}

void dock_pass_clear(Dock *dock)
{
    if (dock->pass.on == 1 && dock->grid_started == 1) {
        screen_grid_stop();
    }
    dock->pass.on = 0;
    dock->pass.frames = 0;
    dock->pass.scrolled = 0;
    dock->pass.texture = 0;
    dock->grid_started = 0;
}

void dock_pass_step(Dock *dock)
{
    if (steps_left().count) {
        return;
    }
    if (!dock->pass.on) {
        return;
    }
    // @hack spelling: a queued flag, rather than a return after the queueing
    bool queued = false;
    switch (camera_water_state()) {
    case CAMERA_WATER_ENTERED:
        screen_grid_underwater = 2; // any value but 0 does the same
        screen_grid_start();
        dock->grid_started = 1;
        // fall through
    case CAMERA_WATER_STAYED_UNDER:
        dock_draw_item.argument = (DrawArgument)dock;
        dock_draw_item.function = DRAW_CALLBACK(dock_pass_draw);
        draw_queue_add(DRAW_GROUP_FRAME, &dock_draw_item, DRAW_LAST);
        queued = true;
        break;
    case CAMERA_WATER_LEFT:
        screen_grid_stop();
        // fall through
    case CAMERA_WATER_STAYED_ABOVE:
        dock->grid_started = 0;
        break;
    }
    if (!queued && dock_draw_again) {
        dock_draw_item.argument = (DrawArgument)dock;
        dock_draw_item.function = DRAW_CALLBACK(dock_pass_draw);
        draw_queue_add(DRAW_GROUP_FRAME, &dock_draw_item, DRAW_LAST);
        dock_draw_again = 0;
    }
}

void dock_pass_draw(Dock *dock)
{
    if (dock->pass.frames) {
        if (camera_water_state() == CAMERA_WATER_ENTERED) {
            dock_pass_texture_clear(&dock->pass);
        }
        dock_pass_scroll_draw(&dock->pass);
    }
    if (world_paused && !puzzle_is_running()) {
        return;
    }
    dock_pass_texture_copy(&dock->pass);
    dock->pass.frames++;
}

// clear to the underwater fog color if available, otherwise use clear_color
int dock_pass_texture_clear(DockPass *pass)
{
    D3DTexture *texture = pass->texture;
    render_states_default();
    D3DSurface *target = D3DDevice_GetRenderTarget();
    D3DSurface *depth = D3DDevice_GetDepthStencilSurface();
    D3DSURFACE_DESC description;
    D3DSurface_GetDesc(target, &description);
    memset(&dock_target_texture, 0, sizeof(dock_target_texture));
    XGSetTextureHeader(description.Width, description.Height, 1,
                       description.Format, &dock_target_texture, target->Data,
                       description.Width * SCREEN_TARGET_PIXEL_BYTES);
    dock_target_texture.Size = SCREEN_TARGET_SIZE;
    // @bug memory: if the heap is full, D3DSurface_GetDesc receives a null
    // surface
    D3DSurface *surface = D3DTexture_GetSurfaceLevel2_inline(texture, 0);
    D3DDevice_SetRenderTarget(surface, 0);
    // @hack redundant: the surface's description, which nothing reads
    D3DSurface_GetDesc(surface, &description);
    unsigned int clear;
    // @bug logic: fog is always null. this runs as the camera goes under water,
    // and camera_water_fog gives WATER_FOG_UNDER only above it
    Fog *fog = camera_water_fog(WATER_FOG_UNDER);
    if (fog) {
        clear = color_pack(fog->color);
    } else {
        // @hack type: a Vector holds this colour, rather than a FloatColor
        Vector color;
        color.z = (float)(clear_color & 0xff);
        color.y = (float)((clear_color >> 8) & 0xff);
        color.x = (float)((clear_color >> 16) & 0xff);
        color.w = (float)(clear_color >> 24);
        clear = color_pack(&color.x);
    }
    D3DDevice_Clear(0, 0, D3DCLEAR_TARGET, clear, 1.0F, 0);
    D3DDevice_SetRenderTarget(target, depth);
    D3DResource_Release(surface);
    D3DResource_Release(target);
    D3DResource_Release(depth);
    return 0;
}

// lay the pass's texture over the screen, at the scrolled texture's alpha
int dock_pass_scroll_draw(DockPass *pass)
{
    D3DTexture *scrolled = pass->scrolled;
    D3DTexture *texture = pass->texture;
    render_states_default();
    D3DSurface *target = D3DDevice_GetRenderTarget();
    D3DSURFACE_DESC description;
    D3DSurface_GetDesc(target, &description);
    D3DResource_Release(target);
    float u = (float)pass->frames * pass->scroll_u;
    float v = (float)pass->frames * pass->scroll_v;
    ScrollVertex quad[4];
    quad[0].position = ScreenPosition(-0.5F, -0.5F, 1.0F, 1.0F);
    quad[1].position =
        ScreenPosition((float)description.Width - 0.5F, -0.5F, 1.0F, 1.0F);
    quad[2].position =
        ScreenPosition(-0.5F, (float)description.Height - 0.5F, 1.0F, 1.0F);
    quad[3].position =
        ScreenPosition((float)description.Width - 0.5F,
                       (float)description.Height - 0.5F, 1.0F, 1.0F);
    quad[0].scrolled_u = u;
    quad[0].scrolled_v = v;
    quad[1].scrolled_u = u + 1.0F;
    quad[1].scrolled_v = v;
    quad[2].scrolled_u = u;
    quad[2].scrolled_v = v + 1.0F;
    quad[3].scrolled_u = u + 1.0F;
    quad[3].scrolled_v = v + 1.0F;
    quad[0].texture_u = 0.0F;
    quad[0].texture_v = 0.0F;
    quad[1].texture_u = 1.0F;
    quad[1].texture_v = 0.0F;
    quad[2].texture_u = 0.0F;
    quad[2].texture_v = 1.0F;
    quad[3].texture_u = 1.0F;
    quad[3].texture_v = 1.0F;
    world_set_cached(&matrix_base);
    // stage 0 gives the alpha, and stage 1 the colour
    texture_set_cached(0, scrolled);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLORARG2, D3DTA_TEXTURE);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached_inline(0, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
    texture_stage_state_set_cached_inline(0, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
    texture_stage_state_set_cached_inline(0, D3DTSS_MAXMIPLEVEL, 0);
    texture_stage_state_set_cached_inline(0, D3DTSS_MIPFILTER, D3DTEXF_NONE);
    texture_stage_state_set_cached_inline(0, D3DTSS_TEXTURETRANSFORMFLAGS,
                                          D3DTTFF_DISABLE);
    texture_stage_state_set_cached_inline(0, D3DTSS_TEXCOORDINDEX, 0);
    texture_set_cached(1, texture);
    texture_stage_state_set_cached_inline(1, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached_inline(1, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached_inline(1, D3DTSS_COLORARG2, D3DTA_CURRENT);
    texture_stage_state_set_cached_inline(1, D3DTSS_ALPHAOP, D3DTOP_SELECTARG2);
    texture_stage_state_set_cached_inline(1, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached_inline(1, D3DTSS_ALPHAARG2, D3DTA_CURRENT);
    texture_stage_state_set_cached_inline(1, D3DTSS_ADDRESSU,
                                          D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached_inline(1, D3DTSS_ADDRESSV,
                                          D3DTADDRESS_CLAMP);
    texture_stage_state_set_cached_inline(1, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
    texture_stage_state_set_cached_inline(1, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
    texture_stage_state_set_cached_inline(1, D3DTSS_MAXMIPLEVEL, 0);
    texture_stage_state_set_cached_inline(1, D3DTSS_MIPFILTER, D3DTEXF_NONE);
    texture_stage_state_set_cached_inline(1, D3DTSS_TEXTURETRANSFORMFLAGS,
                                          D3DTTFF_DISABLE);
    texture_stage_state_set_cached_inline(1, D3DTSS_TEXCOORDINDEX, 1);
    for (int stage = 2; stage < D3DTSS_MAXSTAGES; stage++) {
        texture_set_cached(stage, 0);
        texture_stage_state_set_cached_inline(stage, D3DTSS_COLOROP,
                                              D3DTOP_DISABLE);
        texture_stage_state_set_cached_inline(stage, D3DTSS_ALPHAOP,
                                              D3DTOP_DISABLE);
        texture_stage_state_set_cached_inline(stage, D3DTSS_MIPMAPLODBIAS, 0);
    }
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 1);
    render_state_set_cached_inline(D3DRS_BLENDOP, D3DBLENDOP_ADD);
    render_state_set_cached_inline(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    render_state_set_cached_inline(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    render_state_set_cached_inline(D3DRS_ZENABLE, D3DZB_FALSE);
    render_state_set_cached(D3DRS_ALPHATESTENABLE, 0);
    render_state_set_cached(D3DRS_LIGHTING, 0);
    render_state_set_cached(D3DRS_FOGENABLE, 0);
    render_state_set_cached_inline(D3DRS_STENCILENABLE, 0);
    render_state_set_cached(D3DRS_FILLMODE, D3DFILL_SOLID);
    // @bug memory: the vertex format requests three texture coordinate pairs
    // but ScrollVertex has two. the last vertex reads past quad. no texture
    // stage uses that third pair
    vertex_shader_set_cached_inline(D3DFVF_XYZRHW | D3DFVF_TEX3);
    pixel_shader_set_cached(0);
    D3DDevice_DrawVerticesUP(D3DPT_QUADSTRIP, 4, quad, sizeof(ScrollVertex));
    return 0;
}

#define COPY_INSET 5.0F // the pixels left out at each side of the screen

// copy the screen into the pass's texture
int dock_pass_texture_copy(DockPass *pass)
{
    D3DTexture *texture = pass->texture;
    render_states_default();
    D3DSurface *target = D3DDevice_GetRenderTarget();
    D3DSurface *depth = D3DDevice_GetDepthStencilSurface();
    D3DSURFACE_DESC target_description;
    D3DSurface_GetDesc(target, &target_description);
    memset(&dock_target_texture, 0, sizeof(dock_target_texture));
    XGSetTextureHeader(target_description.Width, target_description.Height, 1,
                       target_description.Format, &dock_target_texture,
                       target->Data,
                       target_description.Width * SCREEN_TARGET_PIXEL_BYTES);
    dock_target_texture.Size = SCREEN_TARGET_SIZE;
    // @bug memory: if the heap is full, D3DSurface_GetDesc receives a null
    // surface
    D3DSurface *surface = D3DTexture_GetSurfaceLevel2_inline(texture, 0);
    D3DDevice_SetRenderTarget(surface, 0);
    D3DSURFACE_DESC description;
    D3DSurface_GetDesc(surface, &description);
    ScreenVertex quad[4];
    quad[0].position = ScreenPosition(-0.5F, -0.5F, 1.0F, 1.0F);
    quad[0].u = COPY_INSET;
    quad[0].v = COPY_INSET;
    quad[1].position =
        ScreenPosition((float)description.Width - 0.5F, -0.5F, 1.0F, 1.0F);
    quad[1].u = (float)target_description.Width - COPY_INSET;
    quad[1].v = COPY_INSET;
    quad[2].position =
        ScreenPosition(-0.5F, (float)description.Height - 0.5F, 1.0F, 1.0F);
    quad[2].u = COPY_INSET;
    quad[2].v = (float)target_description.Height - COPY_INSET;
    quad[3].position =
        ScreenPosition((float)description.Width - 0.5F,
                       (float)description.Height - 0.5F, 1.0F, 1.0F);
    quad[3].u = (float)target_description.Width - COPY_INSET;
    quad[3].v = (float)target_description.Height - COPY_INSET;
    world_set_cached(&matrix_base);
    texture_set_cached(0, &dock_target_texture);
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
    D3DDevice_SetRenderTarget(target, depth);
    D3DResource_Release(surface);
    D3DResource_Release(target);
    D3DResource_Release(depth);
    return 0;
}
