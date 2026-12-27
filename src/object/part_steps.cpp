// part steps for particular objects. this file also has two of the part
// commands, and the ops that place object parts and play object motion

#include <math.h>
#include <stdlib.h>
#include "camera/view.h"
#include "character/move.h"
#include "file/loaded.h"
#include "game/play.h"
#include "map/frame.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/node.h"
#include "object/command.h"
#include "object/part.h"
#include "object/state.h"
#include "particle/emit.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "render/color.h"
#include "system/main.h"
#include "unit/unit.h"
#include "object/part_steps/values.inc"

// the parts of a spinning object that spin. those after them face the camera
#define SPIN_PARTS 10
#define SPIN_POINTS 13
#define SWAY_AT_5_REACH_X 0.4F
#define SWAY_AT_5_REACH_Z (-0.2F)
#define SWAY_AT_7_REACH_Z 0.5F
#define SWING_OUT_AT_5_TILT (-ANGLE_TURN / 16)
#define SWING_OUT_AT_7_TILT (ANGLE_TURN / 8)
#define SWING_OUT_AT_5_DISTANCE 0.6F
#define SWING_OUT_AT_7_DISTANCE 0.5F

// where part_step_turn_up and _down turn a part, in the object's space
#define TURNING_POINT_Y 6.1956F
#define TURNING_POINT_Z (-0.6836F)
#define TURNING_STEPS 500
#define TURNING_DEGREES 140.0F

#define SWING_STEPS 120.0F // of the clock, there and back
#define SWING_WRAP 119.9F // where part 0 sets the clock back to 0
#define SWING_DEGREES 73.125F
#define SWING_SPEED 1.7205882F // maximum degrees per clock unit
#define SWING_HANG 5.6F // how far part 0 hangs below the point it turns at

#define POINT_SPRINGS 4
#define PIN_POINTS 6

// spinning parts normally use their own spin_points entry. the _AT_5 and _AT_7
// variants use the swaying point of part 5 or 7. parts that swing outward tilt
// as they circle that point
enum SpinKind {
    SPIN_STILL,
    SPIN_ABOUT_Y,
    SPIN_ABOUT_Y_AND_X,
    SPIN_ABOUT_Y_AND_Z,
    SPIN_SWAY_AT_5, // spin about y, and set the sway's x and z
    SPIN_SWING_OUT_AT_5,
    SPIN_SWAY_AT_7, // spin about y, and set the sway's z
    SPIN_SWING_OUT_AT_7,
};

// part_command_spring_lean's spring, stretched by movement across x and z
struct PointSpring {
    float position[3]; // object position at the last spring step
    char pad_c[4];
    Vector moved; // how far the object moved over that step
    float stretch[2]; // along x and z
    float speed[2]; // added to stretch each frame
    int frame; // the frame_count of its last step
    Unit *unit;
    unsigned char used;
    char pad_39[7];
};

// the points of a spinning object's parts, in the object's space
Vector spin_points[SPIN_POINTS] = {
#include "object/part_steps/spin_points.inc"
};

unsigned char spin_kinds[SPIN_PARTS] = {
#include "object/part_steps/spin_kinds.inc"
};

// the pins in the world, by Unit.number. w is the part's y turn in degrees
Vector pin_points_turned[PIN_POINTS] = {
#include "object/part_steps/pin_points_turned.inc"
};

float spring_stiffness = SPRING_STIFFNESS_INITIAL;
float spring_speed_kept = SPRING_SPEED_KEPT_INITIAL;
float spring_inertia = SPRING_INERTIA_INITIAL;

unsigned int sink_start = SINK_START_INITIAL;
unsigned int sink_end = SINK_END_INITIAL;
float sink_depth = SINK_DEPTH_INITIAL;

unsigned int follow_start = FOLLOW_START_INITIAL;
float follow_distance = FOLLOW_DISTANCE_INITIAL;
int follow_angle = FOLLOW_ANGLE_INITIAL;

unsigned int sink_late_start = SINK_LATE_START_INITIAL;
unsigned int sink_late_end = SINK_LATE_END_INITIAL;
float sink_late_depth = SINK_LATE_DEPTH_INITIAL;

Vector pin_points_entry_11[PIN_POINTS] = {
#include "object/part_steps/pin_points_entry_11.inc"
};
Vector pin_points_entry_0[PIN_POINTS] = {
#include "object/part_steps/pin_points_entry_0.inc"
};

// all calls to part_step_thrown share one trajectory
int thrown_turn; // about x
Vector thrown_position; // in the object's space

PointSpring point_springs[POINT_SPRINGS];

Vector thrown_velocity; // a step

// how far the spinning object's swaying parts are from their points, for
// part_step_spin_up and part_step_spin
Vector spin_up_sway = {0};
Vector spin_sway = {0};

int part_step_turn_up(int index, PartStep *step, int part)
{
    ObjectState *state = &object_states[units[index].record];
    state->parts[part].used = 1;
    state->parts[part].entry = part;
    state->parts[part].position[0] = 0.0F;
    state->parts[part].position[1] = TURNING_POINT_Y;
    state->parts[part].position[2] = TURNING_POINT_Z;
    floats3_copy(&matrix_current._41, state->parts[part].position);
    float angle;
    if (state->move_steps < TURNING_STEPS) {
        float share = (float)state->move_steps * (1.0F / TURNING_STEPS);
        angle = DEGREES_RADIANS(share * TURNING_DEGREES - TURNING_DEGREES);
    } else {
        angle = 0.0F;
    }
    matrix_rotate_x_radians(angle);
    return 1;
}

int part_step_turn_down(int index, PartStep *step, int part)
{
    ObjectState *state = &object_states[units[index].record];
    state->parts[part].used = 1;
    state->parts[part].entry = part;
    state->parts[part].position[0] = 0.0F;
    state->parts[part].position[1] = TURNING_POINT_Y;
    state->parts[part].position[2] = TURNING_POINT_Z;
    floats3_copy(&matrix_current._41, state->parts[part].position);
    float angle;
    if (state->move_steps < TURNING_STEPS) {
        float share = (float)state->move_steps * (1.0F / TURNING_STEPS);
        angle = DEGREES_RADIANS(share * -TURNING_DEGREES);
    } else {
        angle = DEGREES_RADIANS(-TURNING_DEGREES);
    }
    matrix_rotate_x_radians(angle);
    return 1;
}

#define RISE_STAGGER 20
#define RISE_STEPS 120
#define RISE_HEIGHT 1.8F

