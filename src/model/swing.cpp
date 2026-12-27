#include <float.h>
#include <math.h>
#include "file/pack.h"
#include "game/play.h"
#include "math/angle.h"
#include "math/float.h"
#include "math/geometry.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "model/node_command.h"
#include "model/shape.h"
#include "unit/unit.h"

// a hinge's angles and speeds are in radians, its speeds a move
#define HINGE_START (-TURN_RADIANS / 8)
#define HINGE_REACH 0.5F // from the hinge down to its point
#define HINGE_FALL 0.032666668F // what each move adds to its speed
#define HINGE_SPEED_KEPT 0.4F // by the next move
#define HINGE_ANGLE_MAX (-0.4F)
// the first step of a kick discards all speed. each later step retains this
// much more
#define KICK_SPEED_KEPT_PER_MOVE 0.2F
#define KICK_PUSH 0.16333334F

#define PENDULUM_LENGTH 1.0F
#define PENDULUM_VELOCITY_KEPT 0.9F
#define PENDULUM_FALL 0.049000002F

// the parts whose capsules a hinge stays out of, and by how much
#define CLEARED_PART_A 6
#define CLEARED_PART_B 12
#define CLEARANCE 0.05F

NodeSwing node_swings[NODE_SWINGS];

float unit_hinge_clearance_angle(Unit *unit);
void capsule_ends(Vector *from, Vector *to, const AxisCapsule *capsule);

// return the node's swing, or null. a null node finds a free swing
static inline NodeSwing *node_swing_find(ModelNode *node)
{
    NodeSwing *swing = node_swings;
    for (int i = NODE_SWINGS; i; i--, swing++) {
        if (swing->node == node) {
            return swing;
        }
    }
    return 0;
}

// duplicate of segment_distance with nearest last
//
// @hack link: the linker folds both copies but keeps segment_pair_distance
// distinct from segments_distance in cloth.cpp
float segment_distance_nearest_last(const Vector *point, const Vector *start,
                                    const Vector *end, Vector *nearest)
{
    Vector scratch;
    Vector along;
    Vector offset;
    Vector *to = nearest ? nearest : &scratch;
    along.x = end->x - start->x;
    along.y = end->y - start->y;
    along.z = end->z - start->z;
    offset.x = point->x - start->x;
    offset.y = point->y - start->y;
    offset.z = point->z - start->z;
    float length_squared = vector_dot_inline(&along, &along);
    if (length_squared == 0.0F) {
        vector_copy3(to, start);
    } else {
        float t = vector_dot_inline(&along, &offset) / length_squared;
        if (t <= 0.0F) {
            vector_copy3(to, start);
        } else if (t >= 1.0F) {
            vector_copy3(to, end);
        } else {
            vector_scale(to, &along, t);
            vector_add(to, to, start);
        }
    }
    return vector_distance(to, point);
}

float segment_distance(const Vector *point, Vector *nearest,
                       const Vector *start, const Vector *end)
{
    Vector scratch;
    Vector along;
    Vector offset;
    Vector *to = nearest ? nearest : &scratch;
    along.x = end->x - start->x;
    along.y = end->y - start->y;
    along.z = end->z - start->z;
    offset.x = point->x - start->x;
    offset.y = point->y - start->y;
    offset.z = point->z - start->z;
    float length_squared = vector_dot_inline(&along, &along);
    if (length_squared == 0.0F) {
        vector_copy3(to, start);
    } else {
        float t = vector_dot_inline(&along, &offset) / length_squared;
        if (t <= 0.0F) {
            vector_copy3(to, start);
        } else if (t >= 1.0F) {
            vector_copy3(to, end);
        } else {
            vector_scale(to, &along, t);
            vector_add(to, to, start);
        }
    }
    return vector_distance(to, point);
}

