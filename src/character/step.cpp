#include <math.h>
#include "character/actions.h"
#include "character/decision_block.h"
#include "character/spaces.h"
#include "character/hold.h"
#include "character/info.h"
#include "character/input.h"
#include "character/move_rules.h"
#include "character/moving.h"
#include "character/rule.h"
#include "character/snapshot.h"
#include "character/state.h"
#include "character/move.h"
#include "character/surface.h"
#include "character/touch.h"
#include "collision/mesh.h"
#include "collision/probe.h"
#include "collision/query.h"
#include "game/pad_control.h"
#include "game/pads.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/transform.h"
#include "math/vector.h"
#include "motion/motion.h"
#include "object/drive.h"
#include "stage/push.h"
#include "unit/kinds.h"
#include "unit/lookup.h"
#include "unit/place.h"
#include "unit/unit.h"

int moving_keep_along(Vector *out);
int moving_edge_push(Vector *out);
void moving_root_motion_apply(void);
void moving_hang_carry(void);
void moving_turn_to_surface(void);

// @hack spelling: duplicate the checks from character_in_range
static inline Unit *character_in_range_ternary(unsigned short index)
{
    return index < UNITS && units[index].family == UNIT_CHARACTER &&
                   units[index].record < CHARACTERS
               ? &units[index]
               : 0;
}

// @hack link: calling matrices_differ instead of duplicating it changes
// results_draw in ui/results.cpp
// @hack spelling: advance pointers alongside i instead of indexing a->m[i] and
// b->m[i]
static inline int matrices_differ_inline(const Matrix *a, const Matrix *b)
{
    const float *p = a->m;
    const float *q = b->m;
    for (int i = 0; i < 16; i++) {
        if (*p++ != *q++) {
            return 1;
        }
    }
    return 0;
}

// position at step start. later calculations based on it go unused
Vector step_moved;

float step_shift[4];

// part displacement in world space, even when the unit itself stays put
Vector step_part_motion;

// action_travel starts at the position after the move rules run
float step_point_after_rules[4];

float step_surface_pull[4];

// each hit from the two moving_edge_push sphere probes has one slot in each
// array below
#define EDGE_PUSH_HITS (2 * QUERY_HITS)

// the surface word of each hit's face
unsigned short edge_push_faces[EDGE_PUSH_HITS];

Vector edge_push_points[EDGE_PUSH_HITS];

// penetration depth along the vector toward the sphere center
Vector edge_push_moves[EDGE_PUSH_HITS];

// ignore this hit
unsigned char edge_push_skipped[EDGE_PUSH_HITS];

// plane normal with unused offset in w
Vector edge_push_planes[EDGE_PUSH_HITS];

float edge_push_depths[EDGE_PUSH_HITS];

// object index or UNIT_NONE for stage geometry
unsigned char edge_push_units[EDGE_PUSH_HITS];

CharacterInfo *moving_info;

#define STALL_STEPS 120 // delay before a stuck falling unit can hop or steer
#define STALL_STEP 0.1F // distance per step
#define STALL_HOP_SPEED 0.1F // upward speed
#define STALL_SUM_LEAST_SQUARED 0.0001F

// a falling unit that loses no height is stuck. nudge it along its travel
// direction or backward if stationary. after STALL_STEPS, jump makes it hop and
// a full stick push chooses the direction. rising units can steer immediately
void moving_step_off(void)
{
    if (moving_unit->move_class != MOVE_CLASS_ALOFT) {
        return;
    }
    CharacterState *state = moving_state;
    Vector offset;
    // @hack spelling: repeat the previous class check in each branch instead of
    // returning early
    if (moving_unit->move_class_before == MOVE_CLASS_ALOFT &&
        moving_unit->move_class_before_last == MOVE_CLASS_ALOFT &&
        moving_unit->velocity_before[1] < 0.0F && state->velocity.y < 0.0F &&
        moving_unit->position_before[1] >= moving_unit->positions[2].y) {
        if (state->class_steps >= STALL_STEPS &&
            unit_pressed(moving_unit, PAD_KEY_JUMP)) {
            state->velocity.y = STALL_HOP_SPEED;
        }
        if (state->class_steps >= STALL_STEPS &&
            (state->stick.band & STICK_PUSHED)) {
            Vector ahead = {0.0F, 0.0F, 1.0F, 0.0F};
            matrix_push(&state->heading_space);
            matrix_rotate_y(state->stick.heading);
            matrix_current_transform_direction_in_place(&ahead.x);
            matrix_pop(1);
            vector_set_length(&offset, &ahead, STALL_STEP);
            moving_offset_add(&offset.x);
        } else {
            // @hack redundant: zero overwrites the y component
            offset.x = moving_unit->contact_travel.x + state->smoothed_travel.x;
            offset.y = moving_unit->contact_travel.y + state->smoothed_travel.y;
            offset.z = moving_unit->contact_travel.z + state->smoothed_travel.z;
            offset.y = 0.0F;
            // NaN also passes the direction test
            if (!(vector_length_squared(&offset) <= STALL_SUM_LEAST_SQUARED)) {
                vector_set_length(&offset, &offset, STALL_STEP);
            } else {
                vector_set_length(&offset,
                                  (Vector *)&moving_unit->matrices[0]._31,
                                  -STALL_STEP);
            }
            moving_offset_add(&offset.x);
        }
    } else if (moving_unit->move_class_before == MOVE_CLASS_ALOFT &&
               moving_unit->move_class_before_last == MOVE_CLASS_ALOFT &&
               state->velocity.y > 0.0F &&
               moving_unit->position_before[1] > moving_unit->positions[2].y &&
               (state->stick.band & STICK_PUSHED)) {
        Vector ahead = {0.0F, 0.0F, 1.0F, 0.0F};
        matrix_push(&state->heading_space);
        matrix_rotate_y(state->stick.heading);
        matrix_current_transform_direction_in_place(&ahead.x);
        matrix_pop(1);
        vector_set_length(&offset, &ahead, STALL_STEP);
        moving_offset_add(&offset.x);
    }
}

