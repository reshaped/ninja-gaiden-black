#include <d3d8.h>
#include <d3d8types.h>
#include "render/color.h"
#include "render/draw_queue.h"
#include "render/quad.h"
#include "render/state_cache.h"
#include "render/vertex.h"
#include "screen/buffer.h"
#include "screen/dissolve.h"
#include "screen/overlay.h"
#include "screen/screen.h"
#include "screen/quad/values.inc"

// unused stage 0 settings for SCREEN_QUAD_REPLACING
#define REPLACING_STAGE_STATES 2

int screen_quad_replacing_stage_states[REPLACING_STAGE_STATES] = {
#include "screen/quad/screen_quad_replacing_stage_states.inc"
};

unsigned int screen_quad_replacing_stage_values[REPLACING_STAGE_STATES] = {
#include "screen/quad/screen_quad_replacing_stage_values.inc"
};

// SCREEN_QUAD_REPLACING keeps D3DRS_PSRGBINPUTS0 here, and nothing reads it
unsigned int screen_quad_replacing_saved_state =
    SCREEN_QUAD_REPLACING_SAVED_STATE_INITIAL;

// screen_fill_queue's one draw
QuadHeader screen_rect_header;
QuadDraw screen_rect_draw;

unsigned char screen_clear_pending;
FloatColor screen_clear_color;

void screen_states_untextured_set(void)
{
    vertex_shader_set_cached_inline(D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
    render_state_set_cached_inline(D3DRS_CULLMODE, D3DCULL_NONE);
    render_state_set_cached_inline(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    render_state_set_cached_inline(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 1);
    render_state_set_cached_inline(D3DRS_FOGENABLE, 0);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
    texture_set_cached(0, 0);
    texture_set_cached(1, 0);
}

void screen_states_textured_set(void)
{
    vertex_shader_set_cached_inline(D3DFVF_XYZRHW | D3DFVF_DIFFUSE |
                                    D3DFVF_TEX1);
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 1);
    render_state_set_cached_inline(D3DRS_CULLMODE, D3DCULL_NONE);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
}

void screen_quad_draw(D3DTexture *texture, const QuadVertex *corners)
{
    screen_states_textured_set();
    render_state_set_cached_inline(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    render_state_set_cached_inline(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    // @hack redundant: screen_states_textured_set has turned blending on
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 1);
    texture_set_cached(0, texture);
    texture_set_cached(1, 0);
    D3DDevice_DrawVerticesUP(D3DPT_TRIANGLESTRIP, 4, corners,
                             sizeof(QuadVertex));
}

int screen_quad_draw_blended(D3DTexture *texture, const QuadVertex *corners,
                             int blend, const unsigned int *factor)
{
    screen_states_textured_set();
    texture_stage_state_set_cached_inline(0, D3DTSS_COLOROP, D3DTOP_SELECTARG2);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLORARG2, D3DTA_TEXTURE);
    switch (blend) {
    case SCREEN_QUAD_REPLACING: {
        screen_quad_replacing_saved_state =
            state_cache.render_states[D3DRS_PSRGBINPUTS0];
        // @hack redundant: screen_states_textured_set has turned blending on
        render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 1);
        render_state_set_cached_inline(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
        render_state_set_cached_inline(D3DRS_DESTBLEND, D3DBLEND_ZERO);
        unsigned int saved[REPLACING_STAGE_STATES];
        for (int i = 0; i < REPLACING_STAGE_STATES; i++) {
            saved[i] = state_cache.texture_stage_states
                           [0][screen_quad_replacing_stage_states[i]];
        }
        texture_stage_state_set_cached(0, screen_quad_replacing_stage_states[0],
                                       screen_quad_replacing_stage_values[0]);
        texture_stage_state_set_cached(0, screen_quad_replacing_stage_states[1],
                                       screen_quad_replacing_stage_values[1]);
        texture_set_cached(0, texture);
        texture_set_cached(1, 0);
        D3DDevice_DrawVerticesUP(D3DPT_TRIANGLESTRIP, 4, corners,
                                 sizeof(QuadVertex));
        texture_stage_state_set_cached(0, screen_quad_replacing_stage_states[0],
                                       saved[0]);
        texture_stage_state_set_cached(0, screen_quad_replacing_stage_states[1],
                                       saved[1]);
        return 1;
    }
    case SCREEN_QUAD_FADED:
        render_state_set_cached_inline(D3DRS_BLENDCOLOR, *factor);
        render_state_set_cached_inline(D3DRS_SRCBLEND, D3DBLEND_CONSTANTALPHA);
        render_state_set_cached_inline(D3DRS_DESTBLEND,
                                       D3DBLEND_INVCONSTANTALPHA);
        texture_set_cached(0, texture);
        texture_set_cached(1, 0);
        D3DDevice_DrawVerticesUP(D3DPT_TRIANGLESTRIP, 4, corners,
                                 sizeof(QuadVertex));
        render_state_set_cached_inline(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
        render_state_set_cached_inline(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
        return 1;
    default:
        return 0;
    }
}

void screen_fill_begin(void)
{
    screen_overlay_reset();
    screen_dissolve.capture = 1;
    screen_flags |= SCREEN_FILLED;
}

void screen_fill_queue(int order, const float *rect, const float *color)
{
    QuadVertex *corners = screen_buffers[0].vertices;
    // @hack redundant: all four corners are made white first, though the top
    // two get their colour below
    corners[0].color = OPAQUE_WHITE;
    corners[1].color = OPAQUE_WHITE;
    corners[2].color = OPAQUE_WHITE;
    corners[3].color = OPAQUE_WHITE;
    // the corners lie half a pixel up and left, on the edges of the pixels
    float height = rect[3];
    float width = rect[2];
    float x = rect[0];
    float y = rect[1];
    x -= 0.5F;
    corners[0].x = x;
    corners[1].x = x + width;
    corners[2].x = x;
    corners[3].x = x + width;
    y -= 0.5F;
    corners[0].y = y;
    corners[1].y = y;
    corners[2].y = y + height;
    corners[3].y = y + height;
    corners[0].z = 0.0F;
    corners[1].z = 0.0F;
    corners[2].z = 0.0F;
    corners[3].z = 0.0F;
    corners[0].w = 1.0F;
    corners[1].w = 1.0F;
    corners[2].w = 1.0F;
    corners[3].w = 1.0F;
    // QUAD_BLEND_CONSTANT_ALPHA reads the top corners' colours alone
    unsigned int packed = color_pack(color);
    corners[0].color = packed;
    corners[1].color = packed;
    screen_rect_header.texture = screen_buffers[0].texture;
    screen_rect_header.unk_c = 0;
    screen_rect_header.palette = 0;
    screen_rect_header.blend = QUAD_BLEND_CONSTANT_ALPHA;
    screen_rect_draw.vertices = corners;
    screen_rect_draw.header = &screen_rect_header;
    DrawItem item;
    item.argument = (DrawArgument)&screen_rect_draw;
    item.function = DRAW_CALLBACK(quad_draw);
    item.key.order = order;
    draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_LAST);
}
