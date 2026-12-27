#include <math.h>
#include "ai/aim.h"
#include "game/play.h"
#include "item/aim.h"
#include "item/current.h"
#include "item/script/move.h"
#include "item/script/script.h"
#include "item/script/show.h"
#include "item/script/turn.h"
#include "item/script/velocity.h"
#include "item/state.h"
#include "item/unit.h"
#include "math/angle.h"
#include "math/float_word.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "unit/fade.h"
#include "unit/unit.h"

void item_command_turn(ItemAnglesCommand **at)
{
    ItemAnglesCommand *command = *at;
    matrix_push_base();
    matrix_multiply_rotation(matrix_current.m, matrix_current.m,
                             item_current_unit->matrices[0].m);
    float degrees = degrees_or_random(&command->y);
    matrix_rotate_y(angle_from_degrees_by_reciprocal(degrees));
    item_current_state->degrees_y = degrees;
    degrees = degrees_or_random(&command->x);
    matrix_rotate_x(angle_from_degrees_by_reciprocal(degrees));
    item_current_state->degrees_x = degrees;
    degrees = degrees_or_random(&command->z);
    matrix_rotate_z(angle_from_degrees_by_reciprocal(degrees));
    item_current_state->degrees_z = degrees;
    matrix_copy_rotation(item_current_unit->matrices[0].m, matrix_current.m);
    matrix_pop(1);
    *at = command + 1;
}

void item_command_spin(ItemAnglesCommand **at)
{
    ItemAnglesCommand *command = *at;
    matrix_push_base();
    matrix_multiply_rotation(matrix_current.m, matrix_current.m,
                             item_current_unit->matrices[0].m);
    float degrees = degrees_or_random(&command->y);
    matrix_rotate_y(angle_from_degrees_by_reciprocal(degrees));
    item_current_state->degrees_y += degrees;
    degrees_wrap(&item_current_state->degrees_y);
    degrees = degrees_or_random(&command->x);
    matrix_rotate_x(angle_from_degrees_by_reciprocal(degrees));
    item_current_state->degrees_x += degrees;
    degrees_wrap(&item_current_state->degrees_x);
    degrees = degrees_or_random(&command->z);
    matrix_rotate_z(angle_from_degrees_by_reciprocal(degrees));
    item_current_state->degrees_z += degrees;
    degrees_wrap(&item_current_state->degrees_z);
    matrix_copy_rotation(item_current_unit->matrices[0].m, matrix_current.m);
    matrix_pop(1);
    *at = command + 1;
}

void item_command_apply_turn_rates(ItemBareCommand **at)
{
    ItemBareCommand *command = *at;
    matrix_push_base();
    Unit *unit = item_current_unit;
    matrix_multiply_rotation(matrix_current.m, matrix_current.m,
                             unit->matrices[0].m);
    ItemState *state = item_current_state;
    matrix_rotate_y_radians(state->turn_rate_y);
    matrix_rotate_x_radians(state->turn_rate_x);
    matrix_copy_rotation(unit->matrices[0].m, matrix_current.m);
    state->degrees_y += degrees_from_radians(state->turn_rate_y);
    degrees_wrap(&state->degrees_y);
    state->degrees_x += degrees_from_radians(state->turn_rate_x);
    degrees_wrap(&state->degrees_x);
    matrix_pop(1);
    *at = command + 1;
}

void item_command_reverse_turn_rates(ItemTurnReverseCommand **at)
{
    ItemTurnReverseCommand *command = *at;
    if (!command->skip) {
        item_current_state->turn_rate_x =
            -(item_current_state->turn_rate_x * command->scale);
        item_current_state->turn_rate_y =
            -(item_current_state->turn_rate_y * command->scale);
    }
    *at = command + 1;
}

void item_command_orient_part(ItemAnglesCommand **at)
{
    ItemAnglesCommand *command = *at;
    matrix_push_base();
    matrix_rotate_y(
        angle_from_degrees_by_reciprocal(degrees_or_random(&command->y)));
    matrix_rotate_x(
        angle_from_degrees_by_reciprocal(degrees_or_random(&command->x)));
    matrix_rotate_z(
        angle_from_degrees_by_reciprocal(degrees_or_random(&command->z)));
    matrix_copy_rotation(item_current_state->parts[0].matrix.m,
                         matrix_current.m);
    item_current_unit->matrices[UNIT_OWN_MATRICES] =
        item_current_state->parts[0].matrix;
    matrix_pop(1);
    *at = command + 1;
}

