#include <stdlib.h>
#include "ai/aim.h"
#include "collision/probe.h"
#include "item/aim.h"
#include "item/current.h"
#include "item/script/move.h"
#include "item/script/script.h"
#include "item/script/velocity.h"
#include "item/state.h"
#include "item/unit.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "unit/unit.h"

void item_velocity_hold(void);

void item_command_targets_from_owner(ItemBareCommand **at)
{
    ItemBareCommand *command = *at;
    ItemState *state = item_current_state;
    state->target.w = 1.0F;
    state->target_next.w = 1.0F;
    if (!aim_pattern_point(&state->target.x, state->owner, 0)) {
        item_unit_request(item_current_index, ITEM_MOVE_GONE);
    } else if (!aim_pattern_point(&state->target_next.x, state->owner, 1)) {
        item_unit_request(item_current_index, ITEM_MOVE_GONE);
    }
    *at = command + 1;
}

void item_command_targets_at_origin(ItemBareCommand **at)
{
    ItemBareCommand *command = *at;
    ItemState *state = item_current_state;
    vector_copy3(&state->target, &state->origin);
    state->target.w = 1.0F;
    vector_copy3(&state->target_next, &state->target);
    *at = command + 1;
}

// the _TIMED kinds' steer limits, in degrees a step, which no angle passes
#define STEER_TIMED_LIMIT TURN_DEGREES

void item_command_steer_start(ItemSteerCommand **at)
{
    ItemSteerCommand *command = *at;
    ItemState *state = item_current_state;
    state->steer = command;
    if (command->kind == ITEM_STEER_AIM_TIMED ||
        command->kind == ITEM_STEER_OWNER_TIMED ||
        command->kind == ITEM_STEER_OWNER_TIMED_SHARP ||
        command->kind == ITEM_STEER_OWNER_TIMED_SNAP ||
        command->kind == ITEM_STEER_PLAYER_TIMED) {
        state->steer_limits[0] = STEER_TIMED_LIMIT;
        state->steer_limits[1] = STEER_TIMED_LIMIT;
        state->steer_limits[2] = STEER_TIMED_LIMIT;
    } else {
        state->steer_limits[0] = command->limits[0];
        state->steer_limits[1] = command->limits[1];
        state->steer_limits[2] = command->limits[2];
    }
    if (command->speed >= 0.0F) {
        state->speed = command->speed;
    }
    state->steer_steps = 0;
    state->steer_ahead = 0;
    item_unit_ahead(&state->velocity, &state->target);
    state->snap = 0;
    *at = command + 1;
}

#define HEAD_PAST_HIT 0.01F

void item_command_head_for_target(ItemHeadCommand **at)
{
    ItemHeadCommand *command = *at;
    Vector *target = &item_current_state->target;
    Vector *origin = &item_current_state->origin;
    Vector direction;
    direction_between_inline(&direction, target, origin);
    if (command->mode != ITEM_HEAD_MOVE && command->mode != ITEM_HEAD_SNAP) {
        matrix_rotation_toward(&item_current_unit->matrices[0], &direction);
    }
    if (command->mode == ITEM_HEAD_TURN_AND_MOVE ||
        command->mode == ITEM_HEAD_MOVE) {
        item_current_state->snap = 0;
        vector_scale(&direction, &direction, command->speed);
        vector_copy3(&item_current_state->velocity, &direction);
        item_current_state->speed = command->speed;
    } else {
        if (command->mode == ITEM_HEAD_TURN_AND_SNAP_TO_HIT) {
            Vector hit;
            if (probe_segment(item_current_unit, &origin->x, &target->x, &hit,
                              0, 0, 0)) {
                direction_between(&direction, &hit, origin);
                vector_scale(&direction, &direction, HEAD_PAST_HIT);
                vector_add(&hit, &hit, &direction);
                vector_copy3(&item_current_state->target, &hit);
            }
        }
        item_current_state->snap = 1;
    }
    vector_set(&item_current_state->limit, 0.0F, 0.0F, 0.0F, 1.0F);
    vector_set(&item_current_state->acceleration, 0.0F, 0.0F, 0.0F, 1.0F);
    *at = command + 1;
}