// @hack spelling: every arm zeroes x and y, though one zeroing ahead of the
// arms covers them all
int part_step_rise(int index, PartStep *step, int part)
{
    ObjectState *state = &object_states[units[index].record];
    state->parts[part].used = 1;
    state->parts[part].entry = part;
    unsigned int start = part * RISE_STAGGER;
    if (state->move_steps < start) {
        state->parts[part].position[0] = 0.0F;
        state->parts[part].position[1] = 0.0F;
        state->parts[part].position[2] = 0.0F;
    } else if (state->move_steps < part * RISE_STAGGER + RISE_STEPS) {
        state->parts[part].position[0] = 0.0F;
        state->parts[part].position[1] = 0.0F;
        float share = (sin((float)(state->move_steps - start) *
                               (HALF_TURN_RADIANS / RISE_STEPS) -
                           QUARTER_TURN_RADIANS) +
                       1.0F) *
                      0.5F;
        state->parts[part].position[2] = share * RISE_HEIGHT;
    } else {
        state->parts[part].position[0] = 0.0F;
        state->parts[part].position[1] = 0.0F;
        state->parts[part].position[2] = RISE_HEIGHT;
    }
    floats3_copy(&matrix_current._41, state->parts[part].position);
    return 1;
}

#define THROWN_SPIN (ANGLE_TURN / 16)
#define THROWN_FALL 0.01F

int part_step_thrown(int index, PartStep *step, int part)
{
    ObjectState *state = &object_states[units[index].record];
    state->parts[part].used = 1;
    state->parts[part].entry = part;
    if (state->move_steps == 0) {
        thrown_position.x = thrown_position.y = thrown_position.z = 0.0F;
        thrown_velocity.x = 0.0F;
        thrown_velocity.y = 0.4F;
        thrown_velocity.z = -0.2F;
        thrown_turn = 0;
    } else {
        thrown_position.x += thrown_velocity.x;
        thrown_position.y += thrown_velocity.y;
        thrown_position.z += thrown_velocity.z;
        thrown_velocity.y -= THROWN_FALL;
        thrown_turn += THROWN_SPIN;
        thrown_turn &= ANGLE_TURN - 1;
    }
    matrix_current._41 = thrown_position.x;
    matrix_current._42 = thrown_position.y;
    matrix_current._43 = thrown_position.z;
    matrix_rotate_x(thrown_turn);
    return 1;
}

#define SPIN_UP_STEPS 450
#define FADE_IN_START 240.0F
#define FADE_IN_STEPS 80.0F

// a part spins faster until SPIN_UP_STEPS, then holds the rate it has reached.
// a camera-facing part uses world axes without taking them into object space,
// so it faces the camera only while the object has no turn of its own
int part_step_spin_up(int index, PartStep *step, int part)
{
    ObjectState *state = &object_states[units[index].record];
    Unit *unit = &units[index];
    state->parts[part].used = 1;
    state->parts[part].entry = part;
    if (part < SPIN_PARTS) {
        switch (spin_kinds[part]) {
        case SPIN_ABOUT_Y:
            if (state->move_steps < SPIN_UP_STEPS) {
                matrix_rotate_y_radians(-DEGREES_RADIANS(
                    (float)(state->move_steps * state->move_steps) *
                    0.010000001F));
                break;
            }
            matrix_rotate_y_radians(-DEGREES_RADIANS(
                (float)(state->move_steps - SPIN_UP_STEPS) * 8.990001F +
                2025.0001F));
            break;
        case SPIN_ABOUT_Y_AND_X:
            if (state->move_steps < SPIN_UP_STEPS) {
                matrix_rotate_y_radians(-DEGREES_RADIANS(
                    (float)(state->move_steps * state->move_steps) *
                    0.0008888889F));
                matrix_rotate_x_radians(-DEGREES_RADIANS(
                    (float)(state->move_steps * state->move_steps) *
                        0.0022222223F +
                    25.0F));
            } else {
                float late = (float)(state->move_steps - SPIN_UP_STEPS);
                matrix_rotate_y_radians(
                    -DEGREES_RADIANS(late * 0.7991111F + 180.0F));
                matrix_rotate_x_radians(
                    -DEGREES_RADIANS(late * 1.9977778F + 475.0F));
            }
            break;
        case SPIN_ABOUT_Y_AND_Z:
            // @hack redundant: the first arm's break, before the case's
            if (state->move_steps < SPIN_UP_STEPS) {
                matrix_rotate_y_radians(-DEGREES_RADIANS(
                    (float)(state->move_steps * state->move_steps) *
                    0.0008888889F));
                matrix_rotate_z_radians(-DEGREES_RADIANS(
                    (float)(state->move_steps * state->move_steps) *
                        0.0022222223F +
                    20.0F));
                break;
            } else {
                float late = (float)(state->move_steps - SPIN_UP_STEPS);
                matrix_rotate_y_radians(
                    -DEGREES_RADIANS(late * 0.7991111F + 180.0F));
                matrix_rotate_z_radians(
                    -DEGREES_RADIANS(late * 1.9977778F + 470.0F));
            }
            break;
        case SPIN_SWAY_AT_5:
            if (state->move_steps < SPIN_UP_STEPS) {
                spin_up_sway.x =
                    sin(DEGREES_RADIANS(
                        (float)(state->move_steps * state->move_steps) *
                        0.0008888889F)) *
                    SWAY_AT_5_REACH_X;
                spin_up_sway.z =
                    sin(DEGREES_RADIANS(
                        (float)(state->move_steps * state->move_steps) *
                        0.0008888889F)) *
                    SWAY_AT_5_REACH_Z;
            } else {
                float late = (float)(state->move_steps - SPIN_UP_STEPS);
                float sway = sin(DEGREES_RADIANS(late * 0.7991111F + 180.0F));
                spin_up_sway.x = sway * SWAY_AT_5_REACH_X;
                spin_up_sway.z = sway * SWAY_AT_5_REACH_Z;
            }
            floats3_copy(&matrix_current._41, &spin_points[5].x);
            matrix_translate(&spin_up_sway.x);
            if (state->move_steps < SPIN_UP_STEPS) {
                matrix_rotate_y_radians(-DEGREES_RADIANS(
                    (float)(state->move_steps * state->move_steps) *
                    0.010000001F));
            } else {
                matrix_rotate_y_radians(-DEGREES_RADIANS(
                    (float)(state->move_steps - SPIN_UP_STEPS) * 8.990001F +
                    2025.0001F));
            }
            return 1;
        case SPIN_SWING_OUT_AT_5:
            floats3_copy(&matrix_current._41, &spin_points[5].x);
            matrix_translate(&spin_up_sway.x);
            // @hack spelling: here and for SPIN_SWING_OUT_AT_7, both arms
            // repeat the x turn, though one matrix_rotate_x before the test
            // would cover both
            if (state->move_steps < SPIN_UP_STEPS) {
                matrix_rotate_x(SWING_OUT_AT_5_TILT);
                matrix_rotate_y_radians(-DEGREES_RADIANS(
                    (float)(state->move_steps * state->move_steps) *
                    0.0044444446F));
            } else {
                matrix_rotate_x(SWING_OUT_AT_5_TILT);
                matrix_rotate_y_radians(-DEGREES_RADIANS(
                    (float)(state->move_steps - SPIN_UP_STEPS) * 3.9955556F +
                    900.0F));
            }
            matrix_translate_xyz(SWING_OUT_AT_5_DISTANCE, 0.0F, 0.0F);
            return 1;
        case SPIN_SWAY_AT_7:
            if (state->move_steps < SPIN_UP_STEPS) {
                spin_up_sway.z =
                    sin(DEGREES_RADIANS(
                        (float)(state->move_steps * state->move_steps) *
                        0.0008888889F)) *
                    SWAY_AT_7_REACH_Z;
            } else {
                spin_up_sway.z = sin(DEGREES_RADIANS((float)(state->move_steps -
                                                             SPIN_UP_STEPS) *
                                                         0.7991111F +
                                                     180.0F)) *
                                 SWAY_AT_7_REACH_Z;
            }
            floats3_copy(&matrix_current._41, &spin_points[7].x);
            matrix_translate(&spin_up_sway.x);
            if (state->move_steps < SPIN_UP_STEPS) {
                matrix_rotate_y_radians(-DEGREES_RADIANS(
                    (float)(state->move_steps * state->move_steps) *
                    0.010000001F));
            } else {
                matrix_rotate_y_radians(-DEGREES_RADIANS(
                    (float)(state->move_steps - SPIN_UP_STEPS) * 8.990001F +
                    2025.0001F));
            }
            return 1;
        case SPIN_SWING_OUT_AT_7:
            floats3_copy(&matrix_current._41, &spin_points[7].x);
            matrix_translate(&spin_up_sway.x);
            if (state->move_steps < SPIN_UP_STEPS) {
                matrix_rotate_x(SWING_OUT_AT_7_TILT);
                matrix_rotate_y_radians(-DEGREES_RADIANS(
                    (float)(state->move_steps * state->move_steps) *
                        0.0044444446F +
                    90.0F));
            } else {
                matrix_rotate_x(SWING_OUT_AT_7_TILT);
                matrix_rotate_y_radians(-DEGREES_RADIANS(
                    (float)(state->move_steps - SPIN_UP_STEPS) * 3.9955556F +
                    990.0F));
            }
            matrix_translate_xyz(SWING_OUT_AT_7_DISTANCE, 0.0F, 0.0F);
            return 1;
        }
    } else {
        matrix_load_at(&unit->matrices[0], unit->position);
        Vector toward;
        point_transform_inline(&toward.x, &spin_points[part].x,
                               &matrix_current);
        vector_subtract(&toward, &camera.position, &toward);
        Vector up = {0.0F, 1.0F, 0.0F, 0.0F};
        Vector side;
        vector_cross_inline(&side, &up, &toward);
        vector_cross_inline(&up, &toward, &side);
        vector_normalize(&side, &side);
        vector_normalize(&up, &up);
        vector_normalize(&toward, &toward);
        __declspec(align(16)) Matrix facing;
        matrix_copy_inline(&facing, &matrix_base);
        matrix_set_axes(&facing, &side, &up, &toward);
        matrix_copy_inline(&matrix_current, &facing);
        // @hack redundant: the test of used, which this step set above
        if (state->parts[part].used) {
            ModelNode *node = unit->part_nodes[part];
            if (node) {
                float level =
                    level_clamp(((float)state->move_steps - FADE_IN_START) *
                                (1.0F / FADE_IN_STEPS));
                if (part == 10 || part == 11) {
                    level *= 0.5F;
                } else if (part == 12) {
                    level *= 0.3F;
                }
                node->fade_level = level;
            }
        }
    }
    floats3_copy(&matrix_current._41, &spin_points[part].x);
    return 1;
}