void item_command_turn_part(ItemAnglesCommand **at)
{
    Unit *unit = item_current_unit;
    ItemAnglesCommand *command = *at;
    int part = 0;
    for (int i = 0; unit->part_count > i; i++) {
        if (unit->part_used[i]) {
            part = i;
            break;
        }
    }
    matrix_push_base_inline();
    matrix_load_at(&item_current_state->parts[part].matrix, unit->position);
    matrix_rotate_y_radians(
        ANGLE_RADIANS(angle_from_degrees_by_reciprocal(command->y)));
    matrix_rotate_x_radians(
        ANGLE_RADIANS(angle_from_degrees_by_reciprocal(command->x)));
    matrix_rotate_z_radians(
        ANGLE_RADIANS(angle_from_degrees_by_reciprocal(command->z)));
    matrix_copy_rotation_inline(item_current_state->parts[part].matrix.m,
                                matrix_current.m);
    unit->matrices[UNIT_OWN_MATRICES + part] =
        item_current_state->parts[part].matrix;
    matrix_stack_pop();
    *at = command + 1;
}

void item_command_fade(ItemFadeCommand **at)
{
    ItemFadeCommand *command = *at;
    switch (command->mode) {
    case ITEM_FADE_NOW:
        if (!world_paused) {
            item_current_unit->alpha *= command->alpha;
        }
        break;
    case ITEM_FADE_OVER_STEPS:
        unit_fade_start(item_current_unit, UNIT_FADE_ONCE, command->alpha,
                        UNIT_FADE_SCRIPT, command->steps);
        break;
    }
    *at = command + 1;
}

void item_command_move(ItemMoveCommand **at)
{
    ItemMoveCommand *command = *at;
    if (command->mode == ITEM_MOVE_BY_VELOCITY) {
        ItemState *state = item_current_state;
        if (!state->snap) {
            vector_add(&state->next_point, &item_current_unit->positions[0],
                       &state->velocity);
            item_current_unit->positions[0].y = state->next_point.y;
            item_current_unit->positions[0].x = state->next_point.x;
            item_current_unit->positions[0].z = state->next_point.z;
            if (command->face == 1) {
                Vector direction;
                direction.x = state->velocity.x;
                direction.y = state->velocity.y;
                direction.z = state->velocity.z;
                direction.w = 1.0F;
                matrix_rotation_toward(&item_current_unit->matrices[0],
                                       &direction);
            }
        } else {
            vector_copy3(&item_current_unit->positions[0], &state->target);
            vector_copy3(&state->next_point, &item_current_unit->positions[0]);
        }
    } else if (command->mode == ITEM_MOVE_ON_ORBIT) {
        ItemState *state = item_current_state;
        int unit = state->orbit_aim[0];
        // @bug logic: the unsigned byte cannot equal -1. orbiting UNIT_NONE
        // reads a point beyond units and writes 1 to its w component
        if (unit != -1) {
            // @bug logic: negative speed jumps straight to the limit from below
            // and never shrinks a larger orbit
            if (state->orbit.distance < state->orbit.limit) {
                state->orbit.distance += state->speed;
                if (state->speed >= 0.0F) {
                    if (state->orbit.distance > state->orbit.limit) {
                        state->orbit.distance = state->orbit.limit;
                    }
                } else if (state->orbit.distance < state->orbit.limit) {
                    state->orbit.distance = state->orbit.limit;
                }
            }
            matrix_push_base();
            Vector *point;
            if (state->orbit_aim[1] != ITEM_ORBIT_AIM_POSITION) {
                point = &units[state->orbit_aim[0]].points[state->orbit_aim[1]];
            } else {
                point = &units[state->orbit_aim[0]].positions[0];
            }
            matrix_load_at(&state->orbit_turn, &point->x);
            matrix_rotate_y_radians(DEGREES_RADIANS(state->orbit.degrees[1]));
            matrix_rotate_x_radians(DEGREES_RADIANS(state->orbit.degrees[0]));
            matrix_copy_rotation(state->orbit_turn.m, matrix_current.m);
            matrix_translate_xyz(0.0F, 0.0F, state->orbit.distance);
            state->next_point.x = matrix_current.m[12];
            state->next_point.y = matrix_current.m[13];
            state->next_point.z = matrix_current.m[14];
            matrix_pop(1);
            vector_copy3(&item_current_unit->positions[0], &state->next_point);
        }
    }
    *at = command + 1;
}