void matrix_rotation_toward(Matrix *to, Vector *direction)
{
    Vector forward;
    float tilt;
    float turn;
    vector_set(&forward, 0.0F, 0.0F, 1.0F, 1.0F);
    matrix_push_base();
    matrix_transform_direction(&matrix_current, &direction->x, &direction->x);
    if (direction->x == 0.0F && direction->y == 0.0F && direction->z == 0.0F) {
        vector_set(direction, 0.0F, 0.0F, 1.0F, 1.0F);
    }
    vector_normalize(direction, direction);
    vector_turn_and_tilt(&forward, direction, &tilt, &turn);
    matrix_rotate_y_radians(turn);
    matrix_rotate_x_radians(tilt);
    matrix_copy_rotation(to->m, matrix_current.m);
    matrix_pop(1);
}

void item_command_step_between_targets(ItemValueCommand **at)
{
    ItemValueCommand *command = *at;
    ItemState *state = item_current_state;
    float from_x = state->target.x;
    float from_y = state->target.y;
    float from_z = state->target.z;
    float to_x = state->target_next.x;
    float to_y = state->target_next.y;
    float to_z = state->target_next.z;
    unsigned short steps = command->value;
    if (!steps) {
        steps = 1;
    }
    state->velocity.x = (to_x - from_x) / steps;
    state->velocity.y = (to_y - from_y) / steps;
    state->velocity.z = (to_z - from_z) / steps;
    state->snap = 0;
    *at = command + 1;
}

// lower bound for speed and distance divisors in item_command_arc
#define ARC_LEAST 0.001F

void item_command_arc(ItemArcCommand **at)
{
    ItemArcCommand *command = *at;
    // @hack redundant: the mode != 0 test adds nothing to the ITEM_ARC_RISE
    // test beside it
    if (command->mode != 0 && command->mode == ITEM_ARC_RISE) {
        ItemState *state = item_current_state;
        float distance = vector_distance(&state->target, &state->origin);
        float far_distance = command->distance;
        if (far_distance < ARC_LEAST) {
            far_distance = ARC_LEAST;
        }
        float height = (command->far_height - command->near_height) *
                           (distance / far_distance) +
                       command->near_height;
        float speed = state->speed;
        if (speed < ARC_LEAST) {
            speed = ARC_LEAST;
        }
        int rise_steps = (int)(distance / speed * 0.5F);
        // the rise loses one share per step. total shares sum 1 through
        // rise_steps
        int shares;
        if (rise_steps & 1) {
            shares = ((rise_steps - 1) / 2 + 1) * rise_steps;
        } else {
            shares = rise_steps / 2 * (rise_steps + 1);
        }
        if (shares == 0) {
            shares = 1;
        }
        float share = height / shares;
        state->acceleration.x = 0.0F;
        state->acceleration.z = 0.0F;
        state->acceleration.w = 1.0F;
        state->acceleration.y = share;
        state->velocity.y += rise_steps * share;
    }
    *at = command + 1;
}

// the swing of ITEM_ORBIT_SWING is below this, in whole degrees either way
#define ORBIT_SWING_BOUND 30

