// ribbon, line, sprite and haze geometry

#include <math.h>
#include "camera/view.h"
#include "effect/blade.h"
#include "effect/trail.h"
#include "game/play.h"
#include "map/ids.h"
#include "map/map.h"
#include "math/curve.h"
#include "math/float_word.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "particle/emit.h"
#include "render/color.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "render/mesh_queue.h"
#include "render/point_set.h"
#include "render/vertex.h"
#include "render/vertex_draw.h"
#include "scene/scene.h"
#include "system/compiler.h"
#include "system/main.h"
#include "unit/kinds.h"
#include "unit/unit.h"

void trail_sight_line_queue(Trail *trail, const Vector *point);
void trail_marub_meshes_queue(Trail *trail);

// choose the subdivision count from the span length
static inline int trail_span_points(float length)
{
    if (length > 0.55F) {
        return 24;
    }
    if (length > 0.4F) {
        return 19;
    }
    if (length > 0.15F) {
        return 12;
    }
    return 8;
}

int trail_ribbon_queue(Trail *trail)
{
    int buffered = 0;
    if (trail->count <= 2) {
        return 0;
    }
    if (!trail->first) {
        return 0;
    }
    if (trail->unit->shown != 1) {
        return 0;
    }
    unsigned short kind = trail->unit->kind;
    int blend_mode;
    switch (kind) {
    case ITEM_SYURI:
    case ITEM_EX_SYURI:
    case ITEM_SYURI_02:
    case ITEM_SYURI_03:
    case ITEM_FU_SYURI:
    case ITEM_AY_KU:
    case ITEM_EX_SYU2:
    case ITEM_FU_SYU2:
    case ITEM_E_SYURI:
    case ITEM_E_EX_SYU:
    case ITEM_E_FU_SYU:
        blend_mode = BLEND_MODE_ADD_ALPHA;
        if (kind == ITEM_SYURI || kind == ITEM_E_SYURI) {
            buffered = 1;
        }
        break;
    default:
        blend_mode = BLEND_MODE_ALPHA;
        break;
    }
    // the oldest sample controls curvature. the first visible span starts at
    // the second-oldest sample
    float along_end = (float)((trail->count - 2) * trail->span_points);
    if (along_end <= 0.0F) {
        return 1;
    }
    int pairs = trail->points_each / 2;
    EffectVertex *start = trail->vertices;
    EffectVertex *vertex = start;
    for (int p = 0; p < pairs; p++) {
        float along = 0.0F;
        // @hack type: count vertex pairs in a float
        float strip_points = 0.0F;
        int n = 0;
        int k;
        CurveSpan inner;
        CurveSpan outer;
        Vector seen;
        DrawItem item;
        TrailSample *last;
        Vector color;
        for (TrailSample *sample = trail->first; sample;
             sample = sample->next) {
            Vector *pair = &sample->points[p * 2];
            last = sample;
            vector_copy3(&inner.points[3], &pair[0]);
            vector_copy3(&outer.points[3], &pair[1]);
            vector_scale_all(&color, &sample->color, 1.0F);
            // interpolate between the middle two of the last four samples
            if (n > 2) {
                for (k = 0; k < trail->span_points; k++) {
                    float u = 1.0F - 1.0F / along_end * along;
                    inner.t = outer.t = (float)k / (float)trail->span_points;
                    catmull_rom_point(&inner.point, &inner.points[0],
                                      &inner.points[1], &inner.points[2],
                                      &inner.points[3], inner.t);
                    catmull_rom_point(&outer.point, &outer.points[0],
                                      &outer.points[1], &outer.points[2],
                                      &outer.points[3], outer.t);
                    if (along_end * (1.0F / 3.0F) >= along) {
                        color.w =
                            (along * (1.0F / (along_end * (1.0F / 3.0F)))) *
                            sample->color.w;
                    }
                    vertex->x = inner.point.x;
                    vertex->y = inner.point.y;
                    vertex->z = inner.point.z;
                    unsigned int packed =
                        D3DCOLOR_ARGB((unsigned int)FLOAT_WORD(color.w),
                                      (unsigned int)FLOAT_WORD(color.x),
                                      (unsigned int)FLOAT_WORD(color.y),
                                      (unsigned int)FLOAT_WORD(color.z));
                    vertex->v = 0.0F;
                    vertex->u = u;
                    vertex->v1 = 0.0F;
                    vertex->u1 = u;
                    vertex->color = packed;
                    vertex++;
                    vertex->x = outer.point.x;
                    vertex->y = outer.point.y;
                    vertex->z = outer.point.z;
                    vertex->v = 1.0F;
                    vertex->u = u;
                    vertex->u1 = u;
                    vertex->color = packed;
                    vertex->v1 = 1.0F;
                    vertex++;
                    strip_points += 1.0F;
                    along += 1.0F;
                }
                // @hack redundant: keep the unused matrix and both assignments
                // before point takes &inner.point.x
                __declspec(align(16)) Matrix unused;
                const float *point = unused.m;
                point = &outer.point.x;
                point = &inner.point.x;
                matrix_transform_point(&camera_matrices.view, &seen.x, point);
                // each strip shares its last pair of vertices with the next
                sample->previous->draws[p].count =
                    (int)(strip_points * 2.0F - 2.0F);
                sample->previous->draws[p].vertices = start;
                sample->previous->draws[p].matrix = &matrix_base;
                sample->previous->draws[p].texture = trail->texture;
                sample->previous->draws[p].alpha_texture =
                    trail->second_texture;
                sample->previous->draws[p].blend_mode = blend_mode;
                sample->previous->draws[p].combiner = COMBINER_TEXTURE;
                sample->previous->draws[p].depth_test = 1;
                sample->previous->draws[p].blend_op = BLEND_OP_ADD;
                item.argument = (DrawArgument)&sample->previous->draws[p];
                item.function = DRAW_CALLBACK(vertex_strip_draw);
                item.key.depth = seen.z;
                draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_FAR_FIRST);
                if (buffered) {
                    draw_queue_add(DRAW_GROUP_BUFFER, &item, DRAW_FAR_FIRST);
                }
                start = vertex - 2;
                strip_points = 1.0F;
            }
            vector_copy3(&inner.points[0], &inner.points[1]);
            vector_copy3(&inner.points[1], &inner.points[2]);
            vector_copy3(&inner.points[2], &inner.points[3]);
            vector_copy3(&outer.points[0], &outer.points[1]);
            vector_copy3(&outer.points[1], &outer.points[2]);
            vector_copy3(&outer.points[2], &outer.points[3]);
            n++;
        }
        // repeat the newest sample to close the last span
        for (k = 0; k <= trail->span_points; k++) {
            float u = 1.0F - 1.0F / along_end * along;
            inner.t = outer.t = (float)k / (float)trail->span_points;
            catmull_rom_point(&inner.point, &inner.points[0], &inner.points[1],
                              &inner.points[2], &inner.points[3], inner.t);
            catmull_rom_point(&outer.point, &outer.points[0], &outer.points[1],
                              &outer.points[2], &outer.points[3], outer.t);
            unsigned int packed =
                D3DCOLOR_ARGB((unsigned int)FLOAT_WORD(color.w),
                              (unsigned int)FLOAT_WORD(color.x),
                              (unsigned int)FLOAT_WORD(color.y),
                              (unsigned int)FLOAT_WORD(color.z));
            vertex->x = inner.point.x;
            vertex->y = inner.point.y;
            vertex->z = inner.point.z;
            vertex->v = 0.0F;
            vertex->v1 = 0.0F;
            vertex->color = packed;
            vertex->u = u;
            vertex->u1 = u;
            vertex++;
            vertex->x = outer.point.x;
            vertex->y = outer.point.y;
            vertex->z = outer.point.z;
            vertex->color = packed;
            vertex->u = u;
            vertex->u1 = u;
            vertex->v = 1.0F;
            vertex->v1 = 1.0F;
            vertex++;
            strip_points += 1.0F;
            along += 1.0F;
        }
        matrix_transform_point(&camera_matrices.view, &seen.x, &inner.point.x);
        VertexDraw *draw = &last->draws[p];
        draw->count = (int)(strip_points * 2.0F - 2.0F);
        draw->vertices = start;
        draw->matrix = &matrix_base;
        draw->texture = trail->texture;
        draw->alpha_texture = trail->second_texture;
        draw->blend_mode = blend_mode;
        draw->combiner = COMBINER_TEXTURE;
        draw->depth_test = 1;
        draw->blend_op = BLEND_OP_ADD;
        item.argument = (DrawArgument)draw;
        item.function = DRAW_CALLBACK(vertex_strip_draw);
        item.key.depth = seen.z;
        draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_FAR_FIRST);
        if (buffered) {
            draw_queue_add(DRAW_GROUP_BUFFER, &item, DRAW_FAR_FIRST);
        }
        start = vertex;
    }
    return 1;
}