void item_command_face_next_point(ItemFaceNextPointCommand **at)
{
    ItemFaceNextPointCommand *command = *at;
    if (!command->skip) {
        if (!item_current_state->snap) {
            vector_add(&item_current_state->next_point,
                       &item_current_state->next_point,
                       &item_current_state->velocity);
        } else {
            item_current_state->next_point.x = item_current_state->target.x;
            item_current_state->next_point.y = item_current_state->target.y;
            item_current_state->next_point.z = item_current_state->target.z;
        }
        Vector direction;
        vector_subtract(&direction, &item_current_state->next_point,
                        &item_current_unit->positions[0]);
        direction.w = 1.0F;
        matrix_rotation_toward(&item_current_unit->matrices[0], &direction);
    }
    *at = command + 1;
}

void item_command_chase_owner_point(ItemChaseCommand **at)
{
    ItemChaseCommand *command = *at;
    Vector forward = {0.0F, 0.0F, 1.0F, 1.0F};
    Vector point;
    // @hack spelling: use item_current_state directly until setting velocity
    // and declare unit separately in each block
    if (aim_pattern_point(&point.x, item_current_state->owner,
                          item_current_state->serial)) {
        Unit *unit = item_current_unit;
        vector_copy3(&item_current_state->target, &point);
        vector_subtract(&point, &item_current_state->target,
                        &unit->positions[0]);
        point.w = 1.0F;
        if (point.x == 0.0F && point.y == 0.0F && point.z == 0.0F) {
            vector_set(&point, 0.0F, 0.0F, 1.0F, 1.0F);
        }
        vector_normalize(&point, &point);
        matrix_push_base();
        float tilt;
        float turn;
        vector_turn_and_tilt(&forward, &point, &tilt, &turn);
        matrix_rotate_y_radians(turn);
        matrix_rotate_x_radians(tilt);
        matrix_rotate_y((int)((item_current_state->degrees_y * ANGLE_TURN) *
                              (1.0F / TURN_DEGREES)) &
                        (ANGLE_TURN - 1));
        matrix_rotate_x((int)((item_current_state->degrees_x * ANGLE_TURN) *
                              (1.0F / TURN_DEGREES)) &
                        (ANGLE_TURN - 1));
        matrix_rotate_z((int)((item_current_state->degrees_z * ANGLE_TURN) *
                              (1.0F / TURN_DEGREES)) &
                        (ANGLE_TURN - 1));
        matrix_copy_rotation(unit->matrices[0].m, matrix_current.m);
        matrix_pop(1);
        vector_scale(&point, &point, item_current_state->speed);
        vector_copy3(&item_current_state->velocity, &point);
    } else {
        item_unit_request(item_current_index, command->lost_move);
    }
    Unit *unit = item_current_unit;
    ItemState *state = item_current_state;
    vector_add(&state->next_point, &unit->positions[0], &state->velocity);
    unit->positions[0].y = state->next_point.y;
    unit->positions[0].x = state->next_point.x;
    unit->positions[0].z = state->next_point.z;
    *at = command + 1;
}

// distance ahead to the point the item turns toward
#define STEER_AHEAD 5.0F
// minimum sine of the target angle needed to derive a turn axis. below this,
// turn about y
#define STEER_LEAST_AXIS_LENGTH 0.01
// with this many steps left or fewer, a _TIMED kind turns all of the way
#define STEER_LAST_STEPS 3
#define STEER_SHARP_LAST_STEPS 15