#define REST_REACH 1.0F

// if MOVE_CLASS_KEPT_ON_REST loses support, restore the previous contact. if
// none, use the last known contact within REST_REACH
void moving_rest_return(void)
{
    Unit *unit = moving_unit;
    if (unit->move_class != MOVE_CLASS_KEPT_ON_REST) {
        return;
    }
    CharacterState *state = moving_state;
    if (state->surroundings.found) {
        return;
    }
    Vector offset;
    if (state->decision.snapshot.surroundings_found) {
        offset.x = state->decision.snapshot.rest_point.x - unit->position[0];
        offset.y = state->decision.snapshot.rest_point.y - unit->position[1];
        offset.z = state->decision.snapshot.rest_point.z - unit->position[2];
        moving_offset_add(&offset.x);
        return;
    }
    offset.x = state->decision.rest_point.x - unit->position[0];
    offset.y = state->decision.rest_point.y - unit->position[1];
    offset.z = state->decision.rest_point.z - unit->position[2];
    if (vector_length(&offset) < REST_REACH) {
        moving_offset_add(&offset.x);
    }
}

// keep the unit on its pole, wire or ledge. move the attachment point with the
// unit
void moving_hold_target_keep(void)
{
    if (moving_unit->move_class != MOVE_CLASS_HOLD_TARGET) {
        return;
    }
    CharacterState *state = moving_state;
    if (!state->hold_target.found) {
        return;
    }
    Vector offset;
    int moved;
    switch (state->hold_target.kind) {
    case OBJECT_CLASS_POLE:
    case OBJECT_CLASS_WIRE:
        moved = moving_keep_along(&offset);
        break;
    case HOLD_TARGET_EDGE:
        moved = moving_edge_push(&offset);
        break;
    default:
        return;
    }
    if (!moved) {
        return;
    }
    moving_offset_add(&offset.x);
    floats3_add(&state->hold_target.point.x, &state->hold_target.point.x,
                &offset.x);
}

// ignore a stage push containing NaN
void moving_ssato_05_push(void)
{
    Vector push;
    int pushed;
    switch (moving_unit->move_class) {
    case MOVE_CLASS_GROUND:
    case MOVE_CLASS_KEPT_ON_REST:
        pushed =
            ssato_05_box_push(&push, moving_unit->position, PUSH_CASE_GROUND);
        break;
    case MOVE_CLASS_ALOFT:
        pushed =
            ssato_05_box_push(&push, moving_unit->position, PUSH_CASE_ALOFT);
        break;
    case MOVE_CLASS_AFLOAT:
        pushed =
            ssato_05_box_push(&push, moving_unit->position, PUSH_CASE_AFLOAT);
        break;
    case MOVE_CLASS_UNDERWATER:
        pushed = ssato_05_box_push(&push, moving_unit->position,
                                   PUSH_CASE_UNDERWATER);
        break;
    default:
        return;
    }
    if (pushed && push.x == push.x && push.y == push.y && push.z == push.z) {
        vector_add(&moving_unit->positions[0], &moving_unit->positions[0],
                   &push);
    }
}

#define FLOAT_FASTEST 0.05F

// approach the water surface at up to FLOAT_FASTEST per step
void moving_float(void)
{
    if (moving_unit->move_class != MOVE_CLASS_AFLOAT) {
        return;
    }
    CharacterState *state = moving_state;
    if (!state->water_below) {
        return;
    }
    float speed = state->water_distance;
    if (speed > FLOAT_FASTEST) {
        speed = FLOAT_FASTEST;
    } else if (speed < -FLOAT_FASTEST) {
        speed = -FLOAT_FASTEST;
    }
    if (0.0F != speed) {
        Vector offset;
        vector_scale(&offset, &state->water_up, speed);
        moving_offset_add(&offset.x);
    }
}

