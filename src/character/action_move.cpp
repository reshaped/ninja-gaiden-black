#include <math.h>
#include "character/actions.h"
#include "ai/aim.h"
#include "character/arc.h"
#include "character/blow.h"
#include "character/decision_block.h"
#include "character/spaces.h"
#include "character/hold.h"
#include "character/input.h"
#include "character/move.h"
#include "character/move_rules.h"
#include "character/moving.h"
#include "character/query.h"
#include "character/reaction.h"
#include "character/rule.h"
#include "character/snapshot.h"
#include "character/state.h"
#include "character/touch.h"
#include "contact/settle.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "save/system_save.h"
#include "unit/unit.h"

// limit in world units per step, on velocity and on total displacement. the
// second is skipped when an action sets skip_speed_limit or a surface pulls in
// a unit that was aloft
#define MOVE_LONGEST 0.5F

void moving_velocity_step(Vector *out);
void moving_turn_by_blow(void);

// limit the turn in either direction to RULE_KIND_TURN_RATE scaled by
// motion_rate. return angle unchanged if the unit lacks this rule
//
// @hack link: __forceinline keeps all calls in moving_action_move inline. plain
// inline leaves some out of line
static __forceinline int angle_within_rate(int angle)
{
    Unit *unit = moving_unit;
    int rate;
    if (unit_rule_turn_rate(&rate, unit)) {
        if (1.0F != unit->motion_rate) {
            rate = (int)((float)rate * unit->motion_rate);
        }
        if (rate < angle) {
            angle = rate;
        } else if (-rate > angle) {
            angle = -rate;
        }
    }
    return angle;
}

struct CharacterState *moving_state;

struct Unit *moving_unit;

// stick deflection sets the thrust in midair
#define STICK_PULL_GAIN_PUSHED 0.003F
#define STICK_PULL_GAIN_TILTED 0.0015F
#define STICK_PULL_FASTEST 0.06F
// initial speed limit and deceleration per step for ACTION_SLIDE
#define SLIDE_FASTEST 0.1F
#define SLIDE_SLOWING (0.3F / 60.0F)
// forward acceleration and speed limit for underwater pulls
#define PULL_AHEAD_GAIN 0.0003F
#define PULL_AHEAD_FASTEST 0.015F
// ACTION_PULL_FACING_TRAVEL turns only above this squared pull length
#define PULL_STILL_SQUARED 0.0001F
// angular tolerance in radians for ACTION_HANG_TURN
#define HANG_TURN_DONE 0.01F
#define HOLD_DIRECT_CAPPED_LIMIT 0.15F
#define HOLD_ACROSS_CAPPED_LIMIT 0.1F
#define STEER_EARLY_TURN_STEPS 8