#define BLADE_COLOR_SCALE 0.9F
#define SCREEN_MOVE_PER_STEP 0.1F // for each step of a sample's age past 1
#define SHRINK_FALL 0.01F // the least that shrink falls at each point
// ITEM_ROD2, ITEM_ROD3 and their enemy versions test only this fraction of the
// rod against the stage
#define LONG_ROD_SWEEP 0.7F

static inline VertexDraw *sample_draws(TrailSample *sample)
{
    return sample->draws;
}

int trail_blade_ribbon_queue(Trail *trail)
{
    CurveSpan inner;
    CurveSpan outer;
    // screen texture offset before shrink, then displacement of the inner edge
    Vector direction;
    Vector moved;
    Vector color;
    DrawItem item;
    int odd_point = 0;
    TrailSample *sample = 0;
    int from_screen = 0; // the ribbon is textured with the screen
    int sweeps = 0; // the blade strikes the stage
    int blood_interval = 1; // the points from one throw of blood to the next
    int blend_mode;
    int combiner;
    int depth_test;
    int blend_op;
    int between_count;
    if (trail->count <= 2) {
        return 0;
    }
    if (!trail->first) {
        return 0;
    }
    // @hack spelling: cases with identical settings write the fields in
    // different orders
    switch (trail_unit(trail)->kind) {
    case ITEM_SM_SW:
        depth_test = 1;
        blend_mode = BLEND_MODE_ADD_ALPHA;
        combiner = COMBINER_TEXTURE;
        blend_op = BLEND_OP_REVERSE_SUBTRACT;
        from_screen = 0;
        if (trail->clash_kind == EFFECT_HEAVY_HIT) {
            blood_interval = 1;
            between_count = 2;
        } else {
            blood_interval = 2;
            between_count = 1;
        }
        if (world_paused != 1) {
            sweeps = 1;
        }
        break;
    case ITEM_CMNHAND:
    case CHAR_CAT:
    case CHAR_G_CAT:
        from_screen = 0;
        blend_mode = BLEND_MODE_ADD_ALPHA;
        combiner = COMBINER_TEXTURE;
        depth_test = 1;
        blend_op = BLEND_OP_ADD;
        blood_interval = 1;
        between_count = 1;
        if (world_paused != 1) {
            sweeps = 1;
        }
        break;
    case CHAR_SOHEI:
    case CHAR_ARUMA:
    case ITEM_SAI:
    case ITEM_ONO:
    case ITEM_G_FL:
    case CHAR_S_ARU:
    case ITEM_SPEAR:
    case CHAR_WHIP:
    case CHAR_TITAN:
    case CHAR_DINO:
    case CHAR_ARUB:
    case CHAR_WHIPW:
    case ITEM_DO_SW:
    case ITEM_SD_SW:
    case ITEM_S_SPR:
        // @hack redundant: retain the barrier on fallthrough
        _WriteBarrier();
    case ITEM_D_AX:
        depth_test = 1;
        blend_mode = BLEND_MODE_ADD_ALPHA;
        combiner = COMBINER_TEXTURE;
        blend_op = BLEND_OP_ADD;
        from_screen = 0;
        sweeps = 0;
        blood_interval = 2;
        between_count = 1;
        break;
    case ITEM_KATANA:
    case ITEM_SKATA:
    case ITEM_E_KATA:
    case ITEM_E_SKATA:
        blend_mode = BLEND_MODE_ALPHA;
        combiner = COMBINER_TEXTURE_2X;
        from_screen = 1;
        blend_op = BLEND_OP_ADD;
        depth_test = 1;
        if (trail->clash_kind == EFFECT_HEAVY_HIT) {
            blood_interval = 1;
            between_count = 2;
        } else {
            blood_interval = 2;
            between_count = 1;
        }
        if (world_paused != 1 && units[0].shown) {
            sweeps = 1;
        }
        break;
    case ITEM_KOKU:
    case ITEM_E_KOKU:
        blend_mode = BLEND_MODE_ADD_ALPHA;
        combiner = COMBINER_TEXTURE;
        blend_op = BLEND_OP_REVERSE_SUBTRACT;
        from_screen = 0;
        depth_test = 1;
        if (trail->clash_kind == EFFECT_HEAVY_HIT) {
            blood_interval = 1;
            between_count = 2;
        } else {
            blood_interval = 2;
            between_count = 1;
        }
        if (world_paused != 1 && units[0].shown) {
            sweeps = 1;
        }
        break;
    case ITEM_ZANBA:
    case ITEM_BOKU:
    case ITEM_SABER:
    case ITEM_BOKUX:
    case ITEM_SSABE:
    case ITEM_ROD:
    case ITEM_ROD2:
    case ITEM_ROD3:
    case ITEM_E_ZANBA:
    case ITEM_E_BOKU:
    case ITEM_E_SABER:
    case ITEM_E_BOKUX:
    case ITEM_E_SSABE:
    case ITEM_E_ROD:
    case ITEM_E_ROD2:
    case ITEM_E_ROD3:
    case ITEM_E_ZANBA2:
    case ITEM_E_ZANBA3:
        blend_mode = BLEND_MODE_ADD_ALPHA;
        combiner = COMBINER_TEXTURE;
        from_screen = 0;
        blend_op = BLEND_OP_ADD;
        depth_test = 1;
        if (trail->clash_kind == EFFECT_HEAVY_HIT) {
            blood_interval = 1;
            between_count = 2;
        } else {
            blood_interval = 2;
            between_count = 1;
        }
        if (world_paused != 1 && units[0].shown) {
            sweeps = 1;
        }
        break;
    case ITEM_HAMMER:
    case ITEM_E_HAMMER:
    case ITEM_E_HAMMER2:
        depth_test = 1;
        blend_mode = BLEND_MODE_ADD_ALPHA;
        combiner = COMBINER_TEXTURE;
        blend_op = BLEND_OP_ADD;
        from_screen = 0;
        blood_interval = 2;
        between_count = 1;
        sweeps = 0;
        break;
    case ITEM_YOTO:
    case ITEM_YOTO2:
    case ITEM_E_YOTO:
    case ITEM_E_YOTO2:
    case ITEM_YOTO_1:
    case ITEM_YOTO_3:
        depth_test = 1;
        blend_mode = BLEND_MODE_ADD_ALPHA;
        combiner = COMBINER_TEXTURE;
        blend_op = BLEND_OP_ADD;
        from_screen = 0;
        blood_interval = 2;
        between_count = 1;
        if (world_paused != 1 && units[0].shown) {
            sweeps = 1;
        }
        break;
    case ITEM_AMY_GUN:
    case ITEM_NINJATOU:
    case ITEM_MU_SW:
    case ITEM_SAMY_GUN:
    case ITEM_JYONINTO:
    case ITEM_KUROTO:
    case ITEM_HANINTO:
    case ITEM_M_A_GUN:
    case ITEM_AKATOU:
    case ITEM_GINTOU:
        blend_mode = BLEND_MODE_ALPHA;
        combiner = COMBINER_TEXTURE_2X;
        blend_op = BLEND_OP_ADD;
        depth_test = 1;
        from_screen = 1;
        sweeps = 0;
        blood_interval = 2;
        between_count = 1;
        break;
    case ITEM_FLAIL:
    case ITEM_E_FLAIL:
    case ITEM_E_FLAIL2:
        depth_test = 1;
        blend_mode = BLEND_MODE_ADD_ALPHA;
        combiner = COMBINER_TEXTURE;
        blend_op = BLEND_OP_ADD;
        from_screen = 0;
        blood_interval = 2;
        between_count = 1;
        if (world_paused != 1) {
            sweeps = 1;
        }
        break;
    case ITEM_NCHAK:
    case ITEM_E_NCHAK:
        depth_test = 1;
        blend_mode = BLEND_MODE_ADD_ALPHA;
        combiner = COMBINER_TEXTURE;
        blend_op = BLEND_OP_ADD;
        from_screen = 0;
        blood_interval = 2;
        between_count = 1;
        if (world_paused != 1) {
            sweeps = 1;
        }
        break;
    case ITEM_MCHAK:
    case ITEM_RCHAK:
        depth_test = 1;
        blend_mode = BLEND_MODE_ADD_ALPHA;
        combiner = COMBINER_TEXTURE;
        blend_op = BLEND_OP_ADD;
        from_screen = 0;
        blood_interval = 2;
        between_count = 1;
        if (world_paused != 1) {
            sweeps = 1;
        }
        break;
        // @bug uninitialized: unsupported weapons leave the draw modes and
        // between_count unset. callers only start trails for the kinds above
    }
    matrix_push_base();
    matrix_product(&matrix_current, &matrix_current, &camera_matrices.view);
    matrix_product(&matrix_current, &matrix_current,
                   &camera_matrices.plain_projection);
    __declspec(align(16)) Matrix screen;
    matrix_current_get(&screen);
    matrix_pop(1);
    // @hack redundant: player_u and ahead_u only select between identical
    // assignments to u
    Vector seen;
    point_transform_inline(&seen.x, units[0].position, &screen);
    vector_scale_all(&seen, &seen, 1.0F / seen.w);
    float player_u = (seen.x + 1.0F) * 0.5F;
    floats3_add(&seen.x, &units[0].matrices[0].m[8], units[0].position);
    point_transform_inline(&seen.x, &seen.x, &screen);
    vector_scale_all(&seen, &seen, 1.0F / seen.w);
    float ahead_u = (seen.x + 1.0F) * 0.5F;
    float along_end = (float)((trail->count - 2) * trail->span_points);
    if (along_end <= 0.0F) {
        return 1;
    }
    int pairs = trail->points_each / 2;
    EffectVertex *vertex = trail->vertices;
    // reduce the offset along the ribbon. shrink carries over to the next pair
    float shrink = 1.0F;
    EffectVertex *start = vertex;
    for (int p = 0; p < pairs; p++) {
        float along = 0.0F;
        float u2;
        float u;
        int strip_points = 0;
        int n = 0;
        int k;
        Vector before;
        TrailSample *last;
        for (sample = trail->first; sample; sample = sample->next) {
            Vector *pair = &sample->points[p * 2];
            last = sample;
            vector_copy3(&inner.points[3], &pair[0]);
            vector_copy3(&outer.points[3], &pair[1]);
            vector_scale_all(&color, &sample->color, BLADE_COLOR_SCALE);
            // alpha rises over the first quarter of the ribbon. the second
            // texture repeats once per quarter until the last span
            if (n > 2) {
                for (k = 0; k < trail->span_points; k++) {
                    float quarter = along_end * 0.25F;
                    float rise = 1.0F / quarter * along;
                    u2 = 1.0F - rise;
                    u = 1.0F - 1.0F / along_end * along;
                    shrink +=
                        (1.0F / along_end * -SHRINK_FALL) * along - SHRINK_FALL;
                    if (shrink < 0.0F) {
                        shrink = 0.0F;
                    }
                    inner.t = outer.t = (float)k / (float)trail->span_points;
                    // @bug uninitialized: on the first iteration inner.point is
                    // unset. screen ribbons use it to offset the first texture
                    // lookup
                    vector_copy3(&before, &inner.point);
                    catmull_rom_point(&inner.point, &inner.points[0],
                                      &inner.points[1], &inner.points[2],
                                      &inner.points[3], inner.t);
                    catmull_rom_point(&outer.point, &outer.points[0],
                                      &outer.points[1], &outer.points[2],
                                      &outer.points[3], outer.t);
                    if (quarter >= along) {
                        color.w = sample->color.w * rise * BLADE_COLOR_SCALE;
                    }
                    vertex->x = inner.point.x;
                    vertex->y = inner.point.y;
                    vertex->z = inner.point.z;
                    vertex->color =
                        D3DCOLOR_ARGB((unsigned int)FLOAT_WORD(color.w),
                                      (unsigned int)FLOAT_WORD(color.x),
                                      (unsigned int)FLOAT_WORD(color.y),
                                      (unsigned int)FLOAT_WORD(color.z));
                    // older samples read farther back along the ribbon's inner
                    // edge
                    if (from_screen) {
                        vector_subtract(&direction, &before, &inner.point);
                        // @hack redundant: keep the zero multiple of along in
                        // both spans
                        vector_set_length(&direction, &direction,
                                          (sample->age - 1) *
                                                  SCREEN_MOVE_PER_STEP +
                                              along * 0.0F);
                        vector_scale(&moved, &direction, shrink);
                        vector_add(&inner.point, &inner.point, &moved);
                        point_transform_by(&seen.x, &screen, &inner.point.x);
                        vector_scale_all(&seen, &seen, 1.0F / seen.w);
                        vertex->u = (seen.x + 1.0F) * 0.5F;
                        if (ahead_u > player_u) {
                            vertex->u = (seen.x + 1.0F) * 0.5F;
                        } else {
                            vertex->u = (seen.x + 1.0F) * 0.5F;
                        }
                        vertex->v = 1.0F - (seen.y + 1.0F) * 0.5F;
                    } else {
                        vertex->v = 0.0F;
                        vertex->u = u;
                    }
                    vertex->v1 = 0.0F;
                    vertex->u1 = u2;
                    vertex++;
                    vertex->x = outer.point.x;
                    vertex->y = outer.point.y;
                    vertex->z = outer.point.z;
                    vertex->color =
                        D3DCOLOR_ARGB((unsigned int)FLOAT_WORD(color.w),
                                      (unsigned int)FLOAT_WORD(color.x),
                                      (unsigned int)FLOAT_WORD(color.y),
                                      (unsigned int)FLOAT_WORD(color.z));
                    if (from_screen) {
                        vector_scale(&moved, &direction, shrink);
                        vector_add(&outer.point, &outer.point, &moved);
                        point_transform_by(&seen.x, &screen, &outer.point.x);
                        vector_scale_all(&seen, &seen, 1.0F / seen.w);
                        vertex->u = (seen.x + 1.0F) * 0.5F;
                        if (ahead_u > player_u) {
                            vertex->u = (seen.x + 1.0F) * 0.5F;
                        } else {
                            vertex->u = (seen.x + 1.0F) * 0.5F;
                        }
                        vertex->v = 1.0F - (seen.y + 1.0F) * 0.5F;
                    } else {
                        vertex->v = 1.0F;
                        vertex->u = u;
                    }
                    vertex->u1 = u2;
                    vertex->v1 = 1.0F;
                    vertex++;
                    strip_points++;
                    along += 1.0F;
                }
                point_transform_inline(&seen.x, &inner.point.x,
                                       &camera_matrices.view);
                sample_draws(sample->previous)[p].count = strip_points * 2 - 2;
                sample_draws(sample->previous)[p].vertices = start;
                sample_draws(sample->previous)[p].matrix = &matrix_base;
                sample_draws(sample->previous)[p].texture = trail->texture;
                sample_draws(sample->previous)[p].alpha_texture =
                    trail->second_texture;
                sample_draws(sample->previous)[p].blend_mode = blend_mode;
                sample_draws(sample->previous)[p].combiner = combiner;
                sample_draws(sample->previous)[p].depth_test = depth_test;
                sample_draws(sample->previous)[p].blend_op = blend_op;
                item.argument =
                    (DrawArgument)&sample_draws(sample->previous)[p];
                item.function = DRAW_CALLBACK(vertex_strip_draw);
                item.key.depth = seen.z;
                draw_queue_roots[DRAW_GROUP_FRAME][DRAW_FAR_FIRST] =
                    draw_queue_node_add(
                        draw_queue_roots[DRAW_GROUP_FRAME][DRAW_FAR_FIRST],
                        &item, DRAW_FAR_FIRST);
                start = vertex - 2;
                strip_points = 1;
            }
            vector_copy3(&inner.points[0], &inner.points[1]);
            vector_copy3(&inner.points[1], &inner.points[2]);
            vector_copy3(&inner.points[2], &inner.points[3]);
            vector_copy3(&outer.points[0], &outer.points[1]);
            vector_copy3(&outer.points[1], &outer.points[2]);
            vector_copy3(&outer.points[2], &outer.points[3]);
#ifdef NGB_ARM64
            // the xbox value is unknown. choose the sample before the first
            // span, which bends the screen the way the next points do
            if (p == 0 && n == 2) {
                vector_copy3(&inner.point, &inner.points[0]);
            }
#endif
            n++;
        }
        // only the final span of the first pair emits blood and checks stage
        // contact. back holds the previous inner edge for the next sweep
        Vector back;
        vector_copy3(&back, &inner.points[1]);
        for (k = 0; k <= trail->span_points; k++) {
            float progress = 1.0F / along_end * along;
            u2 = 1.0F - progress;
            u = 1.0F - 1.0F / along_end * along;
            shrink += (1.0F / along_end * -SHRINK_FALL) * along - SHRINK_FALL;
            if (shrink < 0.0F) {
                shrink = 0.0F;
            }
            inner.t = outer.t = (float)k / (float)trail->span_points;
            vector_copy3(&before, &inner.point);
            catmull_rom_point(&inner.point, &inner.points[0], &inner.points[1],
                              &inner.points[2], &inner.points[3], inner.t);
            catmull_rom_point(&outer.point, &outer.points[0], &outer.points[1],
                              &outer.points[2], &outer.points[3], outer.t);
            vertex->x = inner.point.x;
            vertex->y = inner.point.y;
            vertex->z = inner.point.z;
            vertex->color = D3DCOLOR_ARGB((unsigned int)FLOAT_WORD(color.w),
                                          (unsigned int)FLOAT_WORD(color.x),
                                          (unsigned int)FLOAT_WORD(color.y),
                                          (unsigned int)FLOAT_WORD(color.z));
            if (from_screen) {
                vector_subtract(&direction, &before, &inner.point);
                vector_set_length(&direction, &direction,
                                  (last->age - 1) * SCREEN_MOVE_PER_STEP +
                                      along * 0.0F);
                vector_scale(&moved, &direction, shrink);
                vector_add(&inner.point, &inner.point, &moved);
                point_transform_by(&seen.x, &screen, &inner.point.x);
                vector_scale_all(&seen, &seen, 1.0F / seen.w);
                vertex->u = (seen.x + 1.0F) * 0.5F;
                if (ahead_u > player_u) {
                    vertex->u = (seen.x + 1.0F) * 0.5F;
                } else {
                    vertex->u = (seen.x + 1.0F) * 0.5F;
                }
                // @bug arithmetic: the last span adds 0.02 to the inner edge's
                // screen v coordinate
                vertex->v = 1.02F - (seen.y + 1.0F) * 0.5F;
            } else {
                vertex->v = 0.0F;
                vertex->u = u;
            }
            vertex->v1 = 0.0F;
            vertex->u1 = u2;
            vertex++;
            vertex->x = outer.point.x;
            vertex->y = outer.point.y;
            vertex->z = outer.point.z;
            vertex->color = D3DCOLOR_ARGB((unsigned int)FLOAT_WORD(color.w),
                                          (unsigned int)FLOAT_WORD(color.x),
                                          (unsigned int)FLOAT_WORD(color.y),
                                          (unsigned int)FLOAT_WORD(color.z));
            if (from_screen) {
                vector_scale(&moved, &direction, shrink);
                vector_add(&outer.point, &outer.point, &moved);
                point_transform_by(&seen.x, &screen, &outer.point.x);
                vector_scale_all(&seen, &seen, 1.0F / seen.w);
                vertex->u = (seen.x + 1.0F) * 0.5F;
                if (ahead_u > player_u) {
                    vertex->u = (seen.x + 1.0F) * 0.5F;
                } else {
                    vertex->u = (seen.x + 1.0F) * 0.5F;
                }
                vertex->v = 1.0F - (seen.y + 1.0F) * 0.5F;
            } else {
                vertex->v = 1.0F;
                vertex->u = u;
            }
            vertex->v1 = 1.0F;
            vertex->u1 = u2;
            vertex++;
            if (p == 0) {
                if (world_paused != 1 && trail->clash_unit &&
                    trail->clash_timer < TRAIL_CLASH_STEPS &&
                    k >= trail->span_points / 2 && k % blood_interval == 0) {
                    Vector facing;
                    vector_subtract(&facing, &inner.points[3], &back);
                    vector_normalize(&facing, &facing);
                    Vector velocity;
                    vector_subtract(&velocity, &inner.point, &back);
                    vector_normalize(&velocity, &velocity);
                    effect_blood_emit_facing(&velocity, &facing,
                                             trail->clash_unit, &inner.point);
                    effect_blood_emit_between(trail->clash_unit, &inner.point,
                                              &outer.point, &velocity,
                                              between_count);
                }
                if (sweeps) {
                    vector_subtract(&direction, &inner.point, &back);
                    unsigned short kind = trail->unit->kind;
                    if (kind == ITEM_ROD3 || kind == ITEM_ROD2 ||
                        kind == ITEM_E_ROD3 || kind == ITEM_E_ROD2) {
                        Vector tip;
                        vector_subtract(&tip, &inner.point, &outer.point);
                        vector_scale(&tip, &tip, LONG_ROD_SWEEP);
                        vector_add(&tip, &tip, &outer.point);
                        blade_sweep_stage(trail->unit, &tip.x, &outer.point.x,
                                          &direction);
                    } else {
                        blade_sweep_stage(trail->unit, &inner.point.x,
                                          &outer.point.x, &direction);
                    }
                    vector_copy3(&back, &inner.point);
                }
                if (odd_point) {
                    Unit **const &guuru_unit_field = &trail->unit;
                    effect_ground_impact_under_guuru_item(*guuru_unit_field);
                    Unit **const &dino_unit_field = &trail->unit;
                    effect_ground_impact_under_dino(*dino_unit_field);
                    hammer_sweep_stage(trail->unit);
                }
            }
            strip_points++;
            odd_point ^= 1;
            along += 1.0F;
        }
        point_transform_inline(&seen.x, &inner.point.x, &camera_matrices.view);
        VertexDraw *draw = &sample_draws(last)[p];
        draw->count = strip_points * 2 - 2;
        draw->vertices = start;
        draw->matrix = &matrix_base;
        draw->texture = trail->texture;
        draw->alpha_texture = trail->second_texture;
        draw->blend_mode = blend_mode;
        draw->combiner = combiner;
        draw->depth_test = depth_test;
        draw->blend_op = blend_op;
        item.argument = (DrawArgument)draw;
        item.function = DRAW_CALLBACK(vertex_strip_draw);
        item.key.depth = seen.z;
        draw_queue_roots[DRAW_GROUP_FRAME][DRAW_FAR_FIRST] =
            draw_queue_node_add(
                draw_queue_roots[DRAW_GROUP_FRAME][DRAW_FAR_FIRST], &item,
                DRAW_FAR_FIRST);
        start = vertex;
    }
    return 1;
}

