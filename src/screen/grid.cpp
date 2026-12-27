#include <d3d8.h>
#include <d3d8types.h>
#include <math.h>
#include <string.h>
#include <xgraphics.h>
#include "math/angle.h"
#include "math/float_quotient.h"
#include "math/matrix_stack.h"
#include "render/color.h"
#include "render/graphics.h"
#include "render/state_cache.h"
#include "render/vertex.h"
#include "screen/grid.h"
#include "screen/screen.h"

// the grid's corners. at rest the last column and the last row lie a pixel in
// from the screen's edge
#define GRID_COLUMNS 13
#define GRID_ROWS 9
#define GRID_SPACING 60 // in pixels

// in pixels from the screen's top left
struct GridCorner {
    unsigned short x;
    unsigned short y;
};

int screen_grid_frame_draw(D3DSurface *target);
void screen_grid_alias_set(void);
int screen_grid_corners_draw(void);
int screen_grid_fade_draw(void);
void screen_grid_wave(void);

// a linear texture over the render target
D3DTexture screen_grid_alias;

GridCorner screen_grid_corners[GRID_ROWS][GRID_COLUMNS];

void screen_grid_capture(void)
{
    screen_grid_alias_set();
    D3DSurface *target = D3DDevice_GetRenderTarget();
    D3DSurface *depth = D3DDevice_GetDepthStencilSurface();
    // @bug memory: a failed texture allocation in screen_buffers_create leaves
    // a null pointer. screen_grid_tick checks it only after this dereference
    //
    // @bug memory: surface allocation can also fail. the draw dereferences the
    // null surface
    D3DSurface *surface =
        D3DTexture_GetSurfaceLevel2(screen_grid_capture_texture, 0);
    D3DDevice_SetRenderTarget(surface, 0);
    screen_grid_frame_draw(surface);
    D3DResource_Release(surface);
    D3DDevice_SetRenderTarget(target, depth);
    D3DResource_Release(target);
    D3DResource_Release(depth);
}

