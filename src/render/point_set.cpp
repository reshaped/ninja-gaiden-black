#include <d3d8.h>
#include "math/float.h"
#include "math/matrix_stack.h"
#include "render/color.h"
#include "render/graphics.h"
#include "render/point_set.h"
#include "render/state_cache.h"

#define POINT_SET_POINT_VALUES 4 // floats to a point

int point_set_count;

int point_values_used;

float point_values[POINT_VALUES];

PointSet point_sets[POINT_SETS];

// leave at least one point unused. return null if the request would exhaust the
// pool
static inline PointSetPoint *point_values_take(int count)
{
    PointSetPoint *points;
    int used = point_values_used + count * POINT_SET_POINT_VALUES;
    if (used >= POINT_VALUES) {
        points = 0;
    } else {
        points = (PointSetPoint *)&point_values[point_values_used];
        point_values_used = used;
    }
    return points;
}

// check the same limit without consuming any points
static inline PointSetPoint *point_values_peek(int count)
{
    if (point_values_used + count * POINT_SET_POINT_VALUES >= POINT_VALUES) {
        return 0;
    }
    return (PointSetPoint *)&point_values[point_values_used];
}

PointSet *point_set_add(int count)
{
    if (point_set_count + 1 < POINT_SETS) {
        PointSet *set = &point_sets[point_set_count];
        set->points = point_values_take(count);
        if (set->points) {
            point_set_count++;
            set->strip_length = count;
            set->point_count = count;
            return set;
        }
    }
    return 0;
}

void __stdcall world_line_draw(const float *from, const float *to,
                               const float *color)
{
    world_set_cached(&matrix_base);
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 0);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);
    render_state_set_cached_inline(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    render_state_set_cached_inline(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    texture_set_cached(0, 0);
    texture_set_cached(1, 0);
    render_state_set_cached_inline(D3DRS_LIGHTING, 0);
    render_state_set_cached_inline(D3DRS_FOGENABLE, 0);
    vertex_shader_set_cached_inline(D3DFVF_XYZ | D3DFVF_DIFFUSE);
    PointSetPoint *ends = point_values_peek(2);
    if (ends) {
        ends[0].x = from[0];
        ends[0].y = from[1];
        ends[0].z = from[2];
        ends[0].color = color_pack(color);
        ends[1].x = to[0];
        ends[1].y = to[1];
        ends[1].z = to[2];
        ends[1].color = color_pack(color);
        D3DDevice_DrawVerticesUP(D3DPT_LINELIST, 2, ends,
                                 sizeof(PointSetPoint));
    }
    render_state_set_cached_inline(D3DRS_LINEWIDTH, float_bits(1.0F));
}

void point_set_draw(const PointSet *set)
{
    render_state_set_cached_inline(D3DRS_FILLMODE, D3DFILL_SOLID);
    transform_set_cached(D3DTS_WORLD, &matrix_base);
    transform_set_cached(D3DTS_WORLD1, &matrix_base);
    transform_set_cached(D3DTS_WORLD2, &matrix_base);
    blend_mode_set(set->blend_mode);
    if (set->depth_test) {
        render_state_set_cached_inline(D3DRS_ZENABLE, D3DZB_TRUE);
        render_state_set_cached_inline(D3DRS_ZWRITEENABLE, 0);
    } else {
        render_state_set_cached_inline(D3DRS_ZWRITEENABLE, 0);
        render_state_set_cached_inline(D3DRS_ZENABLE, D3DZB_FALSE);
    }
    texture_stage_state_set_cached_inline(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);
    texture_set_cached(0, 0);
    texture_set_cached(1, 0);
    texture_stage_state_set_cached_inline(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    texture_stage_state_set_cached_inline(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    render_state_set_cached_inline(D3DRS_LIGHTING, 0);
    render_state_set_cached_inline(D3DRS_FOGENABLE, 0);
    vertex_shader_set_cached_inline(D3DFVF_XYZ | D3DFVF_DIFFUSE);
    render_state_set_cached_inline(D3DRS_LINEWIDTH, float_bits(set->width));
    switch (set->kind) {
    case POINT_SET_LINES:
        D3DDevice_DrawVerticesUP(D3DPT_LINELIST, set->strip_length * 2,
                                 set->points, sizeof(PointSetPoint));
        break;
    case POINT_SET_STRIPS: {
        const PointSetPoint *strip = set->points;
        for (int i = 0; i < set->point_count / set->strip_length;
             i++, strip += set->strip_length) {
            D3DDevice_DrawVerticesUP(D3DPT_LINESTRIP, set->strip_length, strip,
                                     sizeof(PointSetPoint));
        }
        break;
    }
    }
    render_state_set_cached_inline(D3DRS_LINEWIDTH, float_bits(1.0F));
}