int trail_lines_queue(Trail *trail)
{
    if (scene_is_playing() && trail->unit->family == UNIT_CHARACTER &&
        trail->unit->kind == CHAR_WHIP) {
        return 0;
    }
    if (trail->unit->shown != 1) {
        return 0;
    }
    if (trail->count <= 2) {
        return 0;
    }
    if (!trail->first) {
        return 0;
    }
    TrailSample *last = trail->first;
    while (last->next) {
        last = last->next;
    }
    Vector *newest = last->points;
    if (trail->unit->family == UNIT_CHARACTER &&
        (trail->unit->kind == CHAR_ARMY || trail->unit->kind == CHAR_M_ARM ||
         trail->unit->kind == CHAR_TAN_K)) {
        trail_sight_line_queue(trail, newest);
    }
    float width = 1.0F / vector_distance(newest, &camera.position);
    width *= 10.0F;
    if (trail->unit->family == UNIT_CHARACTER &&
        trail->unit->kind == CHAR_WHIP) {
        width *= 2.0F;
    }
    float count = (float)trail->count;
    if (0.0F >= count) {
        return 1;
    }
    PointSet *set = point_set_add(trail->points_each * trail->count);
    if (!set) {
        return 0;
    }
    PointSetPoint *point = set->points;
    Vector color;
    Vector placed;
    for (int i = 0; i < trail->points_each; i++) {
        unsigned int n = 0;
        for (TrailSample *sample = trail->first; sample;
             sample = sample->next) {
            Vector *from = &sample->points[i];
            vector_copy(&color, &sample->color);
            color.w = (n * (1.0F / count)) * trail->unit->alpha * 255.0F;
            point_level_toward_camera(&placed, from, &newest[i], 0.1F);
            point->x = placed.x;
            point->y = placed.y;
            point->z = placed.z;
            point->color = color_pack(&color.x);
            n++;
            point++;
        }
    }
    set->blend_mode = BLEND_MODE_ADD_ALPHA;
    set->depth_test = 1;
    set->width = width;
    set->kind = POINT_SET_STRIPS;
    set->strip_length = trail->count;
    matrix_push_base();
    matrix_product(&matrix_current, &matrix_current, &camera_matrices.view);
    Vector seen;
    matrix_transform_point(&matrix_current, &seen.x, &placed.x);
    matrix_pop(1);
    DrawItem item;
    item.argument = (DrawArgument)set;
    item.function = DRAW_CALLBACK(point_set_draw);
    item.key.depth = seen.z;
    draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_FAR_FIRST);
    return 1;
}

