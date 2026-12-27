#include <math.h>
#include "character/actions.h"
#include "character/spaces.h"
#include "character/heading.h"
#include "character/input.h"
#include "character/move.h"
#include "character/moving.h"
#include "character/rule.h"
#include "character/state.h"
#include "character/touch.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/rotate.h"
#include "math/transform.h"
#include "math/vector.h"
#include "unit/unit.h"

#define GOAL_TOLERANCE 0.01F // within reach of the goal

// @hack link: calling unit_move directly changes its code and its callers
static inline Move *moving_move(Unit *unit, unsigned short move)
{
    return unit_move(unit, move);
}

// read a local displacement and an optional step count. zero applies the full
// offset each step. return false without writing if no rule applies
static inline bool moving_ahead_rule(Vector *point, unsigned short *steps,
                                     Unit *unit)
{
    UnitRule *rule = unit_rule_now(unit, RULE_KIND_AHEAD_POINT);
    if (!rule) {
        return false;
    }
    *steps = rule->word_a;
    point_set(point, rule->float_a, rule->float_b, rule->float_c);
    return true;
}

void moving_ahead_move(Vector *to)
{
    Unit *unit = moving_unit;
    float x = 0.0F;
    float y = 0.0F;
    float z = 0.0F;
    {
        Vector point;
        unsigned short steps;
        if (moving_ahead_rule(&point, &steps, unit)) {
            const Matrix *matrix = unit->matrices;
            matrix_transform_point(matrix, &point.x, &point.x);
            if (steps) {
                vector_scale(&point, &point, 1.0F / steps);
            }
            x = point.x;
            y = point.y;
            z = point.z;
        }
    }
    float speed;
    UnitRule *rule = unit_rule_now(unit, RULE_KIND_AHEAD_SPEED);
    CharacterState *state = moving_state;
    if (rule) {
        unsigned short first_step = rule->word_a;
        float first_speed = rule->float_a;
        float rate = rule->float_b;
        if (first_step < 1) {
            first_step = 1;
        }
        speed = (state->move_steps - first_step) * rate + first_speed;
        if (first_speed > 0.0F && speed < 0.0F) {
            speed = 0.0F;
        } else if (first_speed < 0.0F && speed > 0.0F) {
            speed = 0.0F;
        }
    } else {
        Move *move = moving_move(unit, unit->move);
        if (!move) {
            speed = 0.0F;
        } else {
            speed = move->speed;
        }
    }
    if (1.0F != unit->motion_rate) {
        speed *= unit->motion_rate;
    }
    {
        Vector ahead;
        if (state->touch.state != TOUCH_NONE &&
            (state->touch.kind == TOUCH_KIND_FACE_HEADING ||
             state->touch.kind == TOUCH_KIND_FACE_DOWN)) {
            vector_set_length(&ahead, (const Vector *)&state->body_space._31,
                              speed);
        } else {
            vector_set_length(&ahead, &unit->direction, speed);
        }
        ahead.x += x;
        ahead.y += y;
        ahead.z += z;
        to->x = ahead.x;
        to->y = ahead.y;
        to->z = ahead.z;
    }
}

void moving_pull(Vector *to)
{
    float fastest;
    float gain;
    float slowing;
    if (unit_rule_speeds(&fastest, &gain, &slowing, moving_unit)) {
        Vector *pull = &moving_state->pull;
        float length = vector_length(pull);
        float taken = length > slowing ? slowing : length;
        float ahead_length = taken + gain;
        Vector move;
        if (length > taken) {
            if (0.0F == taken) {
                vector_copy3(&move, pull);
            } else {
                vector_set_length(&move, pull, length - taken);
            }
        } else {
            vector_set(&move, 0.0F, 0.0F, 0.0F, 0.0F);
        }
        if (moving_state->stick.band & STICK_OFF_REST) {
            Vector ahead;
            vector_set_length(&ahead, &moving_unit->direction, ahead_length);
            vector_add(&move, &move, &ahead);
        }
        if (vector_length(&move) > fastest) {
            vector_set_length(&move, &move, fastest);
        }
        to->x = move.x;
        to->y = move.y;
        to->z = move.z;
    } else {
        floats3_copy(&to->x, &moving_state->pull.x);
    }
}

// thresholds for circling the face point, in radians and squared tangent length
#define BEND_LEAST_ANGLE 0.01F
#define BEND_LEAST_SQUARED 0.0001F