void moving_action_move(void)
{
    int skip_speed_limit = 0;
    Vector move;
    vector_set(&move, 0.0F, 0.0F, 0.0F, 0.0F);
    Unit *unit = moving_unit;
    Vector *direction = &unit->direction;
    switch (unit->move_class) {
    case MOVE_CLASS_ALOFT:
    case MOVE_CLASS_UNDERWATER:
        moving_velocity_step(&move);
    }
    // @hack spelling: reread moving_state after calls and use both globals
    // directly in some cases instead of keeping state and unit
    CharacterState *state = moving_state;
    int angle;
    switch (state->action) {
    case ACTION_STEER:
    case ACTION_STEER_08:
    case ACTION_STEER_09:
    case ACTION_FOLLOW_DIRECTION:
    case ACTION_LEAN_TO_POINT:
    case ACTION_SURFACE_STICK:
    case ACTION_SURFACE_HEADING:
        // turning toward a touch takes precedence over the requested heading
        if (!state->touch.state || TOUCH_KIND_PASSED_OVER(state->touch.kind)) {
            moving_turn_y(angle_within_rate((short)state->heading / 2));
        }
        moving_ahead_move(&move);
        break;
    case ACTION_SURFACE_STICK_SNAP:
        if (unit->motion_request) {
            moving_turn_about_up(state->heading);
        } else {
            moving_turn_y(angle_within_rate((short)state->heading / 2));
        }
        // fall through
    // @hack spelling: split cases with identical bodies into separate groups
    // throughout this switch
    case ACTION_STRAIGHT_07:
    case ACTION_STRAIGHT_0B:
    case ACTION_STRAIGHT_GUARD_HELD_MORE:
    case ACTION_RULE_HEADING:
        moving_ahead_move(&move);
        break;
    case ACTION_FACE_POINT:
    case ACTION_FACE_POINT_GUARD_HELD_MORE:
    case ACTION_FACE_POINT_OPEN:
    case ACTION_SURFACE_FACE_POINT:
        moving_turn_y(
            angle_within_rate((short)moving_face_point_heading() / 2));
        moving_ahead_move(&move);
        break;
    case ACTION_APPROACH_GOAL:
    case ACTION_CIRCLE_GOAL:
    case ACTION_APPROACH_FACING_POINT:
        if (state->action == ACTION_CIRCLE_GOAL) {
            moving_turn_y(
                angle_within_rate((short)moving_face_point_heading() / 2));
        } else if (state->action == ACTION_APPROACH_FACING_POINT) {
            Vector toward;
            if (face_point_of(moving_index, &toward.x)) {
                toward.x -= moving_unit->position[0];
                toward.y -= moving_unit->position[1];
                toward.z -= moving_unit->position[2];
                moving_turn_to_direction(&toward, 2.0F, AXIS_Z);
            }
        }
        state = moving_state;
        if (state->decision.snapshot.action != ACTION_APPROACH_GOAL &&
            state->decision.snapshot.action != ACTION_CIRCLE_GOAL &&
            state->decision.snapshot.action != ACTION_APPROACH_FACING_POINT) {
            state->pull.x = 0.0F;
            state->pull.y = 0.0F;
            state->pull.z = 0.0F;
            state->pull.w = 0.0F;
        }
        if (!state->goal_set) {
            break;
        }
        if (moving_approach_velocity(&move)) {
            state->goal_set = 0;
            state->goal_kept = 0;
        }
        vector_copy3(&state->pull, &move);
        break;
    case ACTION_PULL_TO_GOAL:
    case ACTION_PULL_FACING_POINT:
    case ACTION_PULL_FACING_TRAVEL:
        if (state->action == ACTION_PULL_FACING_POINT) {
            moving_turn_y(
                angle_within_rate((short)moving_face_point_heading() / 2));
        }
        state = moving_state;
        if (state->decision.snapshot.action != ACTION_PULL_TO_GOAL &&
            state->decision.snapshot.action != ACTION_PULL_FACING_POINT &&
            state->decision.snapshot.action != ACTION_PULL_FACING_TRAVEL) {
            state->pull.x = 0.0F;
            state->pull.y = 0.0F;
            state->pull.z = 0.0F;
            state->pull.w = 0.0F;
        }
        if (state->action == ACTION_PULL_FACING_TRAVEL) {
            float squared = vector_length_squared(&state->pull);
            // NaN also passes this test
            if (!(squared <= PULL_STILL_SQUARED)) {
                moving_turn_y(angle_within_rate(
                    (short)moving_heading_of(&state->pull.x) / 2));
            }
        }
        state = moving_state;
        if (!state->goal_set) {
            break;
        }
        moving_pull_toward(&move);
        vector_copy3(&moving_state->pull, &move);
        break;
    case ACTION_TIMED_APPROACH: {
        if (!state->goal_set) {
            break;
        }
        unsigned short steps;
        if (!unit_rule_goal_steps(&steps, unit)) {
            break;
        }
        if (steps <= state->move_steps) {
            break;
        }
        moving_turn_y(
            angle_within_rate((short)moving_face_point_heading() / 2));
        // divide the remaining distance evenly over the remaining steps
        state = moving_state;
        Vector toward;
        toward.x = state->goal.x - moving_unit->position[0];
        toward.y = state->goal.y - moving_unit->position[1];
        toward.z = state->goal.z - moving_unit->position[2];
        float distance = vector_length(&toward);
        int left = steps - state->move_steps;
        if (left >= 2) {
            vector_set_length(&toward, &toward, distance / (float)left);
        }
        vector_copy3(&move, &toward);
        skip_speed_limit = 1;
        break;
    }
    case ACTION_SNAP_TO_GOAL: {
        if (!unit->motion_request) {
            break;
        }
        if (state->goal_set) {
            floats3_subtract(&move.x, &state->goal.x, unit->position);
            state->goal_set = 0;
            state->goal_kept = 0;
            mark_trail_clear(moving_index);
            skip_speed_limit = 1;
        }
        Vector toward;
        if (!face_point_of(moving_index, &toward.x)) {
            break;
        }
        toward.x -= state->goal.x;
        toward.y -= state->goal.y;
        toward.z -= state->goal.z;
        moving_turn_y(angle_within_rate((short)moving_heading_of(&toward.x)));
        break;
    }
    case ACTION_AIR_FACE_CONE:
    case ACTION_AIR_FACE_CONE_WALL_AHEAD:
        if (unit->move_class == MOVE_CLASS_ALOFT) {
            angle = (short)moving_face_point_heading();
            // @hack spelling: angle narrowed a second time for the half.
            // angle / 2 needs no cast
            if (ABS(angle) < ANGLE_TURN / 8) {
                moving_turn_y(angle_within_rate((short)angle / 2));
            }
        }
        moving_ahead_move(&move);
        break;
    case ACTION_TRACK_TOUCH:
    case ACTION_TRACK_PLAYER:
    case ACTION_KEEP_AIM:
    case ACTION_TURN_KEEP_AIM:
    case ACTION_TURN_TO_TOUCH:
    case ACTION_TURN_TO_PLAYER:
    case ACTION_AIM_MOVE:
        moving_turn_y(angle_within_rate((short)moving_aim_heading() / 4));
        moving_ahead_move(&move);
        break;
    case ACTION_CARRY_TRAVEL:
        if (unit->motion_request) {
            if (unit->move_class == MOVE_CLASS_ALOFT) {
                vector_copy3(&state->pull, &state->smoothed_travel);
            } else {
                state->pull.x = 0.0F;
                state->pull.z = 0.0F;
                state->pull.w = 0.0F;
            }
            state->pull.y = 0.0F;
        }
        if (unit->move_class != MOVE_CLASS_ALOFT) {
            break;
        }
        vector_add(&move, &move, &state->pull);
        break;
    case ACTION_ADVANCE_UNLESS_IN_REACH:
        if (state->touch.state == TOUCH_IN_REACH &&
            !TOUCH_KIND_PASSED_OVER(state->touch.kind)) {
            if (unit->motion_request) {
                state->pull.x = 0.0F;
                state->pull.y = 0.0F;
                state->pull.z = 0.0F;
                state->pull.w = 0.0F;
            }
            if (unit->move_class == MOVE_CLASS_ALOFT) {
                vector_add(&move, &move, &state->pull);
            }
        } else {
            moving_ahead_move(&move);
        }
        break;
    case ACTION_SURFACE_AHEAD:
    case ACTION_SLOPE_HEADING:
    case ACTION_SLOPE_KEEP_JUMP:
    case ACTION_LEAN_AHEAD_3D:
    case ACTION_STRAIGHT_3E:
    case ACTION_STRAIGHT_3F:
    case ACTION_STRAIGHT_40:
    case ACTION_STRAIGHT_42:
        moving_ahead_move(&move);
        break;
    case ACTION_FOLLOW_PUSH:
    case ACTION_STRAIGHT_RATE_TURN:
    case ACTION_PUSH_TO_OBJECT:
    case ACTION_SEEK_OBJECT:
    case ACTION_SEEK_TARGET_SKIP_PRIOR_TALLY:
    case ACTION_SEEK_NEAR_TARGET:
        moving_turn_y(angle_within_rate((short)state->heading));
        moving_ahead_move(&move);
        break;
    case ACTION_DROP:
        moving_turn_y(angle_within_rate((short)state->heading));
        moving_ahead_move(&move);
        move.y -= unit_gravity(moving_unit) * (float)state->move_steps;
        break;
    case ACTION_STICK_ADVANCE:
        if (!(state->stick.band & STICK_OFF_REST)) {
            break;
        }
        moving_turn_y(angle_within_rate((short)state->heading));
        moving_ahead_move(&move);
        break;
    case ACTION_STICK_FACE_POINT:
        moving_turn_y(
            angle_within_rate((short)moving_face_point_heading() / 2));
        if (state->stick.band & STICK_OFF_REST) {
            moving_ahead_move(&move);
        }
        break;
    case ACTION_STICK_GOAL:
        moving_turn_about_up(angle_within_rate((short)state->heading / 2));
        if (state->stick.band & STICK_OFF_REST) {
            moving_ahead_move(&move);
        }
        if (!state->goal_set) {
            break;
        }
        if (moving_approach_velocity(&move)) {
            state->goal_set = 0;
            state->goal_kept = 0;
        }
        vector_copy3(&state->pull, &move);
        break;
    case ACTION_STICK_ALONG_UP_52:
    case ACTION_STICK_ALONG_UP_AE:
        moving_turn_y(
            angle_within_rate((short)moving_face_point_heading() / 2));
        if (!(state->stick.band & STICK_OFF_REST)) {
            break;
        }
        moving_ahead_move(&move);
        vector_scale(&move, &state->heading_up,
                     vector_dot(&state->heading_up, &move));
        break;
    case ACTION_AIR_STICK_THRUST: {
        if (unit->motion_request) {
            state->pull.x = 0.0F;
            state->pull.y = 0.0F;
            state->pull.z = 0.0F;
            state->pull.w = 0.0F;
        }
        if (unit->move_class != MOVE_CLASS_ALOFT) {
            break;
        }
        Vector *pull = &state->pull;
        if (state->stick.band & STICK_OFF_REST) {
            Vector ahead;
            float gain = (state->stick.band & STICK_PUSHED)
                             ? STICK_PULL_GAIN_PUSHED
                             : STICK_PULL_GAIN_TILTED;
            vector_scale(&ahead, direction, gain);
            vector_add(pull, &ahead, pull);
            if (length_xz(pull->x, pull->z) > STICK_PULL_FASTEST) {
                vector_set_length(pull, pull, STICK_PULL_FASTEST);
            }
        }
        vector_add(&move, &move, pull);
        break;
    }
    case ACTION_FOLLOW_RULE_OR_PUSH:
    case ACTION_STRAIGHT_2D:
    case ACTION_UPRIGHT_ADVANCE:
    case ACTION_SURFACE_FACE_UP:
    case ACTION_STRAIGHT_36:
    case ACTION_LEAN_AHEAD_38:
        moving_ahead_move(&move);
        break;
    case ACTION_TURN_TO_PUSH:
    case ACTION_TURN_TO_RULE_OR_PUSH:
    case ACTION_TURN_IN_PLACE:
        if (state->touch.state && !TOUCH_KIND_PASSED_OVER(state->touch.kind)) {
            break;
        }
        moving_turn_y(angle_within_rate((short)state->heading));
        break;
    case ACTION_SEEK_TARGET:
        moving_turn_y(angle_within_rate((short)state->heading));
        moving_ahead_move(&move);
        break;
    case ACTION_LEAN_STEER_OPEN:
    case ACTION_SURFACE_STEER_27:
    case ACTION_LEAN_STEER_CAMERA_BEHIND:
    case ACTION_SURFACE_STEER_29:
    case ACTION_SURFACE_STRAIGHT:
    case ACTION_LEAN_STEER:
    case ACTION_LEAN_STEER_AIM:
    case ACTION_LEAN_STEER_START_ON_SURFACE:
    case ACTION_SURFACE_STICK_HELD:
        moving_turn_y(angle_within_rate((short)state->heading));
        moving_ahead_move(&move);
        break;
    case ACTION_HANG_TURN: {
        // limit face_turn_speed in radians per step to allow braking before the
        // target
        if (state->decision.snapshot.action != ACTION_HANG_TURN) {
            state->face_turn_speed = 0.0F;
        }
        if (!state->face_point_set) {
            break;
        }
        int done = 0;
        Vector toward;
        toward.x = state->face_point.x - unit->position[0];
        toward.y = state->face_point.y - unit->position[1];
        toward.z = state->face_point.z - unit->position[2];
        point_transform(&toward.x, &toward.x, &state->body_space_inverse);
        float left = (float)atan2(toward.x, toward.z);
        if (left <= HANG_TURN_DONE && left >= -HANG_TURN_DONE) {
            done = 1;
        } else {
            float most;
            float gain;
            float slowing;
            if (!unit_rule_speeds(&most, &gain, &slowing, unit)) {
                break;
            }
            state = moving_state;
            float speed = state->face_turn_speed;
            int back = 0;
            if (left < 0.0F) {
                left = -left;
                speed = -speed;
                back = 1;
            }
            if (speed < most) {
                speed = gain > 0.0F ? speed + gain : most;
            }
            if (slowing > 0.0F && speed / slowing * speed * 0.5F >= left) {
                speed = (float)sqrt(slowing * left * 2.0F);
            }
            if (speed > most) {
                speed = most;
            }
            if (speed > left) {
                speed = left;
                done = 1;
            }
            if (back) {
                speed = -speed;
            }
            state->face_turn_speed = speed;
            moving_hang_turn_y_radians(speed);
        }
        if (!done) {
            break;
        }
        state = moving_state;
        state->face_point_set = 0;
        state->face_turn_speed = 0.0F;
        break;
    }
    case ACTION_FIT_GROUND_SLOW:
        moving_turn_y(angle_within_rate((short)state->heading / 64));
        moving_ahead_move(&move);
        break;
    case ACTION_TURN_WRAPPED_BY_RULE: {
        // wrap the heading to within half a turn of the rule's angle
        angle = state->heading;
        int offset;
        if (unit_rule_heading(&offset, unit)) {
            int base = (short)offset;
            angle = (short)(angle - base) + base;
        } else {
            angle = (short)angle;
        }
        // @hack link: duplicating angle_within_rate here keeps
        // unit_rule_turn_rate out of line for this case only
        int rate;
        if (unit_rule_turn_rate(&rate, unit)) {
            if (1.0F != unit->motion_rate) {
                rate = (int)((float)rate * unit->motion_rate);
            }
            if (rate < angle) {
                angle = rate;
            } else if (-rate > angle) {
                angle = -rate;
            }
        }
        moving_turn_y(angle);
        break;
    }
    case ACTION_MATCH_LEDGE_HEIGHT: {
        if (!unit->motion_request) {
            break;
        }
        if (!state->ledges[1].found) {
            break;
        }
        // the ledge point is relative to the previous step's position and
        // orientation
        Vector edge;
        matrix_push(0);
        matrix_load_at(&state->decision.snapshot.unit_matrix,
                       &state->decision.snapshot.unit_point.x);
        matrix_current_transform_point(&edge.x, &state->ledges[1].point.x);
        matrix_pop(1);
        move.y = edge.y - unit->position[1];
        skip_speed_limit = 1;
        break;
    }
    case ACTION_REVERSE_PROBE_63:
    case ACTION_REVERSE_PROBE_64:
        moving_turn_y(angle_within_rate((short)state->heading));
        moving_ahead_move(&move);
        break;
    case ACTION_PARRY:
    case ACTION_FULL_PARRY_TURN:
    case ACTION_HIT_67:
    case ACTION_HIT_68:
    case ACTION_HIT_6A:
    case ACTION_FATAL_HIT:
    case ACTION_HIT:
    case ACTION_HIT_REST_RUMBLE:
    case ACTION_TALLIED_PARRY_BY_MOVE:
    case ACTION_TALLIED_PARRY_BY_COMPONENT:
        moving_turn_by_blow();
        moving_ahead_move(&move);
        break;
    case ACTION_SILENT_PARRY:
        moving_turn_by_blow();
        moving_turn_y(
            angle_within_rate((short)moving_face_point_heading() / 2));
        moving_ahead_move(&move);
        break;
    case ACTION_HOLD_APPROACH:
    case ACTION_HOLD_ALIGN:
    case ACTION_HOLD_HIT_OWNER:
        if (unit->motion_request && state->hold.state &&
            state->hold.takes_matrix &&
            HOLD_KIND_MAKES_NO_CARRIER(state->hold.kind)) {
            matrix_copy(unit->matrices, state->hold.unit->matrices);
            unit_spaces_update(unit);
            unit_move_turn(unit, MOVE_RULES_STEP);
        }
        if (state->decision.snapshot.action != ACTION_HOLD_APPROACH &&
            state->decision.snapshot.action != ACTION_HOLD_ALIGN &&
            state->decision.snapshot.action != ACTION_HOLD_HIT_OWNER) {
            state->pull.x = 0.0F;
            state->pull.y = 0.0F;
            state->pull.z = 0.0F;
            state->pull.w = 0.0F;
        }
        if (!state->goal_set) {
            break;
        }
        if (moving_approach_velocity(&move)) {
            state->goal_set = 0;
            state->goal_kept = 0;
        }
        vector_copy3(&state->pull, &move);
        break;
    case ACTION_MATCH_PARTNER:
        if (!unit->motion_request || !state->hold.state ||
            !state->hold.takes_matrix) {
            break;
        }
        if (!HOLD_KIND_MAKES_NO_CARRIER(state->hold.kind)) {
            break;
        }
        matrix_copy(unit->matrices, state->hold.unit->matrices);
        unit_spaces_update(unit);
        unit_move_turn(unit, MOVE_RULES_STEP);
        break;
    // @hack redundant: only ACTION_ANGLED_JUMP turns. the other three
    // labels and the ACTION_JUMP_LAUNCH test have no effect
    case ACTION_JUMP_LAUNCH:
    case ACTION_JUMP_TO_POINT:
    case ACTION_JUMP_FACE_NORMAL:
    case ACTION_ANGLED_JUMP:
        if (unit->motion_request) {
            break;
        }
        if (state->action == ACTION_JUMP_LAUNCH) {
            break;
        }
        if (state->action != ACTION_ANGLED_JUMP) {
            break;
        }
        moving_turn_to_travel();
        break;
    case ACTION_TURN_TO_TRAVEL:
        moving_turn_to_travel();
        break;
    case ACTION_JUMP_FORWARD:
        if (unit->motion_request) {
            moving_ahead_move(&move);
        }
        break;
    case ACTION_JUMP_TRAVEL:
        if (unit->motion_request) {
            vector_copy3(&move, &state->smoothed_travel);
        }
        break;
    case ACTION_JUMP_NORMAL:
    case ACTION_JUMP_NORMAL_KEEP_COUNT:
    case ACTION_JUMP_STRAIGHT: {
        if (!unit->motion_request) {
            break;
        }
        float height;
        float distance;
        if (!unit_rule_jump(&height, &distance, unit)) {
            break;
        }
        // assume equal ascent and descent times when computing horizontal speed
        float rise_steps = (float)sqrt(height * 2.0F / unit_gravity(unit));
        vector_set_length(&move, direction, distance / (rise_steps * 2.0F));
        move.y = rise_steps * unit_gravity(unit);
        break;
    }
    case ACTION_JUMP_ALONG_UP: {
        if (!unit->motion_request) {
            break;
        }
        float height;
        float distance;
        if (!unit_rule_jump(&height, &distance, unit)) {
            break;
        }
        float rise_steps = (float)sqrt(height * 2.0F / unit_gravity(unit));
        vector_set_length(&move, direction, distance / (rise_steps * 2.0F));
        Vector rise;
        vector_set_length(&rise, &state->heading_up,
                          rise_steps * unit_gravity(unit));
        vector_add(&move, &move, &rise);
        break;
    }
    case ACTION_JUMP_FROM_REST:
        if (unit->motion_request) {
            vector_set(&move, 0.0F, 0.0F, 0.0F, 0.0F);
        }
        break;
    case ACTION_JUMP_AHEAD:
    case ACTION_JUMP_TILTED: {
        if (!unit->motion_request) {
            break;
        }
        moving_ahead_move(&move);
        float height;
        float distance;
        if (!unit_rule_jump(&height, &distance, unit)) {
            break;
        }
        float rise_steps = (float)sqrt(height * 2.0F / unit_gravity(unit));
        move.y = rise_steps * unit_gravity(unit);
        break;
    }
    case ACTION_VERTICAL_JUMP: {
        if (!unit->motion_request) {
            break;
        }
        float height;
        float distance;
        if (!unit_rule_jump(&height, &distance, unit)) {
            break;
        }
        float rise_steps = (float)sqrt(height * 2.0F / unit_gravity(unit));
        move.y = rise_steps * unit_gravity(unit);
        break;
    }
    case ACTION_HIT_LAUNCH:
    case ACTION_HIT_LAUNCH_NO_GRAVITY:
        moving_turn_by_blow();
        break;
    case ACTION_HOLD_DIRECT_CAPPED:
        floats3_subtract(&move.x, &state->hold_target.point.x, unit->position);
        if (vector_length(&move) > HOLD_DIRECT_CAPPED_LIMIT) {
            vector_set_length(&move, &move, HOLD_DIRECT_CAPPED_LIMIT);
        }
        break;
    case ACTION_HOLD_DIRECT:
        floats3_subtract(&move.x, &state->hold_target.point.x, unit->position);
        break;
    case ACTION_HOLD_ACROSS:
    case ACTION_HOLD_UPRIGHT:
    case ACTION_HOLD_RULE_FACING:
        floats3_subtract(&move.x, &state->hold_target.point.x, unit->position);
        if (state->hold_target.kept) {
            break;
        }
        vector_scale_along(&move, &move, &state->hold_target.way, 0.0F);
        break;
    case ACTION_HOLD_ACROSS_CAPPED:
        floats3_subtract(&move.x, &state->hold_target.point.x, unit->position);
        if (!state->hold_target.kept) {
            vector_scale_along(&move, &move, &state->hold_target.way, 0.0F);
        }
        if (vector_length(&move) > HOLD_ACROSS_CAPPED_LIMIT) {
            vector_set_length(&move, &move, HOLD_ACROSS_CAPPED_LIMIT);
        }
        break;
    case ACTION_SNAP_TO_HOLD:
        if (!unit->motion_request) {
            break;
        }
        floats3_subtract(&move.x, &state->hold_target.point.x, unit->position);
        skip_speed_limit = 1;
        break;
    case ACTION_SNAP_TO_POINT:
        if (!unit->motion_request) {
            break;
        }
        floats3_subtract(&move.x, &state->snap_point.x, unit->position);
        skip_speed_limit = 1;
        break;
    case ACTION_STRAIGHT_9A:
        moving_ahead_move(&move);
        break;
    case ACTION_SLIDE:
        // start the slide with the forward component of the last velocity. pull
        // preserves it between steps
        if (unit->motion_request) {
            float speed = vector_dot(direction, &state->smoothed_travel);
            if (speed > SLIDE_FASTEST) {
                speed = SLIDE_FASTEST;
            } else if (speed < -SLIDE_FASTEST) {
                speed = -SLIDE_FASTEST;
            }
            vector_set_length(&move, direction, speed);
            vector_copy3(&state->pull, &move);
        } else {
            Vector *pull = &state->pull;
            float speed = vector_dot(direction, pull);
            if (speed > SLIDE_SLOWING) {
                speed -= SLIDE_SLOWING;
            } else if (speed < -SLIDE_SLOWING) {
                speed += SLIDE_SLOWING;
            } else {
                speed = 0.0F;
            }
            if (0.0F != speed) {
                vector_set_length(&move, direction, speed);
                vector_copy3(pull, &move);
            } else {
                vector_set(&move, 0.0F, 0.0F, 0.0F, 0.0F);
                pull->x = 0.0F;
                pull->y = 0.0F;
                pull->z = 0.0F;
                pull->w = 0.0F;
            }
        }
        break;
    case ACTION_STRAIGHT_65:
    case ACTION_STRAIGHT_66:
    case ACTION_ADVANCE_GUARD_INPUT:
        moving_ahead_move(&move);
        break;
    case ACTION_AFLOAT_TURN:
        if (unit->motion_request) {
            moving_turn_y(angle_within_rate((short)state->heading));
        } else {
            moving_turn_y(angle_within_rate((short)state->heading / 32));
        }
        break;
    case ACTION_AFLOAT_PULL:
        moving_turn_y(angle_within_rate((short)state->heading / 32));
        state = moving_state;
        if (state->decision.snapshot.action != ACTION_AFLOAT_PULL) {
            state->pull.x = 0.0F;
            state->pull.y = 0.0F;
            state->pull.z = 0.0F;
            state->pull.w = 0.0F;
        }
        moving_pull(&move);
        vector_copy3(&state->pull, &move);
        break;
    case ACTION_IDLE_SLOW_TURN:
    case ACTION_AFLOAT_SLOW_TURN_A5:
    case ACTION_AFLOAT_SLOW_TURN_A6:
        moving_turn_y(angle_within_rate((short)state->heading / 32));
        break;
    case ACTION_STEER_EARLY:
        if (state->class_steps <= STEER_EARLY_TURN_STEPS) {
            // a heading behind the unit is mirrored to one ahead
            angle = (short)state->heading;
            // @hack spelling: angle narrowed a second time for the step.
            // angle / 128 needs no cast
            if (ABS(angle) > ANGLE_TURN / 4) {
                angle = (short)(-ANGLE_HALF_TURN - angle);
            }
            moving_turn_y(angle_within_rate((short)angle / 128));
        }
        moving_ahead_move(&move);
        break;
    case ACTION_SINK_TURN:
        moving_turn_y(angle_within_rate((short)state->heading / 2));
        break;
    case ACTION_RISE_OR_SINK:
    case ACTION_SINK_SLOW_TURN:
        moving_turn_about_up(angle_within_rate((short)state->heading / 32));
        break;
    case ACTION_SWIM_PULL:
    case ACTION_SWIM_PULL_UPRIGHT:
    case ACTION_SWIM_PROPEL:
    case ACTION_PULL_AHEAD: {
        moving_turn_about_up(angle_within_rate((short)state->heading / 32));
        if (state->decision.snapshot.action != ACTION_SWIM_PULL &&
            state->decision.snapshot.action != ACTION_SWIM_PULL_UPRIGHT &&
            state->decision.snapshot.action != ACTION_SWIM_PROPEL &&
            state->decision.snapshot.action != ACTION_PULL_AHEAD) {
            state->pull.x = 0.0F;
            state->pull.y = 0.0F;
            state->pull.z = 0.0F;
            state->pull.w = 0.0F;
        }
        // the pull runs along the heading space's z axis
        Vector *axis = (Vector *)&state->heading_space._31;
        float speed = vector_dot(axis, &state->pull);
        if (state->action_next == ACTION_SWIM_PROPEL &&
            state->stick_quarter != STICK_QUARTER_SIDE) {
            speed += PULL_AHEAD_GAIN;
            if (speed > PULL_AHEAD_FASTEST) {
                speed = PULL_AHEAD_FASTEST;
            }
        } else {
            speed -= PULL_AHEAD_GAIN;
            if (speed < 0.0F) {
                speed = 0.0F;
            }
        }
        if (0.0F != speed) {
            vector_set_length(&move, axis, speed);
        }
        vector_copy3(&state->pull, &move);
        break;
    }
    case ACTION_STICK_UPRIGHT:
        moving_turn_y(angle_within_rate((short)state->heading / 2));
        if (state->stick.band & STICK_OFF_REST) {
            moving_ahead_move(&move);
        }
        break;
    case ACTION_GOAL_TILTED:
        moving_turn_y(angle_within_rate((short)state->heading / 2));
        state = moving_state;
        if (state->decision.snapshot.action != ACTION_GOAL_TILTED) {
            state->pull.x = 0.0F;
            state->pull.y = 0.0F;
            state->pull.z = 0.0F;
            state->pull.w = 0.0F;
        }
        if (!state->goal_set) {
            break;
        }
        if (moving_approach_velocity(&move)) {
            state->goal_set = 0;
            state->goal_kept = 0;
        }
        vector_copy3(&moving_state->pull, &move);
    }
    state = moving_state;
    if (moving_unit->move_class_before == MOVE_CLASS_ALOFT &&
        state->surroundings.found && unit_can_act(moving_unit)) {
        Vector rest_pull;
        floats3_subtract(&rest_pull.x, &state->surroundings.rest_point.x,
                         moving_unit->position);
        // above 60 degrees of tilt, pull only along the surface normal
        if (state->surroundings.tilt > ANGLE_TURN / 6) {
            vector_scale(&rest_pull, &state->surroundings.normal,
                         vector_dot(&state->surroundings.normal, &rest_pull));
        }
        vector_add(&move, &move, &rest_pull);
        step_surface_pull[0] = rest_pull.x;
        step_surface_pull[1] = rest_pull.y;
        step_surface_pull[2] = rest_pull.z;
    } else if (!skip_speed_limit && vector_length(&move) > MOVE_LONGEST) {
        // vertical motion takes priority when limiting total displacement
        if (move.y > MOVE_LONGEST) {
            move.y = MOVE_LONGEST;
        } else if (move.y < -MOVE_LONGEST) {
            move.y = -MOVE_LONGEST;
        }
        // @hack spelling: reuse across_most for squared distance, distance and
        // scale instead of declaring three locals
        float across_most = MOVE_LONGEST * MOVE_LONGEST - move.y * move.y;
        // @bug logic: when vertical motion alone reaches MOVE_LONGEST,
        // across_most is zero. skipping the horizontal clamp lets diagonal
        // moves exceed the limit
        if (across_most > 0.0F) {
            across_most = (float)sqrt(across_most);
            float across = length_xz(move.x, move.z);
            if (across > across_most) {
                across_most /= across;
                move.x *= across_most;
                move.z *= across_most;
            }
        }
    }
    if (move.x == move.x && move.y == move.y && move.z == move.z) {
        floats3_add(moving_unit->position, moving_unit->position, &move.x);
    }
}

