// camera-facing trail bands and blade clashes

#include <d3d8types.h>
#include "camera/view.h"
#include "effect/trail.h"
#include "math/curve.h"
#include "math/float_word.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "render/vertex.h"
#include "render/vertex_draw.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// @hack link: forcing unit_trail_find inline changes inlining in
// unit_trail_clash_end and parry_effect_start
static inline Trail *unit_trail_find_unforced(Unit *unit, unsigned short kind)
{
    unsigned short index;
    return trail_find(&index, unit, kind, 0, 1);
}

static inline void unit_trail_clash_end(Unit *unit, unsigned short kind)
{
    Trail *trail = unit_trail_find_unforced(unit, kind);
    if (trail) {
        trail->clash = 0;
        trail->clash_unit = 0;
    }
}

int trail_bands_queue(Trail *trail)
{
    // @hack redundant: only the first two entries of side_v and corners are
    // read
    float side_v[4] = {0.0F, 1.0F, 1.0F, 0.0F};
    Vector segment;
    Vector to_camera;
    Vector across;
    Vector up;
    Vector placed;
    __declspec(align(16)) Matrix axes;
    int k;
    float progress;
    // the first two corners lie on opposite sides of curve.point
    Vector corners[4] = {{0.0F, 1.0F, 0.0F, 1.0F},
                         {0.0F, -1.0F, 0.0F, 1.0F},
                         {1.0F, 1.0F, 0.0F, 1.0F},
                         {1.0F, -1.0F, 0.0F, 1.0F}};
    if (trail->count <= 2) {
        return 0;
    }
    if (!trail->first) {
        return 0;
    }
    // start the band at the second oldest sample
    float along_end = (float)((trail->count - 2) * trail->span_points);
    int point_count = trail->points_each;
    D3DTexture *texture = trail->texture;
    if (along_end <= 0.0F) {
        return 1;
    }
    EffectVertex *vertex = trail->vertices;
    for (int point = 0; point < point_count; point++) {
        float along = 0.0F;
        int vertex_count = 0;
        int taken = 0;
        CurveSpan curve;
        Vector previous;
        Vector color;
        TrailSample *newest;
        // interpolate between the middle two of the last four samples
        for (TrailSample *sample = trail->first; sample;
             sample = sample->next) {
            newest = sample;
            vector_copy3(&previous, &curve.points[1]);
            vector_copy3(&curve.points[3], &sample->points[point]);
            vector_copy(&color, &sample->color);
            if (taken > 2) {
                for (k = 1; k <= trail->span_points; k++) {
                    progress = along / along_end;
                    curve.t = (float)k / (float)trail->span_points;
                    catmull_rom_point(&curve.point, &curve.points[0],
                                      &curve.points[1], &curve.points[2],
                                      &curve.points[3], curve.t);
                    float alpha = trail_unit(trail)->alpha * progress;
                    color.w = alpha * 255.0F;
                    vector_subtract(&segment, &curve.point, &previous);
                    vector_subtract(&to_camera, &camera.position, &previous);
                    vector_cross_inline(&across, &segment, &to_camera);
                    float width = trail->band_half_width;
                    vector_set_length(&across, &across, width);
                    vector_cross_inline(&up, &across, &segment);
                    vector_normalize(&up, &up);
                    axes.m[0] = segment.x;
                    axes.m[1] = segment.y;
                    axes.m[2] = segment.z;
                    axes.m[4] = across.x;
                    axes.m[5] = across.y;
                    axes.m[6] = across.z;
                    axes.m[8] = up.x;
                    axes.m[9] = up.y;
                    axes.m[10] = up.z;
                    floats3_copy(&axes.m[12], &curve.point.x);
                    for (int side = 0; side < 2; side++) {
                        point_transform_inline(&placed.x, &corners[side].x,
                                               &axes);
                        vertex->x = placed.x;
                        vertex->y = placed.y;
                        vertex->z = placed.z;
                        vertex->color =
                            D3DCOLOR_ARGB((unsigned int)FLOAT_WORD(color.w),
                                          (unsigned int)FLOAT_WORD(color.x),
                                          (unsigned int)FLOAT_WORD(color.y),
                                          (unsigned int)FLOAT_WORD(color.z));
                        vertex->u = vertex->u1 = progress;
                        vertex->v = vertex->v1 = side_v[side];
                        vertex++;
                        vertex_count++;
                    }
                    along += 1.0F;
                    vector_copy3(&previous, &curve.point);
                }
            }
            vector_copy3(&curve.points[0], &curve.points[1]);
            vector_copy3(&curve.points[1], &curve.points[2]);
            vector_copy3(&curve.points[2], &curve.points[3]);
            taken++;
        }
        // repeat the newest sample to close the last span
        vector_copy3(&previous, &curve.points[1]);
        for (k = 1; k <= trail->span_points; k++) {
            progress = along / along_end;
            curve.t = (float)k / (float)trail->span_points;
            catmull_rom_point(&curve.point, &curve.points[0], &curve.points[1],
                              &curve.points[2], &curve.points[3], curve.t);
            float alpha = trail_unit(trail)->alpha * progress;
            color.w = alpha * 255.0F;
            vector_subtract(&segment, &curve.point, &previous);
            vector_subtract(&to_camera, &camera.position, &previous);
            vector_cross_inline(&across, &segment, &to_camera);
            float width = trail->band_half_width;
            vector_set_length(&across, &across, width);
            vector_cross_inline(&up, &across, &segment);
            vector_normalize(&up, &up);
            axes.m[0] = segment.x;
            axes.m[1] = segment.y;
            axes.m[2] = segment.z;
            axes.m[4] = across.x;
            axes.m[5] = across.y;
            axes.m[6] = across.z;
            axes.m[8] = up.x;
            axes.m[9] = up.y;
            axes.m[10] = up.z;
            floats3_copy(&axes.m[12], &curve.point.x);
            for (int side = 0; side < 2; side++) {
                point_transform_inline(&placed.x, &corners[side].x, &axes);
                vertex->x = placed.x;
                vertex->y = placed.y;
                vertex->z = placed.z;
                vertex->color =
                    D3DCOLOR_ARGB((unsigned int)FLOAT_WORD(color.w),
                                  (unsigned int)FLOAT_WORD(color.x),
                                  (unsigned int)FLOAT_WORD(color.y),
                                  (unsigned int)FLOAT_WORD(color.z));
                vertex->u = vertex->u1 = progress;
                vertex->v = vertex->v1 = side_v[side];
                vertex++;
                vertex_count++;
            }
            along += 1.0F;
            // @bug logic: previous stays at the start of the final span. the
            // band follows the chord instead of the local tangent
        }
        Vector seen;
        point_transform_inline(&seen.x, &curve.point.x, &camera_matrices.view);
        VertexDraw *draw = &newest->draws[point];
        draw->count = vertex_count - 2;
        // @bug logic: every band draws from the start of the buffer. callers
        // only request one band per trail, so the offset is always zero
        draw->vertices = trail->vertices;
        draw->matrix = &matrix_base;
        draw->texture = texture;
        draw->alpha_texture = 0;
        draw->blend_mode = BLEND_MODE_ADD_ALPHA;
        draw->combiner = COMBINER_TEXTURE;
        draw->depth_test = 1;
        draw->blend_op = BLEND_OP_ADD;
        DrawItem item;
        item.argument = (DrawArgument)draw;
        item.function = DRAW_CALLBACK(vertex_strip_draw);
        item.key.depth = seen.z;
        draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_FAR_FIRST);
    }
    return 1;
}