int part_step_spin(int index, PartStep *step, int part)
{
    ObjectState *state = &object_states[units[index].record];
    Unit *unit = &units[index];
    state->parts[part].used = 1;
    state->parts[part].entry = part;
    if (part < SPIN_PARTS) {
        switch (spin_kinds[part]) {
        case SPIN_ABOUT_Y:
            matrix_rotate_y_radians(
                DEGREES_RADIANS((float)state->move_steps * -0.6F) +
                HALF_TURN_RADIANS);
            break;
        case SPIN_ABOUT_Y_AND_X: {
            float steps = (float)state->move_steps;
            matrix_rotate_y_radians(
                -DEGREES_RADIANS(steps * 0.7991111F + 180.0F));
            matrix_rotate_x_radians(
                -DEGREES_RADIANS(steps * 1.9977778F + 475.0F));
            break;
        }
        case SPIN_ABOUT_Y_AND_Z: {
            float steps = (float)state->move_steps;
            matrix_rotate_y_radians(
                -DEGREES_RADIANS(steps * 0.7991111F + 180.0F));
            matrix_rotate_z_radians(
                -DEGREES_RADIANS(steps * 1.9977778F + 470.0F));
            break;
        }
        case SPIN_SWAY_AT_5: {
            float sway = sin(DEGREES_RADIANS(
                (float)state->move_steps * 0.7991111F + 180.0F));
            spin_sway.x = sway * SWAY_AT_5_REACH_X;
            spin_sway.z = sway * SWAY_AT_5_REACH_Z;
            floats3_copy(&matrix_current._41, &spin_points[5].x);
            matrix_translate(&spin_sway.x);
            matrix_rotate_y_radians(
                DEGREES_RADIANS((float)state->move_steps * 0.6F) +
                HALF_TURN_RADIANS);
            return 1;
        }
        case SPIN_SWING_OUT_AT_5:
            floats3_copy(&matrix_current._41, &spin_points[5].x);
            matrix_translate(&spin_sway.x);
            matrix_rotate_x(SWING_OUT_AT_5_TILT);
            matrix_rotate_y_radians(-DEGREES_RADIANS(
                (float)state->move_steps * 1.9977778F + 450.0F));
            matrix_translate_xyz(SWING_OUT_AT_5_DISTANCE, 0.0F, 0.0F);
            return 1;
        case SPIN_SWAY_AT_7:
            spin_sway.z = sin(DEGREES_RADIANS(
                              (float)state->move_steps * 0.7991111F + 180.0F)) *
                          SWAY_AT_7_REACH_Z;
            floats3_copy(&matrix_current._41, &spin_points[7].x);
            matrix_translate(&spin_sway.x);
            matrix_rotate_y_radians(
                DEGREES_RADIANS((float)state->move_steps * 0.6F) +
                HALF_TURN_RADIANS);
            return 1;
        case SPIN_SWING_OUT_AT_7:
            floats3_copy(&matrix_current._41, &spin_points[7].x);
            matrix_translate(&spin_sway.x);
            matrix_rotate_x(SWING_OUT_AT_7_TILT);
            matrix_rotate_y_radians(-DEGREES_RADIANS(
                (float)state->move_steps * 1.9977778F + 540.0F));
            matrix_translate_xyz(SWING_OUT_AT_7_DISTANCE, 0.0F, 0.0F);
            return 1;
        }
    } else {
        matrix_load_at(&unit->matrices[0], unit->position);
        Vector toward;
        point_transform_inline(&toward.x, &spin_points[part].x,
                               &matrix_current);
        vector_subtract(&toward, &camera.position, &toward);
        Vector up = {0.0F, 1.0F, 0.0F, 0.0F};
        Vector side;
        vector_cross_inline(&side, &up, &toward);
        vector_cross_inline(&up, &toward, &side);
        vector_normalize(&side, &side);
        vector_normalize(&up, &up);
        vector_normalize(&toward, &toward);
        __declspec(align(16)) Matrix facing;
        matrix_copy_inline(&facing, &matrix_base);
        matrix_set_axes(&facing, &side, &up, &toward);
        matrix_copy_inline(&matrix_current, &facing);
        // @hack redundant: the test of used, which this step set above
        if (state->parts[part].used && unit->part_nodes[part]) {
            unit->part_nodes[part]->fade_level = 1.0F;
        }
    }
    floats3_copy(&matrix_current._41, &spin_points[part].x);
    return 1;
}