// estimate segment distance and optionally write the closest points. parallel
// segments return FLT_MAX without writing either
float segment_pair_distance(const Vector *a_start, const Vector *a_end,
                            const Vector *b_start, const Vector *b_end,
                            Vector *a_nearest, Vector *b_nearest)
{
    Vector a_point;
    Vector b_point;
    float distance = 0.0F;
    Vector *to_a = a_nearest ? a_nearest : &a_point;
    Vector *to_b = b_nearest ? b_nearest : &b_point;
    Vector a_along;
    Vector b_along;
    Vector between;
    a_along.x = a_end->x - a_start->x;
    a_along.y = a_end->y - a_start->y;
    a_along.z = a_end->z - a_start->z;
    b_along.x = b_end->x - b_start->x;
    b_along.y = b_end->y - b_start->y;
    b_along.z = b_end->z - b_start->z;
    between.x = b_start->x - a_start->x;
    between.y = b_start->y - a_start->y;
    between.z = b_start->z - a_start->z;
    float aa = vector_dot_inline(&a_along, &a_along);
    float bb = vector_dot_inline(&b_along, &b_along);
    float ab = vector_dot_inline(&a_along, &b_along);
    float a_between = vector_dot_inline(&a_along, &between);
    float b_between = vector_dot_inline(&b_along, &between);
    float determinant = bb * aa - ab * ab;
    float determinant_size = ABS(determinant);
    if (determinant_size < PARALLEL_LIMIT) {
        return FLT_MAX;
    }
    // parameters of the closest points on the infinite lines
    float s = (a_between * bb - b_between * ab) * (1.0F / determinant);
    float t = (a_between * ab - b_between * aa) * (1.0F / determinant);
    // @hack type: s is compared with the double 1.0 as its upper bound although
    // 1.0F matches the float s
    if (s >= 0.0F && s <= 1.0 && t >= 0.0F && t <= 1.0F) {
        vector_scale(to_a, &a_along, s);
        vector_add(to_a, to_a, a_start);
        vector_scale(to_b, &b_along, t);
        vector_add(to_b, to_b, b_start);
        distance = vector_distance(to_a, to_b);
    } else {
        // clamp the farther overshoot to its endpoint, then project that
        // endpoint onto the other segment
        const Vector *a_bound = 0;
        const Vector *b_bound = 0;
        if (s <= 0.0F) {
            a_bound = a_start;
        } else if (s >= 1.0F) {
            a_bound = a_end;
        }
        if (t <= 0.0F) {
            b_bound = b_start;
        } else if (t >= 1.0F) {
            b_bound = b_end;
        }
        int a_keeps_end = 0;
        if (a_bound) {
            if (!b_bound) {
                a_keeps_end = 1;
            } else {
                float s_from_middle = s - 0.5F;
                float t_from_middle = t - 0.5F;
                if (ABS(s_from_middle) > ABS(t_from_middle)) {
                    a_keeps_end = 1;
                }
            }
        }
        // @bug logic: if the projection lands on an endpoint too, a closer
        // point inside the clamped segment can be missed. the overestimate lets
        // a hinge pass into a capsule
        if (a_keeps_end) {
            vector_copy3(to_a, a_bound);
            distance =
                segment_distance_nearest_last(to_a, b_start, b_end, to_b);
        } else if (b_bound) {
            vector_copy3(to_b, b_bound);
            distance =
                segment_distance_nearest_last(to_b, a_start, a_end, to_a);
        }
    }
    return distance;
}

void node_swing_start(NodeSwing *swing, ModelNode *node, short *style)
{
    swing->node = node;
    swing->style = *style;
    swing->kick = 0;
    // @bug uninitialized: the first step inherits speed, previous position and
    // pendulum motion from the previous occupant
    //
    // @hack spelling: test style through a reference to the stored copy
    const short &stored = swing->style;
    if (stored == MESH_SWING_PENDULUM) {
        return;
    }
    swing->angle = HINGE_START;
    Mesh *mesh = node->mesh;
    float *angles = mesh->angles;
    matrix_copy_inline(&swing->hinge, &matrix_base);
    matrix_rotate_z_radians_in(&swing->hinge, angles[AXIS_Z]);
    matrix_rotate_y_radians_in(&swing->hinge, angles[AXIS_Y]);
    matrix_rotate_x_radians_in(&swing->hinge, angles[AXIS_X]);
}

int node_swing_add(ModelNode *node, short *style)
{
    NodeSwing *swing = node_swing_find(0);
    if (!swing) {
        return 0;
    }
    node_swing_start(swing, node, style);
    return 1;
}

int node_swing_free(ModelNode *node)
{
    NodeSwing *swing = node_swing_find(node);
    if (!swing) {
        return 0;
    }
    swing->node = 0;
    return 1;
}