void unit_trails_clash_end(Unit *unit)
{
    // only items have these trail kinds
    switch (unit->kind) {
    case ITEM_KATANA:
    case ITEM_AMY_GUN:
    case ITEM_NINJATOU:
    case ITEM_SAI:
    case ITEM_ONO:
    case ITEM_G_FL:
    case ITEM_HAMMER:
    case ITEM_SPEAR:
    case ITEM_DO_SW:
    // @bug logic: ITEM_MCHAK has the three trails of ITEM_NCHAK and no
    // TRAIL_BLADE. its trails never enter a clash
    case ITEM_MCHAK:
    case ITEM_MU_SW:
    case ITEM_SD_SW:
    case ITEM_SM_SW:
    case ITEM_SAMY_GUN:
    case ITEM_ZANBA:
    case ITEM_S_SPR:
    case ITEM_JYONINTO:
    case ITEM_SKATA:
    case ITEM_BOKU:
    case ITEM_YOTO:
    case ITEM_KOKU:
    case ITEM_SABER:
    case ITEM_YOTO2:
    case ITEM_SSABE:
    case ITEM_KUROTO:
    case ITEM_ROD:
    case ITEM_D_AX:
    case ITEM_ROD2:
    case ITEM_ROD3:
    case ITEM_HANINTO:
    case ITEM_M_A_GUN:
    case ITEM_E_KATA:
    case ITEM_E_HAMMER:
    case ITEM_E_ZANBA:
    case ITEM_E_SKATA:
    case ITEM_E_BOKU:
    case ITEM_E_YOTO:
    case ITEM_E_KOKU:
    case ITEM_E_SABER:
    case ITEM_E_YOTO2:
    case ITEM_E_SSABE:
    case ITEM_E_ROD:
    case ITEM_E_ROD2:
    case ITEM_E_ROD3:
    case ITEM_E_HAMMER2:
    case ITEM_E_ZANBA2:
    case ITEM_E_ZANBA3:
    case ITEM_AKATOU:
    case ITEM_GINTOU:
    case ITEM_YOTO_1:
    case ITEM_YOTO_3:
        unit_trail_clash_end(unit, TRAIL_BLADE);
        break;
    case ITEM_NCHAK:
    case ITEM_FLAIL:
    case ITEM_E_NCHAK:
    case ITEM_E_FLAIL:
    case ITEM_E_FLAIL2:
        unit_trail_clash_end(unit, TRAIL_BOTH_ENDS);
        unit_trail_clash_end(unit, TRAIL_FIRST_PART);
        unit_trail_clash_end(unit, TRAIL_SECOND_PART);
        break;
    }
}