// the turn is found in the world, and then taken into the object's space
int part_step_face_player(int index, PartStep *step, int part)
{
    Unit *unit = &units[index];
    ObjectState *state = &object_states[units[index].record];
    int result = 1;
    state->parts[part].used = 1;
    state->parts[part].entry = part;
    Vector forward = {0.0F, 0.0F, 1.0F, 1.0F};
    if (!unit->fresh && units[0].carrier == index) {
        result = 0;
    } else {
        Vector to;
        vector_subtract(&to, &units[0].positions[0], &unit->positions[0]);
        float tilt, turn;
        vector_turn_and_tilt(&forward, &to, &tilt, &turn);
        matrix_rotate_y_radians(turn);
        __declspec(align(16)) Matrix inverse;
        matrix_inverse_rigid(&inverse, &unit->matrices[0]);
        matrix_product(&matrix_current, &inverse, &matrix_current);
        floats3_copy(&matrix_current._41, state->parts[part].position);
    }
    return result;
}

#define PIN_TURNED_ENTRY 2

int part_step_pin_turned(int index, PartStep *step, int part)
{
    Unit *unit = &units[index];
    ObjectState *state = &object_states[units[index].record];
    state->parts[part].used = 1;
    state->parts[part].entry = PIN_TURNED_ENTRY;
    matrix_load_at(&unit->matrices[0], unit->position);
    matrix_invert_rigid();
    Vector point;
    point_transform_inline(&point.x, &pin_points_turned[unit->number].x,
                           &matrix_current);
    matrix_current._41 = point.x;
    matrix_current._42 = point.y;
    matrix_current._43 = point.z;
    matrix_rotate_y_radians(DEGREES_RADIANS(pin_points_turned[unit->number].w));
    return 1;
}

#define TILT_ENTRY 3
#define TILT_FADE_IN_MOVE 6 // the move the part also fades in over
#define TILT_STEPS 40
#define TILT_DEGREES 90.0F

int part_step_tilt_settle(int index, PartStep *step, int part)
{
    Unit *unit = &units[index];
    ObjectState *state = &object_states[units[index].record];
    state->parts[part].used = 1;
    state->parts[part].entry = TILT_ENTRY;
    Vector origin = {0.0F, 0.0F, 0.0F};
    if (unit->move == TILT_FADE_IN_MOVE) {
        ModelNode *node = unit->part_nodes[part];
        if (node) {
            node->fade_level = (float)state->move_steps * (1.0F / TILT_STEPS);
        }
    }
    float tilt = 0.0F;
    if (state->move_steps < TILT_STEPS) {
        tilt = (1.0F - (float)state->move_steps * (1.0F / TILT_STEPS)) *
               TILT_DEGREES;
    }
    matrix_current._41 = origin.x;
    matrix_current._42 = origin.y;
    matrix_current._43 = origin.z;
    matrix_rotate_x(angle_from_degrees_by_reciprocal(tilt));
    return 1;
}

// return the unit's spring. if it has none, take a free one for it, at rest, or
// return null for none
PointSpring *point_spring_take(Unit *unit)
{
    PointSpring *spring = 0;
    for (int i = 0; i < POINT_SPRINGS; i++) {
        if (point_springs[i].used && unit == point_springs[i].unit) {
            spring = &point_springs[i];
            break;
        }
    }
    if (spring) {
        return spring;
    }
    for (int i = 0; i < POINT_SPRINGS; i++) {
        if (!point_springs[i].used) {
            spring = &point_springs[i];
            spring->stretch[0] = spring->stretch[1] = spring->speed[0] =
                spring->speed[1] = 0.0F;
            spring->used = 1;
            spring->unit = unit;
            spring->frame = system_state.frame_count;
            floats3_copy(spring->position, unit->position);
            vector_set(&spring->moved, 0.0F, 0.0F, 0.0F, 1.0F);
            break;
        }
    }
    return spring;
}

void point_spring_release(void *taken)
{
    PointSpring *spring = (PointSpring *)taken;
    if (spring) {
        spring->used = 0;
    }
}

// return a spring's next speed along an axis. change is how much farther the
// object moved along it this frame than the last
static inline float spring_speed_next(float speed, float stretch, float change)
{
    return speed * spring_speed_kept - spring_inertia * change -
           stretch * spring_stiffness;
}

void point_spring_step(PointSpring *spring)
{
    if (system_state.frame_count == spring->frame) {
        return;
    }
    Unit *unit = spring->unit;
    Vector moved;
    floats3_subtract(&moved.x, unit->position, spring->position);
    Vector change;
    floats3_subtract(&change.x, &moved.x, &spring->moved.x);
    spring->speed[0] =
        spring_speed_next(spring->speed[0], spring->stretch[0], change.x);
    spring->speed[1] =
        spring_speed_next(spring->speed[1], spring->stretch[1], change.z);
    spring->stretch[0] += spring->speed[0];
    spring->stretch[1] += spring->speed[1];
    floats3_copy(spring->position, unit->position);
    floats3_copy(&spring->moved.x, &moved.x);
    spring->frame = system_state.frame_count;
}