void item_command_steer(ItemBareCommand **at)
{
    ItemBareCommand *command = *at;
    const ItemSteerCommand *steer = item_current_state->steer;
    if (steer->kind != ITEM_STEER_AIM_TIMED &&
        steer->kind != ITEM_STEER_OWNER_TIMED &&
        steer->kind != ITEM_STEER_OWNER_TIMED_SHARP &&
        steer->kind != ITEM_STEER_OWNER_TIMED_SNAP &&
        steer->kind != ITEM_STEER_PLAYER_TIMED) {
        item_current_state->steer_limits[0] += steer->rates[0];
        if (item_current_state->steer_limits[0] > steer->maxima[0]) {
            item_current_state->steer_limits[0] = steer->maxima[0];
        }
        if (item_current_state->steer_limits[0] < 0.0F) {
            item_current_state->steer_limits[0] = 0.0F;
        }
        item_current_state->steer_limits[1] += steer->rates[1];
        if (item_current_state->steer_limits[1] > steer->maxima[1]) {
            item_current_state->steer_limits[1] = steer->maxima[1];
        }
        if (item_current_state->steer_limits[1] < 0.0F) {
            item_current_state->steer_limits[1] = 0.0F;
        }
        item_current_state->steer_limits[2] += steer->rates[2];
        if (item_current_state->steer_limits[2] > steer->maxima[2]) {
            item_current_state->steer_limits[2] = steer->maxima[2];
        }
        if (item_current_state->steer_limits[2] < 0.0F) {
            item_current_state->steer_limits[2] = 0.0F;
        }
        item_current_state->speed += steer->speed_step;
        if (item_current_state->speed > steer->speed_most) {
            item_current_state->speed = steer->speed_most;
        }
        if (item_current_state->speed < steer->speed_least) {
            item_current_state->speed = steer->speed_least;
        }
    }
    Vector point;
    if (steer->kind == ITEM_STEER_OWNER_TIMED ||
        steer->kind == ITEM_STEER_OWNER_TIMED_SHARP ||
        steer->kind == ITEM_STEER_OWNER_TIMED_SNAP) {
        matrix_push_base();
        // @bug memory: an owner of UNIT_NONE reads past the units
        matrix_load_at(&units[item_current_state->owner].matrices[0],
                       &units[item_current_state->owner].points[0].x);
        matrix_translate(steer->offset);
        item_current_state->target.x = matrix_current.m[12];
        item_current_state->target.y = matrix_current.m[13];
        item_current_state->target.z = matrix_current.m[14];
        matrix_pop(1);
    } else if (steer->kind == ITEM_STEER_NEXT_TARGET) {
        vector_copy3(&item_current_state->target,
                     &item_current_state->target_next);
    } else if (steer->kind == ITEM_STEER_FIRST_OWNER) {
        matrix_push_base();
        // @bug memory: a first owner of UNIT_NONE reads past the units
        matrix_load_at(&units[item_current_state->first_owner].matrices[0],
                       &units[item_current_state->first_owner].points[0].x);
        matrix_translate_xyz(steer->offset[0], steer->offset[1],
                             steer->offset[2]);
        item_current_state->target.x = matrix_current.m[12];
        item_current_state->target.y = matrix_current.m[13];
        item_current_state->target.z = matrix_current.m[14];
        matrix_pop(1);
    } else if (steer->kind == ITEM_STEER_PLAYER ||
               steer->kind == ITEM_STEER_PLAYER_TIMED) {
        matrix_push_base();
        matrix_load_at(&units[0].matrices[0], &units[0].points[0].x);
        matrix_translate_xyz(steer->offset[0], steer->offset[1],
                             steer->offset[2]);
        item_current_state->target.x = matrix_current.m[12];
        item_current_state->target.y = matrix_current.m[13];
        item_current_state->target.z = matrix_current.m[14];
        matrix_pop(1);
    } else if (steer->kind != ITEM_STEER_TARGET) {
        if (aim_pattern_point(&point.x, item_current_state->owner,
                              item_current_state->serial)) {
            item_current_state->target.x = point.x;
            item_current_state->target.y = point.y;
            item_current_state->target.z = point.z;
        } else if (item_current_state->steer_steps == 0) {
            item_target_ahead(ITEM_AHEAD_OWNER_RAISED);
            item_current_state->steer_ahead = 1;
        }
    }
    matrix_push_base();
    Unit *unit = item_current_unit;
    matrix_copy_rotation(matrix_current.m, unit->matrices[0].m);
    Vector forward;
    vector_set(&forward, 0.0F, 0.0F, 1.0F, 1.0F);
    matrix_transform_point(&matrix_current, &forward.x, &forward.x);
    vector_normalize(&forward, &forward);
    float *position = unit->position;
    Vector toward;
    floats3_subtract(&toward.x, &item_current_state->target.x, position);
    vector_normalize(&toward, &toward);
    float angle = vector_angle_radians(&forward, &toward);
    vector_cross_inline(&point, &forward, &toward);
    if (sqrt(vector_dot_inline(&point, &point)) < STEER_LEAST_AXIS_LENGTH) {
        vector_set(&point, 0.0F, 1.0F, 0.0F, 1.0F);
    }
    vector_normalize(&point, &point);
    if (steer->kind == ITEM_STEER_AIM_TIMED ||
        steer->kind == ITEM_STEER_OWNER_TIMED ||
        steer->kind == ITEM_STEER_OWNER_TIMED_SHARP ||
        steer->kind == ITEM_STEER_OWNER_TIMED_SNAP ||
        steer->kind == ITEM_STEER_PLAYER_TIMED) {
        unsigned short steps_left =
            steer->steps - item_current_state->steer_steps;
        if (steps_left == 0) {
            steps_left = 1;
        }
        float distance =
            vector_distance(&item_current_state->target, &unit->positions[0]);
        item_current_state->speed = distance / steps_left;
        if (item_current_state->speed < steer->speed_least) {
            item_current_state->speed = steer->speed_least;
            steps_left = FLOAT_WORD(distance / steer->speed_least);
        }
        if (steer->kind != ITEM_STEER_OWNER_TIMED_SNAP) {
            if (steer->kind == ITEM_STEER_OWNER_TIMED_SHARP) {
                if (steps_left > STEER_SHARP_LAST_STEPS) {
                    angle /= steps_left >> 3;
                }
            } else if (steps_left > STEER_LAST_STEPS) {
                angle /= steps_left >> 1;
            }
        }
    } else {
        float most = DEGREES_RADIANS(item_current_state->steer_limits[0]);
        if (angle > most) {
            angle = most;
        }
    }
    matrix_load_base();
    matrix_rotate_axis_in(&matrix_current, &point.x, sin(angle), cos(angle));
    matrix_transform_point(&matrix_current, &toward.x, &forward.x);
    vector_scale(&toward, &toward, STEER_AHEAD);
    floats3_add(&toward.x, position, &toward.x);
    float angles[2];
    matrix_point_angles(angles, position, &toward.x,
                        &item_current_unit->matrices[0]);
    float tilt = angles[0];
    float turn = angles[1];
    // @bug logic: a held angle loses its sign, so one below 0 turns the unit
    // away from its target
    if (steer->axes) {
        if (steer->axes == ITEM_STEER_HOLD_TILT ||
            steer->axes == ITEM_STEER_HOLD_BOTH) {
            float most = DEGREES_RADIANS(item_current_state->steer_limits[1]);
            float size = ABS(tilt);
            if (size > most) {
                tilt = most;
            } else if (tilt < 0.0F) {
                tilt = -tilt;
            }
        }
        if (steer->axes == ITEM_STEER_HOLD_TURN ||
            steer->axes == ITEM_STEER_HOLD_BOTH) {
            float most = DEGREES_RADIANS(item_current_state->steer_limits[2]);
            float size = ABS(turn);
            if (size > most) {
                turn = most;
            } else if (turn < 0.0F) {
                turn = -turn;
            }
        }
    }
    matrix_copy_rotation(matrix_current.m, unit->matrices[0].m);
    matrix_rotate_y_radians(turn);
    matrix_rotate_x_radians(tilt);
    matrix_copy_rotation(unit->matrices[0].m, matrix_current.m);
    vector_set(&point, 0.0F, 0.0F, item_current_state->speed, 1.0F);
    matrix_transform_point(&matrix_current, &point.x, &point.x);
    vector_copy3(&item_current_state->velocity, &point);
    matrix_pop(1);
    floats3_add(&item_current_state->next_point.x,
                &item_current_state->velocity.x, position);
    floats3_copy(position, &item_current_state->next_point.x);
    item_current_state->steer_steps++;
    *at = command + 1;
}

