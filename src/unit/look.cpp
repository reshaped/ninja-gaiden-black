#include <math.h>
#include "character/info.h"
#include "character/look.h"
#include "file/pack.h"
#include "game/frame.h"
#include "game/play.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/mesh.h"
#include "model/model.h"
#include "motion/turn.h"
#include "unit/look_limits.h"
#include "unit/unit.h"

// full distance along the ray from zero to the requested tilt and turn
#define LIMIT_WHOLE_WAY 0x400
// minimum target distance from the parent part
#define KEEP_OFF_DISTANCE 0.5F

PartLook *part_look_begin(Unit *unit, unsigned short index, int part);
void part_look_move(Unit *unit, PartLook *look);
void part_look_keep_off(Unit *unit, PartLook *look);
void part_look_angles(Unit *unit, PartLook *look);
void part_look_limit(PartLook *look);
void part_look_turn(Unit *unit, PartLook *look);

static inline void matrix_rotate_zyx_radians(const float *angles)
{
    matrix_rotate_z_radians(angles[2]);
    matrix_rotate_y_radians(angles[1]);
    matrix_rotate_x_radians(angles[0]);
}
// focus entry in the model tree
//
// @hack spelling: wrap a single call to model_tree_entry
static inline PartTreeEntry *model_marked_entry(Model *model)
{
    return model_tree_entry(model, PART_TREE_FOCUS);
}
// model points, or null if the file or point list is missing
static inline ModelPointTable *model_look_points(Model *model)
{
    ModelFile *file = model->file;
    if (!file) {
        return 0;
    }
    Pack *extras = pack_child(&file->pack, MODEL_SECTION_EXTRAS);
    if (!extras) {
        return 0;
    }
    return (ModelPointTable *)pack_child(extras, MODEL_EXTRA_POINTS);
}

// matrix at the start of this look update
Matrix part_look_matrix;

PartLook part_looks[CHARACTERS][PART_LOOKS];

void part_looks_reset(unsigned char record)
{
    // @hack spelling: advance look alongside i instead of indexing
    PartLook *look = part_looks[record];
    for (int i = 0; i < PART_LOOKS; i++, look++) {
        look->mode = LOOK_FOLLOW;
        look->tilt_last = 0;
        look->turn_last = 0;
        look->tilt = 0;
        look->turn = 0;
        floats4_set(look->slide_to, 0.0F, 1.0F, 0.0F, 1.0F);
        floats4_set(look->target_floats, 0.0F, 1.0F, 0.0F, 1.0F);
        look->slide_time = 0.0F;
        look->slide_left = 0.0F;
    }
}

// without limits, aim one unit ahead. otherwise LOOK_POINT copies the three
// target coordinates and LOOK_UNIT tracks the other unit's model. an empty unit
// slot falls back to the LOOK_NOTHING rest pose
void part_look_target(float *to, Unit *unit, PartLook *look)
{
    if (!look->limits) {
        matrix_push(&part_look_matrix);
        Vector ahead = {0.0F, 0.0F, 1.0F, 1.0F};
        point_transform_inline(to, &ahead.x, &matrix_current);
        matrix_pop(1);
        return;
    }
    LookTarget *target = &character_infos[unit->record].look;
    unsigned char kind = target->kind;
    // @hack spelling: retry as LOOK_NOTHING for a free unit instead of checking
    // before the switch
    for (;;) {
        switch (kind) {
        case LOOK_NOTHING:
            switch (look->limits->kind) {
            case LOOK_REST_LEVEL: {
                matrix_push(&part_look_matrix);
                // @hack redundant: copy the entire origin just for its y
                // coordinate
                Vector origin;
                floats3_copy(&origin.x, &matrix_current.m[12]);
                // @hack spelling: expand matrix_current_point_ahead and set the
                // point before rotating instead of calling it afterward
                Vector ahead = {0.0F, 0.0F, 1.0F, 1.0F};
                matrix_rotate_zyx_radians(
                    model_mesh(unit->model, look->part)->angles);
                point_transform_inline(&ahead.x, &ahead.x, &matrix_current);
                to[0] = ahead.x;
                to[1] = origin.y;
                to[2] = ahead.z;
                matrix_pop(1);
                return;
            }
            case LOOK_REST_AHEAD: {
                matrix_push(&part_look_matrix);
                Vector ahead = {0.0F, 0.0F, 1.0F, 1.0F};
                matrix_rotate_zyx_radians(
                    model_mesh(unit->model, look->part)->angles);
                point_transform_inline(to, &ahead.x, &matrix_current);
                matrix_pop(1);
                return;
            }
            }
            return;
        case LOOK_UNIT: {
            Unit *other = &units[target->unit];
            int part = 0;
            if (other->family == UNIT_NO_FAMILY) {
                kind = LOOK_NOTHING;
                continue;
            }
            // aim at the model's first point in its part's local space. fall
            // back to the focus part if the point or its part is missing
            Vector offset = {0.0F, 0.0F, 0.0F, 1.0F};
            Model *model = other->model;
            if (model) {
                ModelPointTable *points = model_look_points(model);
                if (points) {
                    floats3_copy(&offset.x, points->points[0].position);
                    part = points->points[0].part;
                }
                if (!points || part < 0) {
                    PartTreeEntry *entry = model_marked_entry(model);
                    if (entry) {
                        part = entry->children[0];
                    } else {
                        part = 0;
                    }
                }
            }
            matrix_push(0);
            matrix_load_at(other->matrices, other->position);
            matrix_product(&matrix_current,
                           &other->matrices[UNIT_OWN_MATRICES + part],
                           &matrix_current);
            point_transform_inline(to, &offset.x, &matrix_current);
            matrix_pop(1);
            return;
        }
        case LOOK_POINT:
            floats3_copy(to, target->position);
            return;
        default:
            return;
        }
    }
}