#define SPRING_TAKEN 1 // the spring's place in ObjectState.taken
#define LEAN_TILT 0.5F // tilt against horizontal stretch
#define LEAN_TILT_APART 1.5F // tilt factor when the two heights differ

// the part y axis is world up, tilted against the stretch and taken into the
// space of the current map frame
//
// @hack spelling: each arm loads the inverse and builds the axes, though one
// load before the test and one build after it would cover every arm
void part_command_spring_lean(int index, ObjectCommand *command, int part)
{
    ObjectState *state = &object_states[units[index].record];
    if (!state->taken[SPRING_TAKEN].taken) {
        state->taken[SPRING_TAKEN].taken = point_spring_take(&units[index]);
        if (!state->taken[SPRING_TAKEN].taken) {
            return;
        }
        state->taken[SPRING_TAKEN].release = point_spring_release;
    }
    float from = FIXED_FLOAT(command->words[0]);
    float to = FIXED_FLOAT(command->words[1]);
    PointSpring *spring = (PointSpring *)state->taken[SPRING_TAKEN].taken;
    point_spring_step(spring);
    Vector up;
    Vector right;
    Vector ahead;
    __declspec(align(16)) Matrix lean;
    Vector reach;
    Vector place;
    if (from == to) {
        matrix_load_inverse(&map_frames[map_frame_current].to_world);
        up.x = spring->stretch[0] * -LEAN_TILT;
        up.y = 1.0F;
        up.z = spring->stretch[1] * -LEAN_TILT;
        matrix_transform_direction(&matrix_current, &up.x, &up.x);
        vector_normalize(&up, &up);
        vector_set(&right, 1.0F, 0.0F, 0.0F, 1.0F);
        vector_cross_inline(&ahead, &right, &up);
        vector_normalize(&ahead, &ahead);
        vector_cross_inline(&right, &up, &ahead);
        vector_normalize(&right, &right);
        matrix_copy_inline(&lean, &matrix_base);
        matrix_set_axes(&lean, &right, &up, &ahead);
        matrix_copy_inline(&matrix_current, &lean);
        matrix_current._41 = 0.0F;
        matrix_current._42 = to;
        matrix_current._43 = 0.0F;
    } else {
        matrix_load_inverse(&map_frames[map_frame_current].to_world);
        reach.x = spring->stretch[0] * -LEAN_TILT;
        reach.y = 1.0F;
        reach.z = spring->stretch[1] * -LEAN_TILT;
        matrix_transform_direction(&matrix_current, &reach.x, &reach.x);
        vector_set_length(&reach, &reach, to - from);
        place.x = reach.x;
        place.y = reach.y + from;
        place.z = reach.z;
        up.x = spring->stretch[0] * -LEAN_TILT_APART;
        up.y = 1.0F;
        up.z = spring->stretch[1] * -LEAN_TILT_APART;
        matrix_transform_direction(&matrix_current, &up.x, &up.x);
        vector_normalize(&up, &up);
        vector_set(&right, 1.0F, 0.0F, 0.0F, 1.0F);
        vector_cross_inline(&ahead, &right, &up);
        vector_normalize(&ahead, &ahead);
        vector_cross_inline(&right, &up, &ahead);
        vector_normalize(&right, &right);
        matrix_copy_inline(&lean, &matrix_base);
        matrix_set_axes(&lean, &right, &up, &ahead);
        matrix_copy_inline(&matrix_current, &lean);
        matrix_current._41 = place.x;
        matrix_current._42 = place.y;
        matrix_current._43 = place.z;
    }
    state->parts[part].position[0] = 0.0F;
    state->parts[part].position[1] = 0.0F;
    state->parts[part].position[2] = 0.0F;
}

int part_step_sink(int index, PartStep *step, int part)
{
    ObjectState *state = &object_states[units[index].record];
    int result = 1;
    state->parts[part].entry = part;
    if (state->move_steps >= sink_start) {
        float depth = (1.0F - (float)(state->move_steps - sink_start) /
                                  (float)(sink_end - sink_start)) *
                      sink_depth;
        state->parts[part].used = 1;
        matrix_translate_xyz_z_first(0.0F, 0.0F, depth);
    } else {
        state->parts[part].used = 0;
        result = 0;
    }
    return result;
}

int part_step_follow_previous(int index, PartStep *step, int part)
{
    ObjectState *state = &object_states[units[index].record];
    state->parts[part].entry = part;
    if (state->move_steps >= follow_start) {
        Vector offset = {1.0F, 0.0F, 0.0F, 0.0F};
        int angles[3];
        matrix_angle_units_xyz(
            angles, &state->unit->matrices[UNIT_OWN_MATRICES + part - 1]);
        matrix_push_base();
        matrix_rotate_y(angles[1]);
        matrix_transform_direction(&matrix_current, &offset.x, &offset.x);
        matrix_pop(1);
        vector_scale(&offset, &offset, follow_distance);
        matrix_translate(&offset.x);
        matrix_rotate_y(angles[1] - follow_angle);
        state->parts[part].used = 1;
        return 1;
    }
    state->parts[part].used = 0;
    return 0;
}

int part_step_sink_late(int index, PartStep *step, int part)
{
    ObjectState *state = &object_states[units[index].record];
    int result = 1;
    state->parts[part].entry = part;
    if (state->move_steps >= sink_late_start) {
        float depth = (1.0F - (float)(state->move_steps - sink_late_start) /
                                  (float)(sink_late_end - sink_late_start)) *
                      sink_late_depth;
        state->parts[part].used = 1;
        matrix_translate_xyz_z_first(0.0F, 0.0F, depth);
    } else {
        state->parts[part].used = 0;
        result = 0;
    }
    return result;
}

#define CIRCUIT_STEPS 1440 // of the clock, in eight stretches
#define STRETCH_STEPS 180