#define SINK_STEPS 30
#define SINK_DEPTH 0.5F

// after SINK_STEPS underwater, enforce a minimum depth of SINK_DEPTH for
// ACTION_SWIM_PROPEL and ACTION_PULL_AHEAD
void moving_sink(void)
{
    if (moving_unit->move_class != MOVE_CLASS_UNDERWATER) {
        return;
    }
    if (moving_state->action_next != ACTION_SWIM_PROPEL &&
        moving_state->action_next != ACTION_PULL_AHEAD) {
        return;
    }
    if (moving_state->class_steps < SINK_STEPS) {
        return;
    }
    if (moving_state->water_distance < SINK_DEPTH) {
        Vector offset;
        offset.x = 0.0F;
        offset.y = moving_state->water_distance - SINK_DEPTH;
        offset.z = 0.0F;
        offset.w = 0.0F;
        moving_offset_add(&offset.x);
    }
}

#define FOE_TURN_SHARE 0.125F

// turn a fraction of the way toward pad_control's foe while idle or following a
// push. a strike target takes priority
void moving_turn_to_foe(void)
{
    if (moving_index != 0) {
        return;
    }
    if (moving_state->touch.state) {
        return;
    }
    int foe = pad_control.foe;
    if (!foe) {
        return;
    }
    if (moving_state->action != ACTION_IDLE &&
        moving_state->action != ACTION_FOLLOW_RULE_OR_PUSH) {
        return;
    }
    Unit *unit = moving_unit;
    float *target = units[foe].position_before;
    Vector toward;
    toward.x = target[0] - unit->position[0];
    toward.y = target[1] - unit->position[1];
    toward.z = target[2] - unit->position[2];
    matrix_push(&unit->matrices[0]);
    matrix_invert_rigid();
    matrix_current_transform_direction_in_place(&toward.x);
    matrix_pop(1);
    float heading = atan2(toward.x, toward.z);
    if (0.0F != heading) {
        moving_turn_y_radians(heading * FOE_TURN_SHARE);
    }
}

#define ROCK_REACH 0.4F

// while CHAR_KOTEI is present, correct Ryu's horizontal distance from the rock
// beneath him. use last step's rule_part to measure the excess beyond
// ROCK_REACH
void moving_keep_on_rock(void)
{
    Unit *unit = moving_unit;
    if (unit->kind != CHAR_RYU) {
        return;
    }
    CharacterState *state = moving_state;
    if (state->kotei != KOTEI_PLACED) {
        return;
    }
    unsigned char move_class = unit->move_class;
    if (move_class != MOVE_CLASS_GROUND &&
        move_class != MOVE_CLASS_KEPT_ON_REST) {
        return;
    }
    Unit *rock = rock_below_player();
    if (!rock) {
        return;
    }
    Vector point;
    matrix_stack_push();
    matrix_load_at(&state->decision.snapshot.unit_matrix,
                   &state->decision.snapshot.unit_point.x);
    matrix_current_transform_point(&point.x, &state->rule_part_point.x);
    matrix_pop(1);
    Vector offset;
    offset.x = rock->position[0] - point.x;
    offset.y = rock->position[1] - point.y;
    offset.z = rock->position[2] - point.z;
    vector_scale_along(&offset, &offset, (Vector *)&rock->matrices[0]._21,
                       0.0F);
    float length = vector_length(&offset);
    if (length > ROCK_REACH) {
        vector_scale(&offset, &offset, (length - ROCK_REACH) / length);
        moving_offset_add(&offset.x);
    }
}

#define GROUND_REACH 0.35F
#define GROUND_MOVE_LEAST_SQUARED 0.0001F

// for a moving Ryu or E_Ryu on the ground, set moving_info->matrices[0] to the
// unit's matrix with y turned to the ground normal, if the normal is closer to
// body_up than heading_up is
void moving_turn_to_ground(void)
{
    Unit *unit = moving_unit;
    if (unit->move_class != MOVE_CLASS_GROUND) {
        return;
    }
    if (unit->kind != CHAR_RYU && unit->kind != CHAR_E_RYU) {
        return;
    }
    if (vector_length_squared(&unit->velocities[0]) <=
        GROUND_MOVE_LEAST_SQUARED) {
        return;
    }
    CharacterState *state = moving_state;
    float facing = vector_dot_inline(&state->heading_up, &state->body_up);
    // NaN also returns here
    if (!(facing < 1.0F)) {
        return;
    }
    Vector normal;
    if (!probe_segment_centred(0, &state->body_up, &unit->positions[0], &normal,
                               0, 0, GROUND_REACH, unit)) {
        return;
    }
    vector_normalize(&normal, &normal);
    if (vector_dot(&normal, &state->body_up) > facing) {
        matrix_rotate_y_to_direction(&moving_info->matrices[0],
                                     &unit->matrices[0], &normal);
    }
}