void item_command_orbit_start(ItemOrbitCommand **at)
{
    ItemOrbitCommand *command = *at;
    unsigned short mode = command->mode;
    item_current_state->speed = command->speed;
    item_current_state->orbit.limit = command->limit;
    item_current_state->orbit.degrees[0] = command->degrees[0];
    item_current_state->orbit.degrees[1] = command->degrees[1];
    if (mode & ITEM_ORBIT_RANDOM_SIGNS) {
        if (rand() & 1) {
            item_current_state->orbit.degrees[0] =
                -item_current_state->orbit.degrees[0];
        }
        if (rand() & 1) {
            item_current_state->orbit.degrees[1] =
                -item_current_state->orbit.degrees[1];
        }
    }
    mode &= ~ITEM_ORBIT_RANDOM_SIGNS;
    unsigned char unit;
    // @bug uninitialized: an about past ITEM_ORBIT_TARGET leaves unit unset
    if (command->about == ITEM_ORBIT_FIRST_OWNER) {
        unit = item_current_state->first_owner;
    } else if (command->about == ITEM_ORBIT_TARGET) {
        unit = item_current_state->target_index;
    }
    item_current_state->orbit_aim[0] = unit;
    item_current_state->orbit_aim[1] = ITEM_ORBIT_AIM_POSITION;
    Vector point;
    // @bug memory: an orbit about UNIT_NONE reads past the units
    vector_copy3(&point, &units[unit].positions[0]);
    if (command->point != ITEM_ORBIT_POSITION) {
        item_current_state->orbit_aim[1] = command->point;
        vector_copy3(&point, &units[unit].points[command->point]);
    }
    __declspec(align(16)) Matrix turn;
    // @bug logic: unit is an unsigned byte, which is never -1, so the arm for
    // no unit never runs
    if (unit != -1) {
        item_current_state->orbit.distance =
            vector_distance(&item_current_unit->positions[0], &point);
        matrix_copy_inline(&turn, &matrix_base);
        float angles[2];
        matrix_point_angles(angles, &point.x, item_current_unit->position,
                            &turn);
        matrix_push_base();
        matrix_rotate_y_radians(angles[1]);
        matrix_rotate_x_radians(angles[0]);
        matrix_copy_rotation(turn.m, matrix_current.m);
        // @hack redundant: mode != 0 repeats what the ITEM_ORBIT_SWING test
        // already checks
        if (mode != 0 && mode == ITEM_ORBIT_SWING) {
            for (int i = 0; i < 2; i++) {
                int swing = rand() % ORBIT_SWING_BOUND;
                if (rand() & 1) {
                    swing = -swing;
                }
                if (i == 0) {
                    matrix_rotate_z_radians(DEGREES_RADIANS((float)swing));
                } else {
                    matrix_rotate_x_radians(DEGREES_RADIANS((float)swing));
                }
            }
            matrix_copy_rotation(turn.m, matrix_current.m);
        }
        matrix_pop(1);
        Matrix *orbit_turn = &item_current_state->orbit_turn;
        matrix_copy_inline(orbit_turn, &turn);
    } else {
        item_current_state->orbit.distance = 0.0F;
        // @hack redundant: the base copied to a turn nothing reads after
        matrix_copy_inline(&turn, &matrix_base);
    }
    *at = command + 1;
}

void item_command_set_velocity(ItemVectorCommand **at)
{
    ItemVectorCommand *command = *at;
    ItemState *state = item_current_state;
    state->snap = 0;
    if (command->local == 0) {
        state->velocity.x = command->vector[0];
        state->velocity.y = command->vector[1];
        state->velocity.z = command->vector[2];
        state->velocity.w = 1.0F;
    } else if (command->local == 1) {
        matrix_push_base();
        matrix_multiply_rotation(matrix_current.m, matrix_current.m,
                                 item_current_unit->matrices[0].m);
        matrix_translate_xyz(command->vector[0], command->vector[1],
                             command->vector[2]);
        Vector turned;
        turned.x = matrix_current.m[12];
        turned.y = matrix_current.m[13];
        turned.z = matrix_current.m[14];
        if (turned.x == 0.0F && turned.y == 0.0F && turned.z == 0.0F) {
            turned.x = 0.0F;
            turned.y = 0.0F;
            turned.z = 1.0F;
        }
        state->velocity.x = turned.x;
        state->velocity.y = turned.y;
        state->velocity.z = turned.z;
        state->velocity.w = 1.0F;
        matrix_pop(1);
    }
    *at = command + 1;
}