// a figure eight through the origin: a loop toward +z, then one toward -z. a
// loop goes out to x = 4 along a quarter of a sine, passes through a cusp on
// the z axis along two halves of a cycloid arch, and returns from x = -4 along
// a quarter of a sine. dx and dz are both 0 at a cusp, so the code sets the
// turn there by hand
//
// @hack spelling: the arches take sines from the double sin and narrow them.
// the float sin skips the narrowing
int part_step_circuit(int index, PartStep *step, int part)
{
    ObjectState *state = &object_states[units[index].record];
    int at = (int)state->clock % CIRCUIT_STEPS;
    state->parts[part].used = 1;
    state->parts[part].entry = part;
    Vector place;
    float dx, dz;
    if (at < STRETCH_STEPS) {
        place.x = sin(at * 0.008726646F) * 4.0F;
        place.z = at * 0.016666668F;
        dx = cos(at * 0.008726646F) * 0.034906585F;
        dz = 0.016666668F;
    } else if (at < 2 * STRETCH_STEPS) {
        float a = at * DEGREES_TO_RADIANS;
        float c = 1.0F - cos(a);
        place.x = c + c;
        float s = (float)sin((double)a);
        place.z = (a - s) * 0.95492965F;
        dx = s + s;
        dz = c * 0.95492965F;
    } else if (at < 3 * STRETCH_STEPS) {
        float a = (at - 2 * STRETCH_STEPS) * DEGREES_TO_RADIANS;
        float c = 1.0F - cos(a);
        place.x = c * -2.0F;
        float s = (float)sin((double)a);
        place.z = 6.0F - (a - s) * 0.95492965F;
        dx = s * -2.0F;
        dz = c * -0.95492965F;
    } else if (at < 4 * STRETCH_STEPS) {
        place.x = sin((at - 2 * STRETCH_STEPS) * 0.008726646F) * -4.0F;
        place.z = 6.0F - (at - 2 * STRETCH_STEPS) * 0.016666668F;
        dx = cos((at - 2 * STRETCH_STEPS) * 0.008726646F) * -0.034906585F;
        dz = -0.016666668F;
    } else if (at < 5 * STRETCH_STEPS) {
        place.x = sin((at - 4 * STRETCH_STEPS) * 0.008726646F) * 4.0F;
        place.z = (at - 4 * STRETCH_STEPS) * -0.016666668F;
        dx = cos((at - 4 * STRETCH_STEPS) * 0.008726646F) * 0.034906585F;
        dz = -0.016666668F;
    } else if (at < 6 * STRETCH_STEPS) {
        float a = (at - 4 * STRETCH_STEPS) * DEGREES_TO_RADIANS;
        float c = 1.0F - cos(a);
        place.x = c + c;
        float s = (float)sin((double)a);
        place.z = (a - s) * -0.95492965F;
        dx = s + s;
        dz = c * -0.95492965F;
    } else if (at < 7 * STRETCH_STEPS) {
        float a = (at - 6 * STRETCH_STEPS) * DEGREES_TO_RADIANS;
        float c = 1.0F - cos(a);
        place.x = c * -2.0F;
        float s = (float)sin((double)a);
        place.z = (a - s) * 0.95492965F - 6.0F;
        dx = s * -2.0F;
        dz = c * 0.95492965F;
    } else {
        place.x = sin((at - 6 * STRETCH_STEPS) * 0.008726646F) * -4.0F;
        place.z = (at - 6 * STRETCH_STEPS) * 0.016666668F - 6.0F;
        dx = cos((at - 6 * STRETCH_STEPS) * 0.008726646F) * -0.034906585F;
        dz = 0.016666668F;
    }
    place.y = 0.0F;
    matrix_translate_xyz(place.x, place.y, place.z);
    if (at == 6 * STRETCH_STEPS) {
        matrix_rotate_y_radians(TURN_RADIANS * 0.75F);
    } else if (at == 2 * STRETCH_STEPS) {
        matrix_rotate_y_radians(TURN_RADIANS * 0.75F);
    } else {
        matrix_rotate_y_radians(atan2(dx, dz));
    }
    if (!world_paused) {
        state->clock += 1.0F;
    }
    return 1;
}

// the swing goes from 0 to SWING_DEGREES and back, slow at each end
int part_step_swing(int index, PartStep *step, int part)
{
    ObjectState *state = &object_states[units[index].record];
    state->parts[part].used = 1;
    state->parts[part].entry = part;
    if (part == 0) {
        state->clock += 1.0F;
        if (state->clock >= SWING_WRAP) {
            state->clock = 0.0F;
        }
    }
#ifdef NGB_ARM64
    // past the last case, as on the clock's first step
    float swing = 0.0F;
#else
    float swing;
#endif
    if (state->clock < 10.0F) {
        swing = state->clock * state->clock * 0.08602941F;
    } else if (state->clock < 35.0F) {
        swing = (state->clock - 10.0F + 5.0F) * SWING_SPEED;
    } else if (state->clock < 60.0F) {
        float d = state->clock - 35.0F;
        swing = (((25.0F - d) * 0.04F + 1.0F) * d * 0.5F + 30.0F) * SWING_SPEED;
    } else if (state->clock < 70.0F) {
        float d = state->clock - 60.0F;
        swing = d * d * -0.08602941F;
        swing += SWING_DEGREES;
    } else if (state->clock < 95.0F) {
        swing = (state->clock - 70.0F + 5.0F) * -SWING_SPEED;
        swing += SWING_DEGREES;
    } else if (state->clock < SWING_STEPS) {
        float d = state->clock - 95.0F;
        swing =
            (((25.0F - d) * 0.04F + 1.0F) * d * 0.5F + 30.0F) * -SWING_SPEED;
        swing += SWING_DEGREES;
    }
    // @bug uninitialized: no case sets swing at or beyond SWING_STEPS. part 0
    // resets the clock earlier, so only another step or command can advance it
    // that far
    matrix_rotate_x_radians(DEGREES_RADIANS(swing - SWING_DEGREES / 2));
    if (part == 0) {
        matrix_translate_xyz(0.0F, -SWING_HANG, 0.0F);
    }
    return 1;
}

#define SWING_SLOW_RATE 0.4F // clock units per step