void part_look_step(Unit *unit, int part, int index)
{
    PartLook *look = part_look_begin(unit, index, part);
    if (!world_paused) {
        part_look_move(unit, look);
        part_look_keep_off(unit, look);
        part_look_angles(unit, look);
        part_look_limit(look);
    }
    part_look_turn(unit, look);
}

// initialize the selected look at the current matrix
PartLook *part_look_begin(Unit *unit, unsigned short index, int part)
{
    PartLook *look = &part_looks[unit->record][index];
    look->part = part;
    look->parent = model_tree_entry_inline(unit->model, part)->parent;
    look->index = index;
    matrix_current_get(&part_look_matrix);
    floats3_copy(look->origin_floats, &matrix_current.m[12]);
    ModelFile *file = unit->file;
    LookLimits *limits;
    if (file) {
        limits =
            (LookLimits *)pack_entry(&file->pack, UNIT_OWN_FILE_LOOK_LIMITS);
        if (limits) {
            limits += index;
        }
    } else {
        limits = 0;
    }
    look->limits = limits;
    return look;
}

// both slide modes interpolate between endpoints as frame_step consumes
// slide_left. LOOK_FOLLOW tracks the current target. clamp excessive turns to
// the angular limit and place the target one unit from the origin
void part_look_move(Unit *unit, PartLook *look)
{
    switch (look->mode) {
    case LOOK_SLIDE:
    case LOOK_SLIDE_2: {
        if (frame_step >= look->slide_left || frame_step >= look->slide_time) {
            floats3_copy(look->target_floats, look->slide_to);
            look->slide_left = 0.0F;
            return;
        }
        look->slide_left -= frame_step;
        float left = look->slide_left / look->slide_time;
        // @hack spelling: copy the sum from way instead of adding directly into
        // target_floats
        Vector way;
        floats3_subtract(&way.x, look->slide_from, look->slide_to);
        vector_scale(&way, &way, left);
        floats3_add(&way.x, look->slide_to, &way.x);
        floats3_copy(look->target_floats, &way.x);
        break;
    }
    case LOOK_FOLLOW: {
        Vector placed;
        part_look_target(&placed.x, unit, look);
        matrix_push(&part_look_matrix);
        int limit = ANGLE_TURN;
        if (look->limits) {
            matrix_rotate_zyx_radians(
                model_mesh(unit->model, look->part)->angles);
            limit = look->limits->limit;
        }
        matrix_rotate_y(look->turn_last);
        matrix_rotate_x(look->tilt_last);
        Vector ahead;
        matrix_current_point_ahead(&ahead, 1.0F);
        floats3_subtract(&ahead.x, &ahead.x, look->origin_floats);
        Vector to;
        Vector axis;
        floats3_subtract(&to.x, &placed.x, look->origin_floats);
        if (limit < vector_angle_units(&ahead, &to)) {
            vector_normalize(&to, &to);
            vector_normalize(&ahead, &ahead);
            vector_cross_inline(&axis, &ahead, &to);
            vector_normalize(&axis, &axis);
            matrix_load_base();
            matrix_rotate_axis_inline(&axis.x, limit);
            point_transform_inline(&to.x, &ahead.x, &matrix_current);
            floats3_add(&placed.x, look->origin_floats, &to.x);
        }
        matrix_pop(1);
        floats3_copy(look->target_floats, &placed.x);
        break;
    }
    }
}