// vertical acceleration and speed limits for rising and sinking
#define RISE_GAIN 0.0001F
#define RISE_FASTEST 0.012F
#define SINK_FASTEST 0.008F

#define THROW_SLOWED_BY 3.0F // during slowed_steps

// store the new velocity in the character state and out, preserving w.
// MOVE_SUBCLASS_NO_MOVE and MOVE_SUBCLASS_HUNG zero all of *out and leave the
// stored velocity unchanged
void moving_velocity_step(Vector *out)
{
    Unit *unit = moving_unit;
    if (unit->move_subclass == MOVE_SUBCLASS_NO_MOVE ||
        unit->move_subclass == MOVE_SUBCLASS_HUNG) {
        vector_set(out, 0.0F, 0.0F, 0.0F, 0.0F);
        return;
    }
    Vector velocity;
    vector_set(&velocity, 0.0F, 0.0F, 0.0F, 0.0F);
    switch (moving_state->action) {
    case ACTION_MATCH_PARTNER:
    case ACTION_JUMP_TRAVEL:
    case ACTION_JUMP_FACE_UP:
    case ACTION_JUMP_FORWARD:
    case ACTION_JUMP_NORMAL:
    case ACTION_JUMP_NORMAL_KEEP_COUNT:
    case ACTION_JUMP_STRAIGHT:
    case ACTION_JUMP_ALONG_UP:
    case ACTION_JUMP_FORWARD_UP:
    case ACTION_JUMP_AHEAD:
    case ACTION_JUMP_FROM_REST:
    case ACTION_CARRY_JUMP:
    case ACTION_JUMP_TILTED:
    case ACTION_BALLISTIC:
    case ACTION_VERTICAL_JUMP:
        if (unit->motion_request) {
            vector_copy3(&velocity, &unit->velocities[0]);
        } else {
            vector_copy3(&velocity, &moving_state->velocity);
        }
        velocity.y -= unit_gravity(unit);
        break;
    case ACTION_JUMP_LAUNCH:
    case ACTION_JUMP_TO_POINT:
    case ACTION_JUMP_FACE_NORMAL:
    case ACTION_ANGLED_JUMP:
        if (unit->motion_request) {
            float height;
            float distance;
            if (unit_rule_jump(&height, &distance, unit)) {
                Vector way;
                vector_copy3(&way, &unit->direction);
                if (moving_state->action == ACTION_JUMP_TO_POINT &&
                    moving_state->toward_point_set) {
                    floats3_subtract(&way.x, &moving_state->toward_point.x,
                                     unit->position);
                    distance = length_xz(way.x, way.z);
                }
                unit_jump_velocity(&velocity, unit, &way, height, distance);
            }
        } else {
            vector_copy3(&velocity, &moving_state->velocity);
            velocity.y -= unit_gravity(unit);
        }
        break;
    case ACTION_HIT_LAUNCH:
    case ACTION_HIT_LAUNCH_NO_GRAVITY:
        if (unit->motion_request) {
            float rate = blow_level_rate(&moving_state->blow);
            if (moving_state->blow.slowed_steps) {
                rate *= 1.0F / THROW_SLOWED_BY;
            }
            vector_set_length(&velocity, &unit->direction, rate);
        } else {
            vector_copy3(&velocity, &moving_state->velocity);
            if (moving_state->blow.slowed_steps) {
                if (moving_state->blow.slowed_steps == 1) {
                    vector_scale(&velocity, &velocity, THROW_SLOWED_BY);
                }
                moving_state->blow.slowed_steps--;
            }
            if (moving_state->action != ACTION_HIT_LAUNCH_NO_GRAVITY &&
                !moving_state->blow.slowed_steps) {
                velocity.y -= unit_gravity(unit);
            }
        }
        break;
    case ACTION_RISE_OR_SINK: {
        // pull back to sink, or push forward if underwater controls are
        // inverted. all other input accelerates the character upward
        float rise = moving_state->velocity.y;
        int sinks = 0;
        if (moving_state->stick.band & STICK_OFF_REST) {
            int heading = moving_state->stick.heading;
            if (!system_save.underwater_stick_inverted) {
                heading = (-ANGLE_HALF_TURN - heading) & (ANGLE_TURN - 1);
            }
            int apart = (short)heading;
            // @hack spelling: conditional negation instead of abs
            if (apart <= 0) {
                apart = -apart;
            }
            if (apart < ANGLE_TURN / 8) {
                sinks = 1;
            }
        }
        if (sinks) {
            rise -= RISE_GAIN;
            if (rise < -SINK_FASTEST) {
                rise = -SINK_FASTEST;
            }
        } else {
            rise += RISE_GAIN;
            if (rise > RISE_FASTEST) {
                rise = RISE_FASTEST;
            }
        }
        velocity.y = rise;
        break;
    }
    case ACTION_SINK_TURN:
    case ACTION_SINK_SLOW_TURN: {
        float rise = moving_state->velocity.y - RISE_GAIN;
        if (rise < -SINK_FASTEST) {
            rise = -SINK_FASTEST;
        }
        velocity.y = rise;
        break;
    }
    }
    // the initial velocity rule uses local coordinates
    if (unit->motion_request) {
        Vector rule_velocity;
        if (unit_rule_velocity(&rule_velocity, unit)) {
            point_transform(&velocity.x, &rule_velocity.x, unit->matrices);
        }
    }
    float length = vector_length(&velocity);
    if (length > MOVE_LONGEST) {
        vector_scale(&velocity, &velocity, MOVE_LONGEST / length);
    }
    vector_copy3(&moving_state->velocity, &velocity);
    vector_copy3(out, &velocity);
}

// turn in response to the hit when the reaction starts
void moving_turn_by_blow(void)
{
    Vector axis;
    float angle = 0.0F;
    Unit *unit = moving_unit;
    if (!unit->motion_request) {
        return;
    }
    reaction_turn(&axis, &angle, &moving_state->blow, unit);
    if (0.0F == angle) {
        return;
    }
    matrix_rotate_axis_radians_to(&unit->matrices[0], &unit->matrices[0], &axis,
                                  angle);
    unit_spaces_update(unit);
}