// limits along the object's local x axis. SOBJ_GL_WIRE_HIT_P has no far limit
#define POLE_NEAREST 1.0F
#define POLE_FARTHEST 2.5F
#define POLE_HIT_NEAREST 0.5F
#define POLE_HIT_FARTHEST 3.5F
#define WIRE_NEAREST 0.5F

// write the correction needed to stay on the pole or wire. return zero without
// writing if already within bounds
int moving_keep_along(Vector *out)
{
    int result = 0;
    Unit *object = &units[moving_state->hold_target.unit];
    if (object->family != UNIT_OBJECT) {
        return 0;
    }
    Unit *unit = moving_unit;
    Vector offset;
    offset.x = unit->position[0] - object->position[0];
    offset.y = unit->position[1] - object->position[1];
    offset.z = unit->position[2] - object->position[2];
    Vector axis;
    axis.x = object->matrices[0]._11;
    axis.y = object->matrices[0]._12;
    axis.z = object->matrices[0]._13;
    vector_normalize(&axis, &axis);
    float along = vector_dot_inline(&axis, &offset);
    float bound;
    bool outside = false;
    switch (object->kind) {
    case SOBJ_POLE:
        if (along < POLE_NEAREST) {
            bound = POLE_NEAREST;
            outside = true;
        } else if (along > POLE_FARTHEST) {
            bound = POLE_FARTHEST;
            outside = true;
        }
        break;
    case SOBJ_POLE_HIT:
        if (along < POLE_HIT_NEAREST) {
            bound = POLE_HIT_NEAREST;
            outside = true;
        } else if (along > POLE_HIT_FARTHEST) {
            bound = POLE_HIT_FARTHEST;
            outside = true;
        }
        break;
    case SOBJ_GL_WIRE_HIT_P:
        if (along < WIRE_NEAREST) {
            bound = WIRE_NEAREST;
            outside = true;
        }
        break;
    }
    if (outside) {
        result = 1;
        vector_scale(out, &axis, bound - along);
    }
    return result;
}

#define EDGE_PUSH_RADIUS 0.7F
#define EDGE_PUSH_LEAST 0.01F
#define EDGE_PUSH_GROUP_SKIPPED 0xf

// push along the hold target by averaging the largest opposing corrections.
// count faces within 45 degrees of either direction. return 0 without writing
// if the target is retained or the push magnitude is at most EDGE_PUSH_LEAST
int moving_edge_push(Vector *out)
{
    int result = 0;
    if (moving_state->hold_target.kept) {
        return 0;
    }
    CharacterState *state = moving_state;
    Unit *unit = moving_unit;
    Vector sphere;
    sphere.x = unit->position[0];
    sphere.y = unit->position[1];
    sphere.z = unit->position[2];
    sphere.w = EDGE_PUSH_RADIUS;
    int count = probe_sphere_stage_both_sides(
        unit, &sphere.x, edge_push_points, edge_push_planes, edge_push_depths,
        edge_push_faces);
    for (int i = 0; i < count; i++) {
        edge_push_units[i] = UNIT_NONE;
    }
    count += probe_sphere_objects_both_sides(
        unit, UNITS, &sphere.x, &edge_push_units[count],
        &edge_push_points[count], &edge_push_planes[count],
        &edge_push_depths[count], &edge_push_faces[count]);
    if (!count) {
        return 0;
    }
    for (int i = 0; i < count; i++) {
        edge_push_skipped[i] = 0;
        if ((edge_push_faces[i] & SURFACE_GROUP_KIND) ==
            EDGE_PUSH_GROUP_SKIPPED) {
            edge_push_skipped[i] = 1;
        } else {
            vector_normalize(&edge_push_planes[i], &edge_push_planes[i]);
            edge_push_planes[i].w =
                -vector_dot_inline(&edge_push_points[i], &edge_push_planes[i]);
        }
    }
    for (int i = 0; i < count; i++) {
        if (!edge_push_skipped[i]) {
            int angle = vector_angle_units(&state->hold_target.way,
                                           &edge_push_planes[i]);
            if (angle > ANGLE_TURN / 8 && angle < ANGLE_TURN * 3 / 8) {
                edge_push_skipped[i] = 1;
            }
        }
    }
    Vector axis = {0.0F, 0.0F, 0.0F, 0.0F};
    int kept = 0;
    for (int i = 0; i < count; i++) {
        if (!edge_push_skipped[i]) {
            Vector away;
            away.x = sphere.x - edge_push_points[i].x;
            away.y = sphere.y - edge_push_points[i].y;
            away.z = sphere.z - edge_push_points[i].z;
            vector_set_length(&away, &away, edge_push_depths[i]);
            edge_push_moves[i].x = away.x;
            edge_push_moves[i].y = away.y;
            edge_push_moves[i].z = away.z;
            kept++;
        }
    }
    if (kept) {
        float high = 0.0F;
        float low = 0.0F;
        vector_normalize(&axis, &state->hold_target.way);
        for (int i = 0; i < count; i++) {
            if (!edge_push_skipped[i]) {
                float along = vector_dot_inline(&axis, &edge_push_moves[i]);
                if (along > high) {
                    high = along;
                }
                if (along < low) {
                    low = along;
                }
            }
        }
        float push = (low + high) * 0.5F;
        // NaN also passes this test
        if (!(push <= EDGE_PUSH_LEAST && push >= -EDGE_PUSH_LEAST)) {
            vector_scale(out, &axis, push);
            result = 1;
        }
    }
    return result;
}