void item_command_approach_height(ItemApproachHeightCommand **at)
{
    ItemApproachHeightCommand *command = *at;
    ItemState *state = item_current_state;
    float distance = state->target.y - state->next_point.y;
    int below = 0;
    if (distance < 0.0F) {
        below = 1;
        distance = -distance;
    }
    float step;
    // @bug uninitialized: a mode past ITEM_APPROACH_BY_SHARE uses step unset
    if (command->mode == ITEM_APPROACH_BY_LENGTH) {
        step = command->step;
    } else if (command->mode == ITEM_APPROACH_BY_SHARE) {
        step = command->step * distance;
    }
    if (distance >= step) {
        if (!below) {
            state->next_point.y += step;
        } else {
            state->next_point.y -= step;
        }
    } else {
        state->next_point.y = state->target.y;
    }
    item_current_unit->position[1] = state->next_point.y;
    *at = command + 1;
}

void item_command_ramp_limit(ItemLimitRampCommand **at)
{
    ItemLimitRampCommand *command = *at;
    float *limit = &item_current_state->limit.x;
    float *acceleration = &item_current_state->acceleration.x;
    for (int i = 0; i < 3; i++) {
        if (limit[i] != command->target[i]) {
            limit[i] += acceleration[i];
        }
        if ((command->target[i] < 0.0F && limit[i] < command->target[i]) ||
            (command->target[i] >= 0.0F && limit[i] > command->target[i])) {
            limit[i] = command->target[i];
        }
    }
    vector_add(&item_current_state->velocity, &item_current_state->velocity,
               &item_current_state->limit);
    *at = command + 1;
}