// maintain KEEP_OFF_DISTANCE from the parent part unless the two points
// coincide
void part_look_keep_off(Unit *unit, PartLook *look)
{
    Vector *parent_point = &unit->points[look->parent];
    Vector offset;
    floats3_subtract(&offset.x, &look->target.x, &parent_point->x);
    float length = sqrt(vector_dot_inline(&offset, &offset));
    // @hack spelling: put constants first instead of testing length <
    // KEEP_OFF_DISTANCE && length != 0.0F
    if (KEEP_OFF_DISTANCE > length && 0.0F != length) {
        vector_scale(&offset, &offset, KEEP_OFF_DISTANCE / length);
        floats3_add(&look->target.x, &parent_point->x, &offset.x);
    }
}

// measure tilt and turn from the part's +z axis to the target. only apply the
// part's own angles when limits exist
void part_look_angles(Unit *unit, PartLook *look)
{
    matrix_push(&part_look_matrix);
    // @hack spelling: expand matrix_current_point_ahead and set the point
    // before rotating instead of calling it afterward
    Vector ahead;
    ahead.x = ahead.y = 0.0F;
    ahead.z = ahead.w = 1.0F;
    if (look->limits) {
        matrix_rotate_zyx_radians(model_mesh(unit->model, look->part)->angles);
    }
    point_transform_inline(&ahead.x, &ahead.x, &matrix_current);
    floats3_subtract(&ahead.x, &ahead.x, &look->origin.x);
    Vector to;
    floats3_subtract(&to.x, &look->target.x, &look->origin.x);
    // @hack redundant: matrix_turn_and_tilt only reads the matrix, so passing
    // &matrix_current would avoid a copy
    __declspec(align(16)) Matrix matrix;
    matrix_current_get(&matrix);
    float tilt, turn;
    matrix_turn_and_tilt(&tilt, &turn, &ahead, &to, &matrix);
    look->tilt = angle_from_radians(tilt);
    look->turn = angle_from_radians(turn);
    matrix_pop(1);
}

// clamp tilt and turn to the boundary along a ray from (0, 0). skip looks
// without limits
void part_look_limit(PartLook *look)
{
    if (!look->limits) {
        return;
    }
    // @hack spelling: advance corner with a countdown instead of indexing
    // corners in ascending order
    const LookCorner *corner = look->limits->corners;
    int tilt = look->tilt;
    int turn = look->turn;
    if (tilt > ANGLE_HALF_TURN) {
        tilt -= ANGLE_TURN;
    }
    if (turn > ANGLE_HALF_TURN) {
        turn -= ANGLE_TURN;
    }
    int least = LIMIT_WHOLE_WAY;
    for (int i = LOOK_EDGES; i != 0; i--, corner++) {
        int edge_tilt = corner[0].tilt - corner[1].tilt;
        int edge_turn = corner[0].turn - corner[1].turn;
        int cross = (edge_tilt * turn - edge_turn * tilt) / LIMIT_WHOLE_WAY;
        if (cross != 0) {
            int at = (corner[0].turn * edge_tilt - corner[0].tilt * edge_turn) /
                     cross;
            if (at > 0 && at < LIMIT_WHOLE_WAY && least > at) {
                least = at;
            }
        }
    }
    // @hack redundant: the loop guarantees least > 0
    if (least > 0 && least < LIMIT_WHOLE_WAY) {
        look->tilt = least * tilt / LIMIT_WHOLE_WAY;
        look->turn = least * turn / LIMIT_WHOLE_WAY;
    }
}

// apply the part's angles if limits exist, then apply and save the new turn and
// tilt
void part_look_turn(Unit *unit, PartLook *look)
{
    // @hack redundant: unused Vector
    Vector unused = {0};
    matrix_load(&part_look_matrix);
    if (look->limits) {
        matrix_rotate_zyx_radians(model_mesh(unit->model, look->part)->angles);
    }
    matrix_rotate_y(look->turn);
    matrix_rotate_x(look->tilt);
    look->tilt_last = look->tilt;
    look->turn_last = look->turn;
}