int part_step_swing_slow(int index, PartStep *step, int part)
{
    ObjectState *state = &object_states[units[index].record];
    state->parts[part].used = 1;
    state->parts[part].entry = part;
    if (part == 0) {
        state->clock += SWING_SLOW_RATE;
        if (state->clock >= SWING_WRAP) {
            state->clock = 0.0F;
        }
    }
#ifdef NGB_ARM64
    // past the last case, as on the clock's first step
    float swing = 0.0F;
#else
    float swing;
#endif
    if (state->clock < 10.0F) {
        swing = state->clock * state->clock * 0.08602941F;
    } else if (state->clock < 35.0F) {
        swing = (state->clock - 10.0F + 5.0F) * SWING_SPEED;
    } else if (state->clock < 60.0F) {
        float d = state->clock - 35.0F;
        swing = (((25.0F - d) * 0.04F + 1.0F) * d * 0.5F + 30.0F) * SWING_SPEED;
    } else if (state->clock < 70.0F) {
        float d = state->clock - 60.0F;
        swing = d * d * -0.08602941F;
        swing += SWING_DEGREES;
    } else if (state->clock < 95.0F) {
        swing = (state->clock - 70.0F + 5.0F) * -SWING_SPEED;
        swing += SWING_DEGREES;
    } else if (state->clock < SWING_STEPS) {
        float d = state->clock - 95.0F;
        swing =
            (((25.0F - d) * 0.04F + 1.0F) * d * 0.5F + 30.0F) * -SWING_SPEED;
        swing += SWING_DEGREES;
    }
    // @bug uninitialized: swing is unset for a clock of SWING_STEPS or more, as
    // in part_step_swing
    matrix_rotate_x_radians(DEGREES_RADIANS(swing - SWING_DEGREES / 2));
    if (part == 0) {
        matrix_translate_xyz(0.0F, -SWING_HANG, 0.0F);
    }
    return 1;
}

// @hack redundant: the test of the turn's sign. both loops in order give the
// same snapped turn
int part_step_face_player_snapped(int index, PartStep *step, int part)
{
    Unit *unit = &units[index];
    ObjectState *state = &object_states[units[index].record];
    int result = 1;
    state->parts[part].used = 1;
    state->parts[part].entry = part;
    Vector forward = {0.0F, 0.0F, 1.0F, 1.0F};
    if (!unit->fresh && units[0].carrier == index) {
        result = 0;
    } else {
        Vector to;
        vector_subtract(&to, &units[0].positions[0], &unit->positions[0]);
        float tilt, turn;
        vector_turn_and_tilt(&forward, &to, &tilt, &turn);
        if (turn < 0.0F) {
            while (turn < 0.0F) {
                turn += TURN_RADIANS;
            }
        } else {
            while (turn >= TURN_RADIANS) {
                turn -= TURN_RADIANS;
            }
        }
        if (turn >= TURN_RADIANS / 8 && turn < TURN_RADIANS * 0.375F) {
            turn = QUARTER_TURN_RADIANS;
        } else if (turn >= TURN_RADIANS * 0.375F &&
                   turn < TURN_RADIANS * 0.625F) {
            turn = HALF_TURN_RADIANS;
        } else if (turn >= TURN_RADIANS * 0.625F &&
                   turn < TURN_RADIANS * 0.875F) {
            turn = TURN_RADIANS * 0.75F;
        } else {
            turn = 0.0F;
        }
        matrix_rotate_y_radians(turn);
        __declspec(align(16)) Matrix inverse;
        matrix_inverse_rigid(&inverse, &unit->matrices[0]);
        matrix_product(&matrix_current, &inverse, &matrix_current);
        floats3_copy(&matrix_current._41, state->parts[part].position);
    }
    return result;
}

int part_step_origin(int index, PartStep *step, int part)
{
    ObjectState *state = &object_states[units[index].record];
    state->parts[part].entry = part;
    state->parts[part].used = 1;
    Vector origin = {0.0F, 0.0F, 0.0F};
    matrix_current._41 = origin.x;
    matrix_current._42 = origin.y;
    matrix_current._43 = origin.z;
    return 1;
}

#define EMIT_FADE_STEPS 7
#define EMIT_COLOR 5 // its place in effect_colors
#define EMIT_MESH 0x96
#define EMIT_SCATTER 0.8F

// scatter particles at radius EMIT_SCATTER around a point one unit toward the
// camera. flip the random offset toward the camera, then upward. the second
// flip can point away from a camera below
int part_step_emit_toward_camera(int index, PartStep *step, int part)
{
    ObjectState *state = &object_states[units[index].record];
    Particle particle;
    particle_reset(&particle);
#ifdef NGB_ARM64
    // none from step 120. the xbox takes what the stack holds
    unsigned int count = 0;
#else
    unsigned int count;
#endif
    if (state->move_steps < 80) {
        count = 5;
        particle.life = 20;
    } else if (state->move_steps < 100) {
        count = 3;
        particle.life = 30;
    } else if (state->move_steps < 120) {
        count = 2;
        particle.life = 40;
    }
    // @bug uninitialized: step 120 and later leave count unset. the resulting
    // particles have life 0 and persist until removed
    particle.buffered = 1;
    particle.trail_count = 0;
    particle.color = color_pack(effect_colors[EMIT_COLOR]);
    particle.fall = -1e-05F;
    particle.model = (Model *)loaded_files[LOADED_MODEL].data;
    particle.meshes = 0;
    particle.kind = EFFECT_REVIVE;
    particle.sets_states = 1;
    particle.faces_camera = 1;
    particle.alpha = 0.0F;
    particle.follow_fade_in = EMIT_FADE_STEPS;
    particle.follow_fade_out = particle.life - EMIT_FADE_STEPS;
    float size = random_fraction() * 0.1F + 0.3F;
    particle.vars[0].x = size;
    particle.vars[0].y = size;
    particle.vars[0].z = size;
    particle.vars[0].w = 1.0F;
    particle.vars[1].x = size;
    particle.vars[1].y = size;
    particle.vars[1].z = size;
    particle.vars[1].w = 1.0F;
    particle.mesh = EMIT_MESH;
    Vector toward;
    vector_subtract(&toward, &camera.position, &units[index].positions[0]);
    for (unsigned int i = 0; i < count; i++) {
        // @hack redundant: each mask by RAND_MAX, which rand never passes
        int turn = (rand() & RAND_MAX) * (ANGLE_TURN / (RAND_MAX + 1));
        int climb = (rand() & RAND_MAX) * (ANGLE_TURN / (RAND_MAX + 1));
        Vector direction;
        vector_set_length(&direction, &toward, 1.0F);
        Vector offset;
        offset.x = cos(turn * ANGLE_TO_RADIANS) *
                   cos(climb * ANGLE_TO_RADIANS) * EMIT_SCATTER;
        offset.y = sin(turn * ANGLE_TO_RADIANS) *
                   cos(climb * ANGLE_TO_RADIANS) * EMIT_SCATTER;
        offset.z = sin(climb * ANGLE_TO_RADIANS) * EMIT_SCATTER;
        if (vector_dot_inline(&toward, &offset) < 0.0F) {
            offset.x = -offset.x;
            offset.y = -offset.y;
            offset.z = -offset.z;
        }
        if (offset.y < 0.0F) {
            offset.y = -offset.y;
        }
        vector_add(&direction, &direction, &offset);
        Vector origin;
        vector_copy3(&origin, &units[index].positions[0]);
        floats3_add(&particle.position.x, &direction.x, &origin.x);
        particle.velocity.x = 0.0F;
        particle.velocity.y = 0.0F;
        particle.velocity.z = 0.0F;
        Vector spread;
        point_set(&spread, 0.0F, 0.0F, 0.0F);
        particle_emit(follow_part_particles, &particle, &spread.x);
    }
    return 1;
}