void unit_movement_step(unsigned short index)
{
    moving_unit = character_in_range_ternary(index);
    if (!moving_unit) {
        return;
    }
    moving_index = index;
    moving_info = &character_infos[moving_unit->record];
    moving_state = &character_states[moving_unit->record];
    if (!moving_info->solid) {
        vector_set(&moving_unit->velocities[0], 0.0F, 0.0F, 0.0F, 0.0F);
        return;
    }
    vector_set(&step_part_motion, 0.0F, 0.0F, 0.0F, 0.0F);
    floats4_clear(step_point_after_rules);
    floats4_clear(step_surface_pull);
    floats4_clear(step_shift);
    floats3_copy(&step_moved.x, moving_unit->position);
    moving_root_motion_apply();
    moving_unit->velocity[0] =
        moving_state->decision.snapshot.action_travel.x + step_part_motion.x;
    moving_unit->velocity[1] =
        moving_state->decision.snapshot.action_travel.y + step_part_motion.y;
    moving_unit->velocity[2] =
        moving_state->decision.snapshot.action_travel.z + step_part_motion.z;
    step_moved.x = moving_unit->position[0] - step_moved.x;
    step_moved.y = moving_unit->position[1] - step_moved.y;
    step_moved.z = moving_unit->position[2] - step_moved.z;
    moving_hang_carry();
    moving_turn_to_surface();
    unit_move_turn(moving_unit, MOVE_RULES_STEP);
    unit_move_shift(moving_unit, MOVE_RULES_STEP);
    step_moved.x = moving_unit->position[0] - step_moved.x;
    step_moved.y = moving_unit->position[1] - step_moved.y;
    step_moved.z = moving_unit->position[2] - step_moved.z;
    floats3_copy(step_point_after_rules, moving_unit->position);
    moving_turn_toward_touch();
    moving_action_move();
    floats3_subtract(&moving_state->action_travel.x, moving_unit->position,
                     step_point_after_rules);
    floats3_subtract(&moving_state->action_travel.x,
                     &moving_state->action_travel.x, step_surface_pull);
    floats3_copy(&moving_info->step_shift.x, step_shift);
    moving_ssato_05_push();
    moving_step_off();
    moving_rest_return();
    moving_hold_target_keep();
    moving_float();
    moving_sink();
    moving_turn_to_foe();
    moving_keep_on_rock();
    moving_turn_to_ground();
}

void unit_follow_holders(unsigned short index)
{
    moving_unit = character_in_range_ternary(index);
    if (!moving_unit) {
        return;
    }
    moving_index = index;
    moving_info = &character_infos[moving_unit->record];
    moving_state = &character_states[moving_unit->record];
    moving_hold_offset_add();
    moving_hang_offset_take();
    floats3_copy(&moving_state->decision.last_point.x, moving_unit->position);
}