#define FAINT_SIGHT_SCENE 0x29

// extend the red sight line three units from the gun
void trail_sight_line_queue(Trail *trail, const Vector *point)
{
    Vector color_from = {255.0F, 0.0F, 0.0F, 150.0F};
    Vector color_to = {255.0F, 0.0F, 0.0F, 20.0F};
    Vector tip = {-0.03483F, 0.1255F, 3.13016F, 1.0F};
    if (map_current == MAP_TAILON_A_05 || map_current == MAP_TAILON_B_05 ||
        scene_current == FAINT_SIGHT_SCENE) {
        color_from.w = 15.0F;
        color_to.w = 2.0F;
    }
    int part = trail->unit->kind == CHAR_TAN_K ? 3 : 1;
    matrix_load_at(&trail->unit->matrices[0], trail->unit->position);
    matrix_product(&matrix_current,
                   &trail->unit->matrices[UNIT_OWN_MATRICES + part],
                   &matrix_current);
    // copy only the rotation. the unset fourth column affects only tip.w, which
    // goes unread
    __declspec(align(16)) Matrix rotation;
    matrix_copy_rotation(rotation.m, matrix_current.m);
    Vector *place = &trail->unit->points[part];
    matrix_copy_inline(&matrix_current, &rotation);
    place->w = 1.0F;
    matrix_current.m[12] = place->x;
    matrix_current.m[13] = place->y;
    matrix_current.m[14] = place->z;
    matrix_transform_point(&matrix_current, &tip.x, &tip.x);
    matrix_push_base();
    matrix_product(&matrix_current, &matrix_current, &camera_matrices.view);
    Vector seen;
    matrix_transform_point(&matrix_current, &seen.x, &point->x);
    matrix_pop(1);
    PointSet *set = point_set_add(2);
    if (!set) {
        return;
    }
    set->points[0].x = point->x;
    set->points[0].y = point->y;
    set->points[0].z = point->z;
    set->points[0].color = D3DCOLOR_ARGB((int)color_from.w, (int)color_from.x,
                                         (int)color_from.y, (int)color_from.z);
    set->points[1].x = tip.x;
    set->points[1].y = tip.y;
    set->points[1].z = tip.z;
    set->points[1].color = D3DCOLOR_ARGB((int)color_to.w, (int)color_to.x,
                                         (int)color_to.y, (int)color_to.z);
    set->blend_mode = BLEND_MODE_ADD_ALPHA;
    set->depth_test = 1;
    set->width = 0.7F;
    set->kind = POINT_SET_STRIPS;
    set->strip_length = 2;
    DrawItem item;
    item.argument = (DrawArgument)set;
    item.function = DRAW_CALLBACK(point_set_draw);
    item.key.depth = seen.z;
    draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_FAR_FIRST);
}