// copy the frame over the whole of target. the corners of each quad here lie
// half a pixel up and left, on the edges of the target's pixels
int screen_grid_frame_draw(D3DSurface *target)
{
    render_states_default();
    D3DSURFACE_DESC target_description;
    D3DSurface_GetDesc(target, &target_description);
    D3DSURFACE_DESC alias_description;
    D3DTexture_GetLevelDesc(&screen_grid_alias, 0, &alias_description);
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
    texture_set_cached(0, &screen_grid_alias);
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

void screen_grid_alias_set(void)
{
    D3DSurface *target = D3DDevice_GetRenderTarget();
    D3DSURFACE_DESC description;
    D3DSurface_GetDesc(target, &description);
    memset(&screen_grid_alias, 0, sizeof(screen_grid_alias));
    XGSetTextureHeader(description.Width, description.Height, 1,
                       description.Format, &screen_grid_alias, target->Data,
                       description.Width * SCREEN_TARGET_PIXEL_BYTES);
    screen_grid_alias.Size = SCREEN_TARGET_SIZE;
    D3DResource_Release(target);
}

void screen_grid_draw(void)
{
    D3DSurface *target = D3DDevice_GetRenderTarget();
    D3DSurface *depth = D3DDevice_GetDepthStencilSurface();
    screen_grid_wave();
    screen_grid_corners_draw();
    if (!screen_grid_underwater) {
        screen_grid_fade_draw();
        // @bug memory: the draw dereferences a null surface if allocation fails
        D3DSurface *surface =
            D3DTexture_GetSurfaceLevel2_inline(screen_grid_feedback_texture, 0);
        D3DDevice_SetRenderTarget(surface, 0);
        screen_grid_frame_draw(surface);
        D3DResource_Release(surface);
    }
    D3DDevice_SetRenderTarget(target, depth);
    D3DResource_Release(target);
    D3DResource_Release(depth);
}

// draw screen_grid_capture_texture spread evenly over the grid's squares
int screen_grid_corners_draw(void)
{
    D3DTexture *texture = screen_grid_capture_texture;
    render_states_default();
    // @hack redundant: the target and its description, which nothing reads
    D3DSurface *target = D3DDevice_GetRenderTarget();
    D3DSURFACE_DESC target_description;
    D3DSurface_GetDesc(target, &target_description);
    D3DResource_Release(target);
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
    ScreenVertex quad[4];
    for (unsigned int row = 0; row < GRID_ROWS - 1; row++) {
        for (unsigned int column = 0; column < GRID_COLUMNS - 1; column++) {
            quad[0].u = FLOAT_QUOTIENT((float)column, (GRID_COLUMNS - 1));
            quad[0].v = (float)row / (GRID_ROWS - 1);
            quad[1].u = FLOAT_QUOTIENT((float)(column + 1), (GRID_COLUMNS - 1));
            quad[1].v = (float)row / (GRID_ROWS - 1);
            quad[2].u = FLOAT_QUOTIENT((float)column, (GRID_COLUMNS - 1));
            quad[2].v = (float)(row + 1) / (GRID_ROWS - 1);
            quad[3].u = FLOAT_QUOTIENT((float)(column + 1), (GRID_COLUMNS - 1));
            quad[3].v = (float)(row + 1) / (GRID_ROWS - 1);
            quad[0].position = ScreenPosition(
                (float)screen_grid_corners[row][column].x - 0.5F,
                (float)screen_grid_corners[row][column].y - 0.5F, 1.0F, 1.0F);
            quad[1].position = ScreenPosition(
                (float)screen_grid_corners[row][column + 1].x - 0.5F,
                (float)screen_grid_corners[row][column + 1].y - 0.5F, 1.0F,
                1.0F);
            quad[2].position = ScreenPosition(
                (float)screen_grid_corners[row + 1][column].x - 0.5F,
                (float)screen_grid_corners[row + 1][column].y - 0.5F, 1.0F,
                1.0F);
            quad[3].position = ScreenPosition(
                (float)screen_grid_corners[row + 1][column + 1].x - 0.5F,
                (float)screen_grid_corners[row + 1][column + 1].y - 0.5F, 1.0F,
                1.0F);
            D3DDevice_DrawVerticesUP(D3DPT_QUADSTRIP, 4, quad,
                                     sizeof(ScreenVertex));
        }
    }
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    return 0;
}

// the share of the feedback left out at each side, so it grows each time
#define GRID_FEEDBACK_INSET 0.01F
// feedback alpha follows time / GRID_FADE_ALPHA_STEPS until GRID_FADE_IN_STEPS,
// then holds. fade from white to black over GRID_DIM_STEPS starting at
// GRID_DIM_START
#define GRID_FADE_ALPHA_STEPS 100.0F
#define GRID_FADE_IN_STEPS 70.0F
#define GRID_FADE_ALPHA (GRID_FADE_IN_STEPS / GRID_FADE_ALPHA_STEPS)
#define GRID_DIM_START 110.0F
#define GRID_DIM_STEPS 90.0F

// draw screen_grid_feedback_texture over the screen
int screen_grid_fade_draw(void)
{
    D3DTexture *texture = screen_grid_feedback_texture;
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
    quad[0].u = GRID_FEEDBACK_INSET;
    quad[0].v = GRID_FEEDBACK_INSET;
    quad[1].u = 1.0F - GRID_FEEDBACK_INSET;
    quad[1].v = GRID_FEEDBACK_INSET;
    quad[2].u = GRID_FEEDBACK_INSET;
    quad[2].v = 1.0F - GRID_FEEDBACK_INSET;
    quad[3].u = 1.0F - GRID_FEEDBACK_INSET;
    quad[3].v = 1.0F - GRID_FEEDBACK_INSET;
    // @hack redundant: screen_grid_draw reaches this branch only with
    // screen_grid_underwater clear
    float color[4];
    if (!screen_grid_underwater && screen_grid_time < GRID_FADE_IN_STEPS) {
        color[0] = color[1] = color[2] = 1.0F;
        color[3] = FLOAT_QUOTIENT(screen_grid_time, GRID_FADE_ALPHA_STEPS);
    } else {
        float alpha;
        if (!screen_grid_underwater) {
            float level;
            if (screen_grid_time < GRID_DIM_START) {
                level = 1.0F;
            } else if (screen_grid_time < GRID_DIM_START + GRID_DIM_STEPS) {
                level =
                    1.0F - FLOAT_QUOTIENT((screen_grid_time - GRID_DIM_START),
                                          GRID_DIM_STEPS);
            } else {
                level = 0.0F;
            }
            color[0] = color[1] = color[2] = level;
            alpha = GRID_FADE_ALPHA;
        } else {
            color[0] = 1.0F;
            color[1] = 1.0F;
            color[2] = 1.0F;
            alpha = 1.0F;
        }
        color[3] = alpha;
    }
    unsigned int factor = color_pack_unit_up(color);
    render_state_set_cached_inline(D3DRS_TEXTUREFACTOR, factor);
    pixel_shader_set_cached(0);
    texture_set_cached(0, texture);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLORARG2, D3DTA_TFACTOR);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAARG1, D3DTA_TFACTOR);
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
    render_state_set_cached_inline(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    render_state_set_cached_inline(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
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

void screen_grid_reset(void)
{
    for (unsigned int row = 0; row < GRID_ROWS; row++) {
        for (unsigned int column = 0; column < GRID_COLUMNS; column++) {
            GridCorner *corner = &screen_grid_corners[row][column];
            corner->x = column * GRID_SPACING;
            corner->y = row * GRID_SPACING;
            if (column == GRID_COLUMNS - 1) {
                corner->x--;
            }
            if (row == GRID_ROWS - 1) {
                corner->y--;
            }
        }
    }
}

// the water's wave moves the corners up and down by a sine
#define WATER_WAVE_HEIGHT 2.2F // in pixels
#define WATER_WAVE_RATE (ANGLE_TURN / 64) // an angle a step
#define WATER_WAVE_COLUMN_PHASE ANGLE_QUARTER_TURN // added at each column
// the sway moves them across by a cosine and down by a sine
#define SWAY_HEIGHT 5.0F // in pixels
#define SWAY_GROWTH_STEPS 60.0F // until the height is whole
#define SWAY_RATE (ANGLE_TURN / 32) // an angle a step
#define SWAY_COLUMN_STEPS 8 // sine phase advance per column in steps

// the top and bottom edges stay fixed. sway also fixes the sides
void screen_grid_wave(void)
{
    if (screen_grid_underwater) {
        for (unsigned int row = 1; row < GRID_ROWS - 1; row++) {
            unsigned short row_y = row * GRID_SPACING;
            int angle = (int)screen_grid_time * WATER_WAVE_RATE;
            for (unsigned int column = 0; column < GRID_COLUMNS;
                 column++, angle += WATER_WAVE_COLUMN_PHASE) {
                screen_grid_corners[row][column].y =
                    row_y +
                    (int)(sin(angle_radians(angle)) * WATER_WAVE_HEIGHT);
            }
        }
    } else {
        float height =
            screen_grid_time < SWAY_GROWTH_STEPS
                ? screen_grid_time * (SWAY_HEIGHT / SWAY_GROWTH_STEPS)
                : SWAY_HEIGHT;
        int time = (int)screen_grid_time;
        for (unsigned int row = 1; row < GRID_ROWS - 1; row++) {
            for (unsigned int column = 1; column < GRID_COLUMNS - 1; column++) {
                GridCorner *corner = &screen_grid_corners[row][column];
                corner->x =
                    column * GRID_SPACING +
                    (int)(cos(angle_radians(time * SWAY_RATE)) * height);
                corner->y = row * GRID_SPACING +
                            (int)(sin(angle_radians(
                                      (time + column * SWAY_COLUMN_STEPS) *
                                      SWAY_RATE)) *
                                  height);
            }
        }
    }
}