// apply part motion and update step_part_motion, root_offset, rule_offset,
// axes_offset and drop_offset
void moving_root_motion_apply(void)
{
    float rise = 0.0F;
    int part = moving_state->move_part;
    int part_before = moving_state->decision.snapshot.move_part;
    if (part == MOVE_PART_NONE &&
        (moving_unit->held_end_state == MOTION_HELD_END_HOLDING ||
         moving_unit->held_end_state == MOTION_HELD_END_LAST)) {
        part = moving_state->rule_part;
    }
    if (part_before == MOVE_PART_NONE &&
        (moving_state->decision.snapshot.unit_held_end_state ==
             MOTION_HELD_END_HOLDING ||
         moving_state->decision.snapshot.unit_held_end_state ==
             MOTION_HELD_END_LAST)) {
        part_before = moving_state->rule_part;
    }
    if (part == MOVE_PART_NONE && part_before != MOVE_PART_NONE) {
        part = part_before;
    }
    if (moving_state->part_shifted) {
        part = MOVE_PART_NONE;
    }
    if (moving_state->start_steps > 1 && part != MOVE_PART_NONE) {
        // outside MOVE_CLASS_ALOFT and MOVE_CLASS_UNDERWATER, filter part
        // motion along the selected axes unless POSITION_APPLY_OFFSETS is
        // active. when leaving that mode, filter all motion accumulated since
        // rule_offset
        int taken = moving_unit->move_class != MOVE_CLASS_ALOFT &&
                    moving_unit->move_class != MOVE_CLASS_UNDERWATER &&
                    moving_state->position_mode != POSITION_APPLY_OFFSETS;
        int taken_before =
            moving_unit->move_class_before != MOVE_CLASS_ALOFT &&
            moving_unit->move_class_before != MOVE_CLASS_UNDERWATER &&
            moving_state->decision.snapshot.position_mode !=
                POSITION_APPLY_OFFSETS;
        int offsetting_before =
            moving_unit->move_class_before != MOVE_CLASS_ALOFT &&
            moving_unit->move_class_before != MOVE_CLASS_UNDERWATER &&
            moving_state->decision.snapshot.position_mode ==
                POSITION_APPLY_OFFSETS;
        float *part_point =
            &moving_unit->matrices[UNIT_OWN_MATRICES + part]._41;
        // @hack spelling: alias moving_unit->root_offset with a pointer
        const float *root_offset = moving_unit->root_offset;
        Vector step;
        step.x = part_point[0];
        step.y = part_point[1];
        step.z = part_point[2];
        // adjustment from filtering axes relative to rule_offset
        Vector shifted;
        shifted.x = 0.0F;
        shifted.y = 0.0F;
        shifted.z = 0.0F;
        if (taken) {
            if (offsetting_before) {
                Vector moved;
                Vector to;
                moved.x = step.x + root_offset[0];
                moved.y = step.y + root_offset[1];
                moved.z = step.z + root_offset[2];
                vector_copy3(&to, &moved);
                vector_subtract(&moved, &moved,
                                &moving_state->decision.rule_offset);
                unit_axes_take_out(moving_unit, &moved, &moved, UNIT_RULE_NOW);
                moved.x += moving_state->decision.rule_offset.x;
                moved.y += moving_state->decision.rule_offset.y;
                moved.z += moving_state->decision.rule_offset.z;
                shifted.x = moved.x - to.x;
                shifted.y = moved.y - to.y;
                shifted.z = moved.z - to.z;
                step.x = moved.x - moving_unit->root_offset[0];
                step.y = moved.y - moving_unit->root_offset[1];
                step.z = moved.z - moving_unit->root_offset[2];
            } else {
                unit_axes_take_out(moving_unit, &step, &step, UNIT_RULE_NOW);
            }
        }
        // @hack spelling: bind a reference to x instead of adding step.x
        // directly to moving_unit->root_offset[0]
        float &root_x = moving_unit->root_offset[0];
        root_x += step.x;
        moving_unit->root_offset[1] += step.y;
        moving_unit->root_offset[2] += step.z;
        rise = step.y;
        // exclude the correction relative to rule_offset. if only the previous
        // state filtered axes, also exclude its correction to rule_part_point
        Vector motion;
        if (!taken && taken_before) {
            Vector point;
            unit_axes_take_out(moving_unit, &point,
                               &moving_state->decision.snapshot.rule_part_point,
                               UNIT_RULE_BEFORE);
            Vector removed;
            vector_subtract(&removed,
                            &moving_state->decision.snapshot.rule_part_point,
                            &point);
            vector_subtract(&motion, &step, &removed);
        } else if (taken && offsetting_before) {
            motion.x = step.x - shifted.x;
            motion.y = step.y - shifted.y;
            motion.z = step.z - shifted.z;
        } else {
            motion.x = step.x;
            motion.y = step.y;
            motion.z = step.z;
        }
        point_transform_inline(&step_part_motion.x, &motion.x,
                               &moving_state->decision.snapshot.unit_matrix);
        if (moving_unit->motion_state != UNIT_MOTION_ENDED ||
            moving_unit->motion_request) {
            matrix_stack_push();
            matrix_load_at(&moving_state->decision.snapshot.unit_matrix,
                           &moving_state->decision.snapshot.unit_point.x);
            matrix_transform_point_from_to(&matrix_current, &step.x,
                                           moving_unit->position);
            matrix_pop(1);
            if (moving_state->hold_target.found) {
                Vector moved;
                vector_subtract(&moved, &moving_unit->positions[0],
                                &step_moved);
                vector_add(&moving_state->hold_target.point,
                           &moving_state->hold_target.point, &moved);
            }
        }
    }
    if (moving_unit->motion_request ||
        moving_state->decision.snapshot.unit_held_end_state ==
            MOTION_HELD_END_LAST) {
        UnitRule *rule = unit_rule_now(moving_unit, RULE_KIND_ROOT_OFFSET);
        if (rule) {
            float x = rule->float_a;
            float y = rule->float_b;
            float z = rule->float_c;
            if (moving_unit->kind == CHAR_HYU_L) {
                x = -x;
            }
            moving_unit->root_offset[0] = x;
            moving_unit->root_offset[1] = y;
            moving_unit->root_offset[2] = z;
        } else if (!unit_rule_now(moving_unit, RULE_KIND_KEEPS_ROOT_OFFSET)) {
            vector_set(&moving_unit->vectors[0], 0.0F, 0.0F, 0.0F, 0.0F);
        }
        moving_state->decision.rule_offset.x = moving_unit->root_offset[0];
        moving_state->decision.rule_offset.y = moving_unit->root_offset[1];
        moving_state->decision.rule_offset.z = moving_unit->root_offset[2];
    }
    if (moving_unit->move_class != MOVE_CLASS_ALOFT &&
        moving_unit->move_class != MOVE_CLASS_UNDERWATER &&
        moving_state->position_mode == POSITION_APPLY_OFFSETS) {
        Vector offset;
        Vector kept;
        offset.x =
            moving_unit->root_offset[0] - moving_state->decision.rule_offset.x;
        offset.y =
            moving_unit->root_offset[1] - moving_state->decision.rule_offset.y;
        offset.z =
            moving_unit->root_offset[2] - moving_state->decision.rule_offset.z;
        unit_axes_take_out(moving_unit, &kept, &offset, UNIT_RULE_NOW);
        moving_state->axes_offset.x = kept.x - offset.x;
        moving_state->axes_offset.y = kept.y - offset.y;
        moving_state->axes_offset.z = kept.z - offset.z;
        if (rise < 0.0F) {
            moving_state->drop_offset.y += rise;
            if (moving_state->drop_offset.y < 0.0F) {
                moving_state->drop_offset.y = 0.0F;
            }
        }
        return;
    }
    vector_set(&moving_state->axes_offset, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&moving_state->drop_offset, 0.0F, 0.0F, 0.0F, 0.0F);
}