#define SPRITE_LIFT 0.05F // toward the camera

int trail_sprites_queue(Trail *trail)
{
    if (trail->count <= 2) {
        return 0;
    }
    if (!trail->first) {
        return 0;
    }
    if (trail->unit->shown != 1) {
        return 0;
    }
    TrailSample *last = trail->first;
    while (last->next) {
        last = last->next;
    }
    Vector *newest = last->points;
    if (trail->unit->kind == CHAR_MARUB) {
        trail_marub_meshes_queue(trail);
    }
    // alpha ramps up over this many sprites. the actual sprite count depends on
    // the span length
    float along_full = (float)((trail->count - 2) * trail->span_points);
    int point_count = trail->points_each;
    D3DTexture *texture = trail->texture;
    if (along_full <= 0.0F) {
        return 1;
    }
    EffectVertex *vertex = trail->vertices;
    EffectVertex *start = vertex;
    for (int v = 0; v < point_count; v++) {
        float along = 0.0F;
        int sprites = 0;
        int n = 0;
        CurveSpan curve;
        Vector color;
        Vector placed;
        float length;
        int span_points;
        float rise;
        int k;
        for (TrailSample *sample = trail->first; sample;
             sample = sample->next) {
            last = sample;
            vector_copy3(&curve.points[3], &sample->points[v]);
            if (trail->unit->kind == CHAR_MARUB) {
                vector_set(&sample->color, 182.0F, 73.0F, 59.0F, 128.0F);
            }
            vector_copy(&color, &sample->color);
            if (n > 2) {
                length = sqrt(vector_distance_squared_inline(&curve.points[2],
                                                             &curve.points[1]));
                span_points = trail_span_points(length);
                for (k = 0; k < span_points; k++) {
                    rise = 1.0F / along_full * along;
                    curve.t = (float)k / (float)span_points;
                    catmull_rom_point(&curve.point, &curve.points[0],
                                      &curve.points[1], &curve.points[2],
                                      &curve.points[3], curve.t);
                    color.w = trail->unit->alpha * rise * 255.0F;
                    point_level_toward_camera(&placed, &curve.point, &newest[v],
                                              SPRITE_LIFT);
                    vertex->x = placed.x;
                    vertex->y = placed.y;
                    vertex->z = placed.z;
                    vertex->color =
                        D3DCOLOR_ARGB((unsigned int)FLOAT_WORD(color.w),
                                      (unsigned int)FLOAT_WORD(color.x),
                                      (unsigned int)FLOAT_WORD(color.y),
                                      (unsigned int)FLOAT_WORD(color.z));
                    vertex->v = 0.0F;
                    vertex->u = 1.0F - rise;
                    vertex++;
                    sprites++;
                    along += 1.0F;
                }
            }
            vector_copy3(&curve.points[0], &curve.points[1]);
            vector_copy3(&curve.points[1], &curve.points[2]);
            vector_copy3(&curve.points[2], &curve.points[3]);
            n++;
        }
        length = sqrt(
            vector_distance_squared_inline(&curve.points[2], &curve.points[1]));
        span_points = trail_span_points(length);
        for (k = 0; k <= span_points; k++) {
            rise = 1.0F / along_full * along;
            curve.t = (float)k / (float)span_points;
            catmull_rom_point(&curve.point, &curve.points[0], &curve.points[1],
                              &curve.points[2], &curve.points[3], curve.t);
            color.w = trail->unit->alpha * rise * 255.0F;
            point_level_toward_camera(&placed, &curve.point, &newest[v],
                                      SPRITE_LIFT);
            vertex->x = placed.x;
            vertex->y = placed.y;
            vertex->z = placed.z;
            vertex->color = D3DCOLOR_ARGB((unsigned int)FLOAT_WORD(color.w),
                                          (unsigned int)FLOAT_WORD(color.x),
                                          (unsigned int)FLOAT_WORD(color.y),
                                          (unsigned int)FLOAT_WORD(color.z));
            vertex->v = 0.0F;
            vertex->u = 1.0F - rise;
            vertex++;
            sprites++;
            along += 1.0F;
        }
        matrix_push_base_inline();
        matrix_product(&matrix_current, &matrix_current, &camera_matrices.view);
        Vector seen;
        matrix_transform_point(&matrix_current, &seen.x, &curve.point.x);
        matrix_stack_pop();
        VertexDraw *draw = &last->draws[v];
        // @bug arithmetic: each draw omits one sprite. the next draw starts
        // with the one left over, skipping its own penultimate sprite. the
        // final sprite never appears
        draw->count = sprites - 1;
        draw->vertices = start;
        draw->matrix = &matrix_base;
        draw->texture = texture;
        draw->blend_mode = BLEND_MODE_ADD_ALPHA;
        draw->combiner = COMBINER_TEXTURE;
        draw->depth_test = 1;
        draw->blend_op = BLEND_OP_ADD;
        DrawItem item;
        item.argument = (DrawArgument)draw;
        item.function = DRAW_CALLBACK(vertex_point_sprites_draw);
        item.key.depth = seen.z;
        draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_FAR_FIRST);
        start = vertex - 1;
    }
    return 1;
}