int moving_approach_velocity(Vector *velocity)
{
    vector_set(velocity, 0.0F, 0.0F, 0.0F, 0.0F);
    CharacterState *state = moving_state;
    int reached = 0;
    if (!state->goal_set) {
        return 0;
    }
    Vector way;
    way.x = state->goal.x - moving_unit->position[0];
    way.y = state->goal.y - moving_unit->position[1];
    way.z = state->goal.z - moving_unit->position[2];
    float distance = vector_length(&way);
    // @hack redundant: distance cannot be negative here or in
    // moving_pull_toward
    bool on_goal = distance <= GOAL_TOLERANCE && distance >= -GOAL_TOLERANCE;
    if (on_goal) {
        reached = 1;
    } else {
        float fastest;
        float gain;
        float slowing;
        if (unit_rule_speeds(&fastest, &gain, &slowing, moving_unit)) {
            float speed = vector_length(&state->pull);
            if (fastest > speed) {
                if (gain > 0.0F) {
                    speed += gain;
                } else {
                    speed = fastest;
                }
            }
            // brake when the stopping distance reaches the goal
            if (slowing > 0.0F && speed / slowing * speed * 0.5F >= distance) {
                speed = sqrt(slowing * distance * 2.0F);
            }
            if (speed > fastest) {
                speed = fastest;
            }
            if (speed > distance) {
                speed = distance;
                reached = 1;
            } else if (state->action == ACTION_CIRCLE_GOAL &&
                       state->face_point_set) {
                // circle the face point. match the goal's height and radius as
                // the remaining angle closes
                Vector unit_offset;
                floats3_subtract(&unit_offset.x, moving_unit->position,
                                 &state->face_point.x);
                Vector goal_offset;
                vector_subtract(&goal_offset, &state->goal, &state->face_point);
                Vector tangent;
                vector_cross(&tangent, &unit_offset, &goal_offset);
                vector_cross(&tangent, &tangent, &unit_offset);
                tangent.y = 0.0F;
                // NaN also passes the negated tests
                if (!(vector_length_squared(&tangent) <= BEND_LEAST_SQUARED)) {
                    vector_normalize(&tangent, &tangent);
                    float unit_height = unit_offset.y;
                    float goal_height = goal_offset.y;
                    float unit_length = vector_length(&unit_offset);
                    float goal_length = vector_length(&goal_offset);
                    vector_normalize(&unit_offset, &unit_offset);
                    vector_normalize(&goal_offset, &goal_offset);
                    float angle =
                        acos_clamped(vector_dot(&unit_offset, &goal_offset));
                    // @hack redundant: acos_clamped returns a nonnegative
                    // angle, so the lower bound always holds
                    if (!(angle <= BEND_LEAST_ANGLE &&
                          angle >= -BEND_LEAST_ANGLE)) {
                        Vector part;
                        vector_scale(&part, &world_up,
                                     (goal_height - unit_height) /
                                         (angle * goal_length));
                        vector_add(&way, &tangent, &part);
                        if (!(vector_length_squared(&unit_offset) <=
                              BEND_LEAST_SQUARED)) {
                            vector_scale(&part, &unit_offset,
                                         (goal_length - unit_length) /
                                             (angle * goal_length));
                            vector_add(&way, &way, &part);
                        }
                    }
                }
            }
            vector_set_length(velocity, &way, speed);
        }
    }
    return reached;
}

int moving_pull_toward(Vector *to)
{
    // @hack spelling: use goto instead of return to skip the copy of pull
    int result = 0;
    vector_set(to, 0.0F, 0.0F, 0.0F, 0.0F);
    if (!moving_state->goal_set) {
        return 0;
    }
    CharacterState *state = moving_state;
    Vector way;
    way.x = moving_state->goal.x - moving_unit->position[0];
    way.y = moving_state->goal.y - moving_unit->position[1];
    way.z = moving_state->goal.z - moving_unit->position[2];
    float distance = vector_length(&way);
    bool on_goal = distance <= GOAL_TOLERANCE && distance >= -GOAL_TOLERANCE;
    if (on_goal) {
        result = 1;
    } else {
        float fastest;
        float gain;
        float slowing;
        int found = unit_rule_speeds(&fastest, &gain, &slowing, moving_unit);
        if (found) {
            Vector *pull = &state->pull;
            float length = vector_length(pull);
            float taken = length > slowing ? slowing : length;
            Vector move;
            vector_set_length(&move, &way, taken + gain);
            if (length > taken) {
                if (0.0F == taken) {
                    vector_add(&move, &move, pull);
                } else {
                    Vector rest;
                    vector_set_length(&rest, pull, length - taken);
                    vector_add(&move, &move, &rest);
                }
            }
            if (vector_length(&move) > fastest) {
                vector_set_length(&move, &move, fastest);
            }
            vector_copy3(to, &move);
            goto done;
        }
    }
    vector_copy3(to, &state->pull);
done:
    return result;
}

void moving_turn_to_direction(const Vector *direction, float steps, int axis)
{
    Vector about;
    // @hack redundant: angle cleared before the call that sets it
    float angle = 0.0F;
    if (0.0F == steps) {
        return;
    }
    moving_axis_rotation_to_direction(&about, &angle, direction, axis);
    if (0.0F == angle) {
        return;
    }
    Unit *unit = moving_unit;
    matrix_rotate_axis_radians_to(&unit->matrices[0], &unit->matrices[0],
                                  &about, angle / steps);
    unit_spaces_update(unit);
}