// apply the carrier's translation and rotation to the unit and its hold target.
// skip this when the hold already supplies a carrier
void moving_hang_carry(void)
{
    CharacterState *state = moving_state;
    int moved = 0;
    if (state->hold.state) {
        unsigned char kind = state->hold.kind;
        if (!HOLD_KIND_MAKES_NO_CARRIER(kind)) {
            return;
        }
    }
    Unit *unit = moving_unit;
    Vector position;
    __declspec(align(16)) Matrix matrix;
    __declspec(align(16)) Matrix carry;
    if (!unit_hang_matrix(unit, &matrix, &position.x)) {
        return;
    }
    if (matrices_differ_inline(&state->hang_matrix, &matrix)) {
        __declspec(align(16)) Matrix back;
        matrix_stack_push();
        matrix_load_at(&state->hang_matrix, &state->hang_point.x);
        matrix_invert_rigid();
        matrix_copy(&back, &matrix_current);
        matrix_pop(1);
        matrix_stack_push();
        matrix_copy(&matrix_current, &matrix);
        matrix_current._41 = position.x;
        matrix_current._42 = position.y;
        matrix_current._43 = position.z;
        matrix_product(&matrix_current, &back, &matrix_current);
        matrix_copy(&carry, &matrix_current);
        matrix_current_transform_point_in_place(unit->position);
        if (state->hold_target.found) {
            matrix_current_transform_point_in_place(
                &state->hold_target.point.x);
        }
        matrix_current_transform_direction_in_place(&step_moved.x);
        matrix_multiply_rotation(matrix_current.m, matrix_current.m,
                                 unit->matrices[0].m);
        matrix_copy_rotation(unit->matrices[0].m, matrix_current.m);
        matrix_pop(1);
        moved = 1;
    } else {
        Vector step;
        vector_subtract(&step, &position, &state->hang_point);
        if (step.x != 0.0F || step.y != 0.0F || step.z != 0.0F) {
            vector_add(&unit->positions[0], &unit->positions[0], &step);
            if (state->hold_target.found) {
                vector_add(&state->hold_target.point, &state->hold_target.point,
                           &step);
            }
            matrix_copy(&carry, &matrix_base);
            carry._41 = step.x;
            carry._42 = step.y;
            carry._43 = step.z;
            moved = 1;
        }
    }
    state->hang_carried = moved;
    vector_copy3(&state->hang_point, &position);
    matrix_copy(&state->hang_matrix, &matrix);
    if (moved) {
        matrix_copy(&state->hang_carry, &carry);
    }
}