void item_command_launch(ItemLaunchCommand **at)
{
    ItemLaunchCommand *command = *at;
    float length;
    if (command->speed < 0.0F) {
        length = vector_distance(&item_current_unit->positions[1],
                                 &item_current_unit->positions[2]);
    } else {
        length = command->speed;
    }
    ItemState *state = item_current_state;
    Vector direction;
    // @bug uninitialized: a toward past ITEM_LAUNCH_TOWARD_TARGET launches
    // along a direction nothing set
    if (command->toward == ITEM_LAUNCH_TOWARD_TARGET) {
        direction_between_inline(&direction, &state->target,
                                 &item_current_unit->positions[0]);
    } else if (command->toward == ITEM_LAUNCH_ALONG_VELOCITY) {
        vector_copy3(&direction, &state->velocity);
        direction.w = 1.0F;
        if (direction.x == 0.0F && direction.y == 0.0F && direction.z == 0.0F) {
            vector_set(&direction, 0.0F, 0.0F, 1.0F, 1.0F);
        }
        vector_normalize(&direction, &direction);
        vector_copy3(&item_current_unit->positions[0],
                     &item_current_unit->positions[1]);
    }
    if (command->turn != ITEM_LAUNCH_UNTURNED) {
        matrix_rotation_toward(&item_current_unit->matrices[0], &direction);
    }
    state->snap = 0;
    Vector scaled;
    vector_scale(&scaled, &direction, length);
    vector_copy3(&state->velocity, &scaled);
    state->speed = length;
    if (command->acceleration > 0.0F) {
        vector_scale(&scaled, &direction, command->acceleration);
        vector_copy3(&state->acceleration, &scaled);
    } else {
        vector_set(&state->acceleration, 0.0F, 0.0F, 0.0F, 1.0F);
    }
    if (command->limit <= 0.0F) {
        length = vector_distance(&item_current_unit->positions[1],
                                 &item_current_unit->positions[2]);
    } else {
        length = command->limit;
    }
    vector_scale(&scaled, &direction, length);
    vector_copy3(&state->limit, &scaled);
    item_velocity_hold();
    *at = command + 1;
}

void item_command_add_velocity(ItemVectorCommand **at)
{
    ItemVectorCommand *command = *at;
    ItemState *state = item_current_state;
    state->velocity.x += command->vector[0];
    state->velocity.y += command->vector[1];
    state->velocity.z += command->vector[2];
    *at = command + 1;
}

void item_command_set_limit(ItemLimitCommand **at)
{
    ItemLimitCommand *command = *at;
    item_current_state->limit.x = command->limit[0];
    item_current_state->limit.y = command->limit[1];
    item_current_state->limit.z = command->limit[2];
    item_current_state->limit.w = 1.0F;
    item_current_state->acceleration.x = command->acceleration[0];
    item_current_state->acceleration.y = command->acceleration[1];
    item_current_state->acceleration.z = command->acceleration[2];
    item_current_state->acceleration.w = 1.0F;
    *at = command + 1;
}

void item_command_accelerate(ItemBareCommand **at)
{
    ItemState *state = item_current_state;
    state->velocity.x += state->acceleration.x;
    state->velocity.y += state->acceleration.y;
    state->velocity.z += state->acceleration.z;
    item_velocity_hold();
    *at += 1;
}

// clamp velocity per axis. a nonnegative limit sets a maximum and a negative
// limit sets a minimum
void item_velocity_hold(void)
{
    float *limit = &item_current_state->limit.x;
    float *velocity = &item_current_state->velocity.x;
    for (int i = 0; i < 3; i++) {
        if (limit[i] >= 0.0F) {
            if (velocity[i] > limit[i]) {
                velocity[i] = limit[i];
            }
        } else if (velocity[i] < limit[i]) {
            velocity[i] = limit[i];
        }
    }
}