// degrees a step of the wobble's wave
#define EASE_Y_WOBBLE_DEGREES 90
#define EASE_Y_WOBBLE 0.02F

void part_command_ease_y(int index, ObjectCommand *command, int part)
{
    ObjectState *state = &object_states[units[index].record];
    float from = FIXED_FLOAT(command->words[0]);
    float to = FIXED_FLOAT(command->words[1]);
    float steps = (float)command->words[2];
    float share = (float)state->move_steps / steps;
    float left = level_clamp(1.0F - share * share);
    float gone = 1.0F - left;
    float wobble = sin(angle_radians(angle_from_degrees_by_reciprocal(
                       state->move_steps * EASE_Y_WOBBLE_DEGREES))) *
                   gone;
    float eased = wobble * EASE_Y_WOBBLE + gone;
    state->parts[part].position[1] = lerp(from, to, eased);
}

int part_step_pin_entry_11(int index, PartStep *step, int part)
{
    Unit *unit = &units[index];
    ObjectState *state = &object_states[units[index].record];
    state->parts[part].used = 0;
    state->parts[part].entry = 11;
    matrix_load_at(&unit->matrices[0], unit->position);
    matrix_invert_rigid();
    Vector point;
    point_transform_inline(&point.x, &pin_points_entry_11[unit->number].x,
                           &matrix_current);
    matrix_current._41 = point.x;
    matrix_current._42 = point.y;
    matrix_current._43 = point.z;
    return 1;
}

int part_step_pin_entry_0(int index, PartStep *step, int part)
{
    Unit *unit = &units[index];
    ObjectState *state = &object_states[units[index].record];
    state->parts[part].used = 0;
    state->parts[part].entry = 0;
    matrix_load_at(&unit->matrices[0], unit->position);
    matrix_invert_rigid();
    Vector point;
    point_transform_inline(&point.x, &pin_points_entry_0[unit->number].x,
                           &matrix_current);
    matrix_current._41 = point.x;
    matrix_current._42 = point.y;
    matrix_current._43 = point.z;
    return 1;
}

void object_parts_place(int index, const Vector *points)
{
    ObjectState *state = &object_states[units[index].record];
    for (int i = 0; i < state->part_count; i++) {
        matrix_copy_inline(&state->parts[i].matrix, &matrix_base);
        matrix_push_base_inline();
        state->parts[i].used = 1;
        floats3_copy(state->parts[i].position, &points[i].x);
        state->parts[i].entry = i;
        state->parts[i].position[3] = 1.0F;
        floats3_copy(&matrix_current.m[12], state->parts[i].position);
        matrix_copy_inline(&state->unit->matrices[UNIT_OWN_MATRICES + i],
                           &matrix_current);
        vector_copy(
            &state->unit->points[i],
            (Vector *)&state->unit->matrices[UNIT_OWN_MATRICES + i]._41);
        matrix_stack_pop();
    }
}

void object_parts_place_tracked(int index, const Vector *points,
                                PartTrack **tracks)
{
    ObjectState *state = &object_states[units[index].record];
    for (int i = 0; i < state->part_count; i++) {
        PartTrack *track = tracks[i];
        matrix_copy_inline(&state->parts[i].matrix, &matrix_base);
        matrix_push_base_inline();
        state->parts[i].used = 1;
        floats3_copy(state->parts[i].position, &points[i].x);
        state->parts[i].entry = i;
        unsigned int step = state->move_steps;
        if (track->angles[0]) {
            matrix_rotate_x(angle_from_degrees(track->angles[0][step]));
        }
        if (track->angles[1]) {
            matrix_rotate_y(angle_from_degrees(track->angles[1][step]));
        }
        if (track->angles[2]) {
            matrix_rotate_z(angle_from_degrees(track->angles[2][step]));
        }
        if (track->offsets[0]) {
            state->parts[i].position[0] += track->offsets[0][step];
        }
        if (track->offsets[1]) {
            state->parts[i].position[1] += track->offsets[1][step];
        }
        if (track->offsets[2]) {
            state->parts[i].position[2] += track->offsets[2][step];
        }
        state->parts[i].position[3] = 1.0F;
        floats3_copy(&matrix_current._41, state->parts[i].position);
        matrix_copy_inline(&state->unit->matrices[UNIT_OWN_MATRICES + i],
                           &matrix_current);
        vector_copy(
            &state->unit->points[i],
            (Vector *)&state->unit->matrices[UNIT_OWN_MATRICES + i]._41);
        matrix_stack_pop();
    }
}

void object_play_motion(int index, int motion)
{
    ObjectState *state = &object_states[units[index].record];
    state->unit->motion_request = MOTION_REQUEST_START;
    state->unit->motion = motion;
}

void object_parts_place_at(int index, const Vector *points, PartTrack **tracks,
                           int step)
{
    ObjectState *state = &object_states[units[index].record];
    for (int i = 0; i < state->part_count; i++) {
        PartTrack *track = tracks[i];
        matrix_copy_inline(&state->parts[i].matrix, &matrix_base);
        matrix_push_base_inline();
        state->parts[i].used = 1;
        floats3_copy(state->parts[i].position, &points[i].x);
        state->parts[i].entry = i;
        if (track->angles[0]) {
            matrix_rotate_x(angle_from_degrees(track->angles[0][step]));
        }
        if (track->angles[1]) {
            matrix_rotate_y(angle_from_degrees(track->angles[1][step]));
        }
        if (track->angles[2]) {
            matrix_rotate_z(angle_from_degrees(track->angles[2][step]));
        }
        if (track->offsets[0]) {
            state->parts[i].position[0] += track->offsets[0][step];
        }
        if (track->offsets[1]) {
            state->parts[i].position[1] += track->offsets[1][step];
        }
        if (track->offsets[2]) {
            state->parts[i].position[2] += track->offsets[2][step];
        }
        state->parts[i].position[3] = 1.0F;
        floats3_copy(&matrix_current._41, state->parts[i].position);
        matrix_copy_inline(&state->unit->matrices[UNIT_OWN_MATRICES + i],
                           &matrix_current);
        vector_copy(
            &state->unit->points[i],
            (Vector *)&state->unit->matrices[UNIT_OWN_MATRICES + i]._41);
        matrix_stack_pop();
    }
}