// align with the surface rule and rebuild both spaces
void moving_turn_to_surface(void)
{
    Unit *unit = moving_unit;
    unsigned char surface;
    float steps;
    if (!unit_surface_rule(unit, &surface, &steps, UNIT_RULE_NOW)) {
        return;
    }
    if (0.0F == steps) {
        return;
    }
    CharacterState *state = moving_state;
    Vector turn;
    float angle = 0.0F;
    switch (surface) {
    case SURFACE_RULE_OUT_Y:
    case SURFACE_RULE_OUT_YZ:
    case SURFACE_RULE_OUT_XY:
    case SURFACE_RULE_X_TO_HOLD:
    case SURFACE_RULE_X_ALONG_HOLD:
    case SURFACE_RULE_Z_TO_UP:
    case SURFACE_RULE_Z_TO_DOWN:
    case SURFACE_RULE_UP_MINUS_Z:
    case SURFACE_RULE_UP_MINUS_X:
    case SURFACE_RULE_UP_Z:
    case SURFACE_RULE_UP_X:
    case SURFACE_RULE_OUT_Y_MINUS_Z:
    case SURFACE_RULE_OUT_Y_MINUS_X:
    case SURFACE_RULE_OUT_Y_PLUS_Z:
    case SURFACE_RULE_OUT_Y_PLUS_X:
    case SURFACE_RULE_Z_FROM_AWAY:
    case SURFACE_RULE_Z_TO_DIRECTION:
        moving_axis_rotation_to_direction(&turn, &angle, &state->body_up,
                                          AXIS_Y);
        if (0.0F != angle) {
            matrix_rotate_axis_radians_to(
                &unit->matrices[0], &unit->matrices[0], &turn, angle / steps);
            unit_spaces_update(unit);
        }
        break;
    }
    angle = 0.0F;
    switch (surface) {
    case SURFACE_RULE_X_TO_HOLD:
    case SURFACE_RULE_X_TO_HOLD_ALONE:
        moving_axis_rotation_to_direction(&turn, &angle,
                                          &state->hold_target.way, AXIS_X);
        if (angle > HALF_TURN_RADIANS / 2) {
            angle -= HALF_TURN_RADIANS;
        } else if (angle < -HALF_TURN_RADIANS / 2) {
            angle += HALF_TURN_RADIANS;
        }
        break;
    case SURFACE_RULE_X_ALONG_HOLD:
        moving_axis_rotation_to_direction(&turn, &angle,
                                          &state->hold_target.way, AXIS_X);
        break;
    case SURFACE_RULE_Z_TO_UP: {
        Vector up;
        vector_set(&up, 0.0F, 1.0F, 0.0F, 0.0F);
        vector_cross(&up, &state->heading_up, &up);
        vector_cross(&up, &up, &state->heading_up);
        moving_axis_rotation_to_direction(&turn, &angle, &up, AXIS_Z);
        break;
    }
    case SURFACE_RULE_Z_TO_DOWN: {
        Vector down;
        vector_set(&down, 0.0F, -1.0F, 0.0F, 0.0F);
        vector_cross(&down, &state->heading_up, &down);
        vector_cross(&down, &down, &state->heading_up);
        moving_axis_rotation_to_direction(&turn, &angle, &down, AXIS_Z);
        break;
    }
    case SURFACE_RULE_UP_MINUS_Z: {
        Vector away;
        vector_scale(&away, &state->heading_up, -1.0F);
        moving_axis_rotation_to_direction(&turn, &angle, &away, AXIS_Z);
        break;
    }
    case SURFACE_RULE_UP_MINUS_X: {
        Vector away;
        vector_scale(&away, &state->heading_up, -1.0F);
        moving_axis_rotation_to_direction(&turn, &angle, &away, AXIS_X);
        break;
    }
    case SURFACE_RULE_UP_Z: {
        Vector along;
        vector_copy3(&along, &state->heading_up);
        moving_axis_rotation_to_direction(&turn, &angle, &along, AXIS_Z);
        break;
    }
    case SURFACE_RULE_UP_X: {
        Vector along;
        vector_copy3(&along, &state->heading_up);
        moving_axis_rotation_to_direction(&turn, &angle, &along, AXIS_X);
        break;
    }
    case SURFACE_RULE_Z_FROM_AWAY: {
        Vector away;
        vector_scale(&away, &state->away_direction, -1.0F);
        moving_axis_rotation_to_direction(&turn, &angle, &away, AXIS_Z);
        break;
    }
    case SURFACE_RULE_Z_TO_DIRECTION:
        moving_axis_rotation_to_direction(&turn, &angle, &unit->direction,
                                          AXIS_Z);
        break;
    default:
        return;
    }
    if (0.0F != angle) {
        matrix_rotate_axis_radians_to(&unit->matrices[0], &unit->matrices[0],
                                      &turn, angle / steps);
        unit_spaces_update(unit);
    }
}