// on entry, the current matrix is at the node, turned by swing->hinge but not
// by swing->angle
void node_swing_hinge_move(NodeSwing *swing)
{
    Vector below = {0.0F, -HINGE_REACH, 0.0F, 1.0F};
    matrix_transform_point_from_to(&matrix_current, &below.x, &swing->point.x);
    Vector moved;
    vector_subtract(&moved, &swing->point, &swing->previous);
    vector_copy3(&swing->previous, &swing->point);
    // @bug logic: moved is in the world, and only the hinge's own turn is
    // undone here. the unit's facing then changes how a hinge swings
    Matrix inverse;
    matrix_inverse_rigid(&inverse, &swing->hinge);
    point_transform_inline(&moved.x, &moved.x, &inverse);
    // @hack redundant: moved scaled by 1, which changes only its unread w
    vector_scale(&moved, &moved, 1.0F);
    swing->speed -= moved.y;
    if (moved.z != 0.0F) {
        float cosine = cos(swing->angle);
        swing->speed -= ABS(cosine) * moved.z;
    }
    if (swing->kick) {
        swing->speed =
            ((NODE_SWING_KICK - swing->kick) * KICK_SPEED_KEPT_PER_MOVE) *
                swing->speed +
            KICK_PUSH;
        swing->kick--;
    }
    swing->speed += HINGE_FALL;
    // the cast wraps the angle to within a half turn either way
    swing->angle =
        angle_radians((short)angle_from_radians(swing->speed + swing->angle));
    if (swing->angle > HINGE_ANGLE_MAX) {
        swing->angle = HINGE_ANGLE_MAX;
    }
    swing->speed *= HINGE_SPEED_KEPT;
}

// bring point to `length` from centre, along the line between them
void point_set_distance(Vector *point, const Vector *centre, float length)
{
    Vector offset;
    vector_subtract(&offset, point, centre);
    float distance = vector_length(&offset);
    if (distance == 0.0F) {
        distance = ZERO_DISTANCE_DIVISOR;
    }
    vector_scale(&offset, &offset, (distance - length) / distance);
    vector_subtract(point, point, &offset);
}

// gravity pulls the point down as it trails the moving node
void node_swing_pendulum_step(NodeSwing *swing)
{
    Vector origin;
    matrix_transform_point(&matrix_current, &origin.x, &axis_w.x);
    Vector moved;
    moved.x = origin.x - swing->origin.x;
    moved.y = origin.y - swing->origin.y;
    moved.z = origin.z - swing->origin.z;
    vector_copy3(&swing->origin, &origin);
    vector_scale(&swing->velocity, &swing->velocity, PENDULUM_VELOCITY_KEPT);
    vector_add(&swing->velocity, &swing->velocity, &moved);
    swing->velocity.y += PENDULUM_FALL;
    vector_subtract(&swing->point, &swing->previous, &swing->velocity);
    point_set_distance(&swing->point, &origin, PENDULUM_LENGTH);
    vector_copy3(&swing->previous, &swing->point);
    Matrix inverse;
    matrix_inverse_rigid(&inverse, &matrix_current);
    Vector local;
    point_transform_by(&local.x, &inverse, &swing->point.x);
    Vector down = {0.0F, -1.0F, 0.0F, 1.0F};
    swing->angle = vector_angle_radians(&down, &local);
    vector_cross_inline(&swing->axis, &down, &local);
    vector_normalize(&swing->axis, &swing->axis);
}

void node_swing_apply(ModelNode *node, Unit *unit)
{
    NodeSwing *swing = node_swing_find(node);
    if (!swing) {
        return;
    }
    if (swing->style != MESH_SWING_PENDULUM) {
        if (!world_paused) {
            matrix_push(&swing->hinge);
            matrix_product(&matrix_current, &matrix_current, matrix_top);
            if (swing->kick == NODE_SWING_KICK) {
                node_swing_hinge_move(swing);
                node_swing_hinge_move(swing);
            }
            node_swing_hinge_move(swing);
            matrix_pop(1);
        }
        matrix_rotate_axis_in(&matrix_current, swing->hinge.m,
                              sin(swing->angle), cos(swing->angle));
        float back = unit_hinge_clearance_angle(unit);
        if (back > 0.0F) {
            swing->angle -= back;
            matrix_rotate_axis_in(&matrix_current, swing->hinge.m, sin(-back),
                                  cos(-back));
        }
    } else {
        if (!world_paused) {
            node_swing_pendulum_step(swing);
        }
        matrix_rotate_axis_in(&matrix_current, &swing->axis.x,
                              sin(swing->angle), cos(swing->angle));
    }
}