// queue two meshes at part 2 of CHAR_MARUB
void trail_marub_meshes_queue(Trail *trail)
{
    matrix_load_at(&trail->unit->matrices[0], trail->unit->position);
    matrix_product(&matrix_current,
                   &trail->unit->matrices[UNIT_OWN_MATRICES + 2],
                   &matrix_current);
    __declspec(align(16)) Matrix matrix;
    matrix_copy_inline(&matrix, &matrix_current);
    mesh_queue(trail->unit->model, 0, 0x6f, &matrix, 1.0F, DRAW_GROUP_FRAME);
    mesh_queue(trail->unit->model, 0, 0x6e, &matrix, 1.0F, DRAW_GROUP_FRAME);
}

// with COMBINER_TEXTURE_4X this grey triples the brightness of the screen copy
#define HAZE_GREY 0xc8

int trail_haze_queue(Trail *trail)
{
    float along = 0.0F;
    if (trail->count < 1) {
        return 0;
    }
    if (!trail->first) {
        return 0;
    }
    if (system_state.unk_f4) {
        return 0;
    }
    matrix_push_base();
    matrix_product(&matrix_current, &matrix_current, &camera_matrices.view);
    matrix_product(&matrix_current, &matrix_current,
                   &camera_matrices.plain_projection);
    __declspec(align(16)) Matrix screen;
    matrix_current_get(&screen);
    matrix_pop(1);
    float along_end = (float)((trail->count - 2) * trail->span_points);
    if (along_end <= 0.0F) {
        return 1;
    }
    int pairs = trail->points_each / 2;
    EffectVertex *vertex = trail->vertices;
    int middle = trail->count / 2 + 1;
    TrailSample *last;
    Vector points[2];
    Vector seen;
    // slide each pair back up to half a sample spacing as it fades. keeping the
    // texture coordinates fixed shifts the background inside the strip
    for (int p = 0; p < pairs; p++) {
        along = 0.0F;
        // @hack redundant: preserve the volatile counter writes even though the
        // draw count comes from along
        volatile float strip_points = 0.0F;
        Vector before[2];
        int n = 0;
        for (TrailSample *sample = trail->first; sample;
             sample = sample->next) {
            last = sample;
            Vector *pair = &sample->points[p * 2];
            Vector ends[2];
            vector_copy3(&ends[0], &pair[0]);
            vector_copy3(&ends[1], &pair[1]);
            // @hack type: keep alpha in the fourth component of a Vector
            Vector color;
            color.w = 255.0F;
            if (n > 0) {
                Vector spacing;
                Vector stride;
                Vector shift;
                Vector sides[2];
                vector_subtract(&spacing, &ends[0], &before[0]);
                float spread;
                if (n < middle) {
                    spread = -((middle - n) * 0.4F);
                } else {
                    spread = (n - middle) * 0.4F;
                }
                if (n == 1) {
                    float bend =
                        sample->age < 0 ? sample->age * spread : spread * 0.0F;
                    vector_scale(&shift, &spacing, bend);
                }
                // @hack redundant: sample age cannot be negative. the zero
                // shift below overwrites the second sample offset
                if (sample->age < 0) {
                    vector_scale(&shift, &spacing, sample->age * spread);
                    vector_add(&sides[0], &ends[0], &shift);
                    vector_add(&sides[1], &ends[1], &shift);
                } else {
                    vector_scale(&shift, &spacing, spread * 0.0F);
                    vector_add(&sides[0], &ends[0], &shift);
                    vector_add(&sides[1], &ends[1], &shift);
                    Vector half_back;
                    vector_scale(&half_back, &spacing, -0.5F);
                    float rise = sample->age * (1.0F / HAZE_SAMPLE_LIFE);
                    Vector lifts[2];
                    vector_scale(&lifts[0], &half_back, rise);
                    vector_scale(&lifts[1], &half_back, rise);
                    vector_add(&sides[0], &sides[0], &lifts[0]);
                    vector_add(&sides[1], &sides[1], &lifts[1]);
                    color.w = (1.0F - rise) * sample->color.w;
                }
                for (int k = 0; k < trail->span_points; k++) {
                    float u2 = 1.0F / along_end * along;
                    vector_scale(&stride, &spacing,
                                 (float)k / (float)trail->span_points);
                    Vector place;
                    vector_add(&place, &sides[0], &stride);
                    vertex->x = place.x;
                    vertex->y = place.y;
                    vertex->z = place.z;
                    vertex->color =
                        D3DCOLOR_ARGB((unsigned int)FLOAT_WORD(color.w),
                                      HAZE_GREY, HAZE_GREY, HAZE_GREY);
                    vector_add(&points[0], &ends[0], &stride);
                    point_transform_inline(&seen.x, &points[0].x, &screen);
                    vector_scale_all(&seen, &seen, 1.0F / seen.w);
                    vertex->u = (seen.x + 1.0F) * 0.5F;
                    vertex->u1 = u2;
                    vertex->v = 1.0F - (seen.y + 1.0F) * 0.5F;
                    vertex->v1 = 0.0F;
                    vertex++;
                    vector_add(&place, &sides[1], &stride);
                    vertex->x = place.x;
                    vertex->y = place.y;
                    vertex->z = place.z;
                    vertex->color =
                        D3DCOLOR_ARGB((unsigned int)FLOAT_WORD(color.w),
                                      HAZE_GREY, HAZE_GREY, HAZE_GREY);
                    vector_add(&points[1], &ends[1], &stride);
                    point_transform_by(&seen.x, &screen, &points[1].x);
                    vector_scale_all(&seen, &seen, 1.0F / seen.w);
                    vertex->u = (seen.x + 1.0F) * 0.5F;
                    vertex->v = 1.0F - (seen.y + 1.0F) * 0.5F;
                    vertex->v1 = 1.0F;
                    vertex->u1 = u2;
                    vertex++;
                    strip_points += 1.0F;
                    along += 1.0F;
                }
                strip_points = 1.0F;
            }
            vector_copy3(&before[0], &ends[0]);
            vector_copy3(&before[1], &ends[1]);
            n++;
        }
    }
    point_transform_inline(&seen.x, &points[0].x, &camera_matrices.view);
    // a full trail writes 16 vertex pairs. the mask ends at pair 13, so submit
    // 24 triangles and leave the last six vertices unused
    last->previous->draws[0].count = (int)(along + 8.0F);
    last->previous->draws[0].vertices = trail->vertices;
    last->previous->draws[0].matrix = &matrix_base;
    last->previous->draws[0].texture = trail->texture;
    last->previous->draws[0].alpha_texture = trail->second_texture;
    last->previous->draws[0].blend_mode = BLEND_MODE_ALPHA;
    last->previous->draws[0].combiner = COMBINER_TEXTURE_4X;
    last->previous->draws[0].depth_test = 0;
    last->previous->draws[0].blend_op = BLEND_OP_ADD;
    DrawItem item;
    item.argument = (DrawArgument)&last->previous->draws[0];
    item.function = DRAW_CALLBACK(vertex_strip_draw);
    item.key.depth = seen.z;
    draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_FAR_FIRST);
    return 1;
}