// rotation in radians to clear both capsules with the segment HINGE_REACH below
// the hinge. ignore capsules containing the pivot. return 0 if clear
float unit_hinge_clearance_angle(Unit *unit)
{
    ModelFile *file = unit->model->file;
    Pack *shapes = pack_child_at(&file->pack, MODEL_SECTION_SHAPES);
    int count = shapes ? shapes->count : 0;
    if (count > unit->part_count) {
        count = unit->part_count;
    }
    float greatest = 0.0F;
    __declspec(align(16)) Matrix world;
    matrix_copy_inline(&world, &unit->matrices[0]);
    floats3_copy(&world._41, unit->position);
    for (int i = 0; i < count; i++) {
        if (i != CLEARED_PART_A && i != CLEARED_PART_B) {
            continue;
        }
        ModelNode *node = unit->part_nodes[i];
        if (!unit->part_used[i] || !node->shown) {
            continue;
        }
        ModelShape *shape =
            model_file_shape(unit->model->file, node->mesh_index);
        if (!shape || shape->kind != MODEL_SHAPE_CAPSULE) {
            continue;
        }
        // transform the capsule endpoints through unit space into world space
        Vector from, to;
        capsule_ends(&from, &to, &shape->capsule);
        point_transform_inline(&from.x, &from.x,
                               &unit->matrices[UNIT_OWN_MATRICES + i]);
        point_transform_inline(&to.x, &to.x,
                               &unit->matrices[UNIT_OWN_MATRICES + i]);
        point_transform_inline(&from.x, &from.x, &world);
        point_transform_inline(&to.x, &to.x, &world);

        // @hack redundant: the same origin and end are computed for every
        // capsule although one pair made before the loop serves them all
        Vector origin;
        point_transform_inline(&origin.x, &vector_zero.x, &matrix_current);
        Vector end;
        point_set(&end, 0.0F, -HINGE_REACH, 0.0F);
        matrix_current_transform_point_in_place(&end.x);
        Vector on_capsule, on_segment;
        // @bug uninitialized: parallel segments leave both points unset. the
        // turn then uses stale stack data
        segment_pair_distance(&from, &to, &origin, &end, &on_capsule,
                              &on_segment);
        Vector toward_capsule;
        vector_subtract(&toward_capsule, &on_capsule, &origin);
        if (shape->capsule.radius * shape->capsule.radius >
            vector_dot_inline(&toward_capsule, &toward_capsule)) {
            continue;
        }
        float separation_squared =
            vector_distance_squared(&on_capsule, &on_segment);
        float clear_distance = shape->capsule.radius + CLEARANCE;
        if (clear_distance * clear_distance > separation_squared) {
            Vector toward_segment;
            vector_subtract(&toward_segment, &on_segment, &origin);
            float segment_reach = vector_length(&toward_segment);
            // @hack redundant: vector_distance recomputes the difference in
            // toward_capsule
            float capsule_reach = vector_distance(&on_capsule, &origin);
            // @hack redundant: clear_distance worked out again, unchanged
            clear_distance = shape->capsule.radius + CLEARANCE;
            if (segment_reach > 0.0F && capsule_reach > 0.0F) {
                // subtract the current angle from the angle needed for
                // clear_distance, using the law of cosines
                float angle =
                    acos_clamped((capsule_reach * capsule_reach +
                                  segment_reach * segment_reach -
                                  clear_distance * clear_distance) /
                                 (capsule_reach * segment_reach * 2.0F)) -
                    vector_angle_radians(&toward_capsule, &toward_segment);
                if (angle > greatest) {
                    greatest = angle;
                }
            }
        }
    }
    return greatest;
}

// write the lower endpoint first, then the upper endpoint
void capsule_ends(Vector *from, Vector *to, const AxisCapsule *capsule)
{
    switch (float_to_int(capsule->axis)) {
    case AXIS_X:
        vector_set_xyz(from, capsule->low, capsule->centre_b,
                       capsule->centre_a);
        vector_set_xyz(to, capsule->high, capsule->centre_b, capsule->centre_a);
        break;
    case AXIS_Y:
        vector_set_xyz(from, capsule->centre_a, capsule->low,
                       capsule->centre_b);
        vector_set_xyz(to, capsule->centre_a, capsule->high, capsule->centre_b);
        break;
    default:
        vector_set_xyz(from, capsule->centre_a, capsule->centre_b,
                       capsule->low);
        vector_set_xyz(to, capsule->centre_a, capsule->centre_b, capsule->high);
        break;
    }
}

void unit_node_swings_kick(short index, short mesh_index, short count)
{
    ModelNode *node = model_node_first(units[index].model, mesh_index);
    for (short i = 0; i < count; i++) {
        if (node->shown && node->mesh->command.kind == MESH_COMMAND_SWING) {
            NodeSwing *swing = node_swing_find(node);
            if (!swing) {
                return;
            }
            swing->kick = NODE_SWING_KICK;
        }
        node = node->first_of_next_mesh;
    }
}
