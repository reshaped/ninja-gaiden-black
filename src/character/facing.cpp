#include <math.h>
#include "character/actions.h"
#include "ai/aim.h"
#include "character/blow.h"
#include "character/current.h"
#include "character/decision_block.h"
#include "character/facing.h"
#include "character/file.h"
#include "character/spaces.h"
#include "character/ground_fit.h"
#include "character/heading.h"
#include "character/hold.h"
#include "character/info.h"
#include "character/input.h"
#include "character/links.h"
#include "character/move.h"
#include "character/query.h"
#include "character/reaction.h"
#include "character/reset.h"
#include "character/rule.h"
#include "character/snapshot.h"
#include "character/state.h"
#include "character/targets.h"
#include "character/touch.h"
#include "collision/probe.h"
#include "game/pads.h"
#include "item/unit.h"
#include "math/angle.h"
#include "math/matrix_stack.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/mesh.h"
#include "model/model.h"
#include "motion/turn.h"
#include "object/object.h"
#include "save/system_save.h"
#include "system/compiler.h"
#include "unit/kinds.h"
#include "unit/part.h"
#include "unit/unit.h"

// ignore directions at or below this squared length
#define WAY_LEAST_SQUARE 0.0001F

void current_axes_leaning(Vector *heading_up, Vector *body_up);
void current_axes_volume(Vector *heading_up, Vector *body_up);
void current_axes_stick(Vector *heading_up, Vector *body_up);
void current_axes_stick_way(Vector *heading_up, Vector *body_up);
void current_axes_toward(Vector *heading_up, Vector *body_up);

// @hack link: calling unit_rule directly changes its code and its callers
static inline UnitRule *current_axes_rule(void)
{
    return unit_rule(current_unit,
                     UNIT_RULE_KEY(RULE_KIND_AXES, UNIT_RULE_NOW));
}

// @hack link: replacing this wrapper with unit_rule_first changes
// unit_rule_first, unit_taken_kind, current_move_parts_set and
// unit_reaction_for_blow
static inline UnitRule *unit_look_rule(Unit *unit)
{
    return unit_rule_first(unit, RULE_KIND_LOOK);
}

void current_aim_start(void)
{
    Unit *unit = current_unit;
    if (unit->motion_request) {
        CharacterState *state = current_state;
        switch (state->action) {
        case ACTION_TRACK_TOUCH:
        case ACTION_AIM_TOUCH_STRAIGHT:
        case ACTION_LEAN_STEER_AIM:
        case ACTION_TURN_TO_TOUCH:
        case ACTION_AIM_TOUCH: {
            Aim *aim = &state->aim;
            aim_reset(aim);
            if (state->touch.state) {
                // @hack spelling: aim->state takes AIM_POINT first, and an
                // unanswered touch overwrites it. a single assignment can pick
                // the final value
                aim->state = AIM_POINT;
                vector_copy3(&aim->point, &state->touch.point);
                if (state->touch.state == TOUCH_UNANSWERED) {
                    aim->state = AIM_TOUCH;
                }
            }
            break;
        }
        case ACTION_TRACK_PLAYER:
        case ACTION_AIM_PLAYER_13:
        case ACTION_START_AIM:
        case ACTION_TURN_TO_PLAYER:
        case ACTION_AIM_PLAYER_6D:
        case ACTION_AIM_PLAYER_GUARD_HELD_MORE:
        case ACTION_AIM_MOVE:
            if (state->pad < PAD_PORTS) {
                Aim *aim = &state->aim;
                aim_reset(aim);
                aim->state = AIM_POINT;
                vector_copy3(&aim->point, &units[0].points[2]);
                // @hack redundant: unused direction to the player
                Vector way;
                vector_subtract(&way, &aim->point, &unit->positions[0]);
                vector_normalize(&way, &way);
            }
            break;
        case ACTION_KEEP_AIM:
        case ACTION_TURN_KEEP_AIM:
        case ACTION_COUNT_DOWN_AIM:
            break;
        default:
            aim_reset(&state->aim);
            break;
        }
    } else {
        CharacterState *state = current_state;
        if (state->touch.state) {
            switch (state->action) {
            case ACTION_TRACK_TOUCH:
            case ACTION_AIM_TOUCH_STRAIGHT:
            case ACTION_LEAN_STEER_AIM:
            case ACTION_TURN_TO_TOUCH:
            case ACTION_AIM_TOUCH:
                vector_copy3(&state->aim.point, &state->touch.point);
                break;
            }
        }
    }
}

// RULE_KIND_AXES.byte_a selects which axes follow the ground normal
#define AXES_RULE_HEADING_UP 0 // heading only
#define AXES_RULE_BOTH 1 // body and heading

void current_axes_set(void)
{
    CharacterState *state = current_state;
    if (state->surroundings.found && unit_can_act(current_unit)) {
        vector_copy3(&state->decision.ground_normal,
                     &state->surroundings.normal);
    }
    state->view_mode = VIEW_MODE_ACROSS;
    Vector *body_up = &state->body_up;
    vector_copy3(body_up, &world_up);
    Vector *heading_up = &state->heading_up;
    vector_copy3(heading_up, &world_up);
    UnitRule *rule = current_axes_rule();
    if (rule) {
        switch (rule->byte_a) {
        case AXES_RULE_HEADING_UP:
            vector_copy3(heading_up, &state->decision.ground_normal);
            break;
        case AXES_RULE_BOTH:
            vector_copy3(body_up, &state->decision.ground_normal);
            vector_copy3(heading_up, &state->decision.ground_normal);
            break;
        }
    } else {
        switch (state->action) {
        case ACTION_SURFACE_STEER_29:
        case ACTION_SURFACE_FACE_POINT:
        case ACTION_SURFACE_STRAIGHT:
        case ACTION_SURFACE_FACE_UP:
        case ACTION_SURFACE_STICK_HELD:
        case ACTION_SURFACE_AHEAD:
        case ACTION_SLOPE_HEADING:
        case ACTION_SLOPE_KEEP_JUMP:
        case ACTION_IDLE_ON_SURFACE:
        case ACTION_SURFACE_STICK_SNAP:
        case ACTION_SURFACE_STICK:
        case ACTION_SURFACE_HEADING:
            vector_copy3(body_up, &state->decision.ground_normal);
            vector_copy3(heading_up, &state->decision.ground_normal);
            break;
        case ACTION_LEAN_STEER_OPEN:
        case ACTION_LEAN_STEER_CAMERA_BEHIND:
        case ACTION_LEAN_STEER:
        case ACTION_LEAN_STEER_AIM:
        case ACTION_LEAN_AHEAD_38:
        case ACTION_LEAN_TO_POINT:
        case ACTION_LEAN_AHEAD_3D:
            current_axes_leaning(heading_up, body_up);
            break;
        case ACTION_LEAN_STEER_START_ON_SURFACE:
            if (current_unit->motion_request) {
                vector_copy3(heading_up, &state->decision.ground_normal);
            } else {
                current_axes_leaning(heading_up, body_up);
            }
            break;
        case ACTION_SURFACE_STEER_27:
            vector_copy3(body_up, &state->decision.ground_normal);
            vector_copy3(heading_up, &state->decision.ground_normal);
            break;
        case ACTION_JUMP_LAUNCH:
        case ACTION_JUMP_TO_POINT:
        case ACTION_JUMP_TILTED:
            if (current_unit->motion_request) {
                Vector between;
                vector_scale(&between, &state->decision.ground_normal, 2.0F);
                vector_add(&between, &between, &world_up);
                vector_normalize(heading_up, &between);
            } else {
                floats3_copy(&heading_up->x, &state->body_space._21);
            }
            break;
        case ACTION_JUMP_TRAVEL:
        case ACTION_JUMP_FACE_UP:
        case ACTION_JUMP_FORWARD:
        case ACTION_JUMP_NORMAL:
        case ACTION_JUMP_FACE_NORMAL:
        case ACTION_ANGLED_JUMP:
        case ACTION_JUMP_NORMAL_KEEP_COUNT:
        case ACTION_JUMP_STRAIGHT:
        case ACTION_JUMP_ALONG_UP:
            if (current_unit->motion_request) {
                vector_copy3(heading_up, &state->decision.ground_normal);
            } else {
                floats3_copy(&heading_up->x, &state->body_space._21);
            }
            break;
        case ACTION_JUMP_FORWARD_UP:
            if (current_unit->motion_request) {
                floats3_copy(&heading_up->x, &state->body_space._31);
            } else {
                floats3_copy(&heading_up->x, &state->body_space._21);
            }
            break;
        case ACTION_WALL_A0:
        case ACTION_WALL_A1:
        case ACTION_WALL_A2:
            vector_copy3(body_up, &state->decision.wall_normal);
            vector_copy3(heading_up, &state->decision.wall_normal);
            break;
        case ACTION_MATCH_LEDGE_HEIGHT:
        case ACTION_GROUND_UP_16:
        case ACTION_GROUND_UP_20:
            if (current_unit->move_class == MOVE_CLASS_GROUND) {
                vector_copy3(heading_up, &state->decision.ground_normal);
            } else {
                floats3_copy(&heading_up->x, &state->body_space._21);
            }
            break;
        case ACTION_SLOPE:
        case ACTION_SLOPE_SKIP_DROP_TALLY:
        case ACTION_AIR_FACE_CONE:
        case ACTION_AIR_FACE_CONE_WALL_AHEAD:
        case ACTION_ALIGN_SURFACE:
        case ACTION_ALIGN_OVER_STEPS:
            if (current_unit->move_class != MOVE_CLASS_GROUND &&
                current_unit->move_class != MOVE_CLASS_KEPT_ON_REST) {
                floats3_copy(&heading_up->x, &state->body_space._21);
            } else {
                int tilt =
                    (int)(atan2(length_xz(state->decision.ground_normal.x,
                                          state->decision.ground_normal.z),
                                state->decision.ground_normal.y) *
                          RADIANS_TO_ANGLE);
                // project world_up onto the slope for body_up. on level ground
                // the result is zero. past 120 degrees keep body_up vertical
                // and use the horizontal normal for heading_up
                if (tilt <= ANGLE_TURN / 3) {
                    Vector across;
                    vector_cross(&across, &state->decision.ground_normal,
                                 &world_up);
                    vector_cross(body_up, &across,
                                 &state->decision.ground_normal);
                    vector_copy3(heading_up, &state->decision.ground_normal);
                } else {
                    Vector across;
                    vector_cross(&across, &state->decision.ground_normal,
                                 &world_up);
                    vector_cross(heading_up, &world_up, &across);
                }
            }
            break;
        case ACTION_STICK_GOAL:
        case ACTION_HOLD_ALIGN:
            // @hack spelling: the squared length check negates <= rather
            // than using >
            if (!(vector_length_squared(&state->direction) <=
                  WAY_LEAST_SQUARE)) {
                // project world_up perpendicular to the facing direction
                Vector side;
                vector_cross(&side, &world_up, &state->direction);
                vector_cross(&side, &state->direction, &side);
                vector_normalize(&side, &side);
                // @hack redundant: load x early and keep both barriers instead
                // of using two vector_copy3 calls
                float x = side.x;
                _ReadWriteBarrier();
                body_up->x = x;
                body_up->y = side.y;
                body_up->z = side.z;
                _ReadWriteBarrier();
                vector_copy3(heading_up, &side);
            }
            break;
        case ACTION_SWIM_PULL:
        case ACTION_SWIM_PROPEL:
            if (state->action_next == ACTION_SWIM_PROPEL) {
                current_axes_stick(heading_up, body_up);
            }
            break;
        case ACTION_STICK_UPRIGHT:
            current_axes_stick_way(heading_up, body_up);
            break;
        case ACTION_GOAL_TILTED:
            current_axes_toward(heading_up, body_up);
            break;
        case ACTION_FIT_GROUND:
        case ACTION_FIT_GROUND_SLOW:
            ground_fit_normal_get(heading_up, body_up);
            break;
        case ACTION_HOLD_UPRIGHT:
        case ACTION_HOLD_RULE_FACING:
        case ACTION_PULL_AHEAD:
            break;
        default:
            switch (current_unit->move_class) {
            case MOVE_CLASS_GROUND:
                if (unit_has_trait(current_unit, TRAIT_BODY_UP_FROM_REST)) {
                    vector_copy3(body_up, &state->decision.rest_normal);
                }
                vector_copy3(heading_up, &state->decision.ground_normal);
                break;
            case MOVE_CLASS_HOLD_TARGET:
                state->view_mode = VIEW_MODE_SCREEN;
                break;
            case MOVE_CLASS_KEPT_ON_REST:
                vector_copy3(body_up, &state->decision.rest_normal);
                vector_copy3(heading_up, &state->decision.ground_normal);
                break;
            case MOVE_CLASS_AFLOAT:
                current_axes_volume(heading_up, body_up);
                break;
            }
            break;
        }
    }
    // @hack redundant: reread current_state even though state already holds it
    state = current_state;
    if (current_unit->move_class == MOVE_CLASS_GROUND &&
        state->surroundings.tilt > ANGLE_TURN / 6) {
        state->view_mode = VIEW_MODE_TILTED;
    }
    unit_spaces_update(current_unit);
}

// weight of the surface ahead falls from 1 to 0 between these distances
#define AHEAD_FULL_WEIGHT 1.0F
#define AHEAD_ZERO_WEIGHT 3.0F

// align heading_up with the surface. lean the body upright when facing across
// the slope, less when facing uphill or downhill. on slopes steeper than 60
// degrees blend in the face ahead if the normals agree within 60 degrees
void current_axes_leaning(Vector *heading_up, Vector *body_up)
{
    if (current_state->surroundings.found) {
        Vector normal;
        vector_copy3(&normal, &current_state->decision.ground_normal);
        Vector lean_to;
        vector_copy3(&lean_to, &world_up);
        if (current_state->surroundings.tilt > ANGLE_TURN / 6 &&
            current_state->surroundings.ahead_distance < AHEAD_ZERO_WEIGHT &&
            vector_angle_units(&normal,
                               &current_state->surroundings.ahead_normal) <=
                ANGLE_TURN / 6) {
            float share = (current_state->surroundings.ahead_distance -
                           AHEAD_FULL_WEIGHT) /
                          (AHEAD_ZERO_WEIGHT - AHEAD_FULL_WEIGHT);
            Vector toward;
            vector_copy3(&toward, &current_state->surroundings.ahead_normal);
            if (share > 0.0F) {
                Vector part;
                vector_scale(&toward, &toward, 1.0F - share);
                vector_scale(&part, &normal, share);
                vector_add(&toward, &toward, &part);
            }
            vector_normalize(&normal, &toward);
        }
        // for an overhang, tilt the normal toward the uphill tangent. directly
        // overhead, keep the downward normal
        if (normal.y < 0.0F) {
            Vector side;
            vector_cross_inline(&side, &normal, &lean_to);
            // @hack spelling: the length check on side negates <= rather
            // than using >
            if (!(vector_length_squared(&side) <= WAY_LEAST_SQUARE)) {
                vector_cross_inline(&side, &side, &normal);
                // @hack spelling: this second length check on side also negates
                // <= rather than using >
                if (!(vector_length_squared(&side) <= WAY_LEAST_SQUARE)) {
                    vector_add(&side, &side, &normal);
                    vector_normalize(&lean_to, &side);
                }
            } else {
                vector_set_length(&lean_to, &lean_to, -1.0F);
            }
        }
        int angle = (short)current_state->surroundings.heading;
        angle = ABS(angle);
        float lean = sin(angle * ANGLE_TO_RADIANS);
        Vector leant;
        // @hack spelling: the extra block limits the scope of lean_by and sum
        {
            Vector lean_by;
            vector_scale(&lean_by, &lean_to, lean);
            Vector sum;
            vector_add(&sum, &lean_by, &normal);
            vector_normalize(&leant, &sum);
        }
        vector_copy3(heading_up, &current_state->decision.ground_normal);
        vector_copy3(body_up, &leant);
    } else {
        vector_copy3(heading_up, &world_up);
        vector_copy3(body_up, &world_up);
    }
}

void current_axes_volume(Vector *heading_up, Vector *body_up)
{
    vector_copy3(heading_up, &current_state->water_up);
    vector_copy3(body_up, &current_state->water_up);
}

// radians per unit of stick deflection, up to 70 degrees
#define STICK_TILT_RADIANS 0.009619925F
// restore forward and backward tilt gradually between these clearances
#define TILT_CLEARANCE_LEAST 0.5F
#define TILT_CLEARANCE_FULL 1.5F

// limit forward tilt near the floor and backward tilt near the water surface.
// contact in either direction still allows sideways tilt
void current_axes_stick(Vector *heading_up, Vector *body_up)
{
    Vector tilted;
    CharacterState *state = current_state;
    if (state->stick.band & STICK_OFF_REST) {
        int angle = state->stick.heading;
        // default underwater controls swap forward and back
        if (!system_save.underwater_stick_inverted) {
            angle = (-ANGLE_HALF_TURN - angle) & (ANGLE_TURN - 1);
        }
        if (angle < ANGLE_TURN / 8) {
            state->stick_quarter = STICK_QUARTER_AHEAD;
        } else if (angle < 3 * ANGLE_TURN / 8) {
            state->stick_quarter = STICK_QUARTER_SIDE;
        } else if (angle < 5 * ANGLE_TURN / 8) {
            state->stick_quarter = STICK_QUARTER_BEHIND;
        } else if (angle < 7 * ANGLE_TURN / 8) {
            state->stick_quarter = STICK_QUARTER_SIDE;
        } else {
            state->stick_quarter = STICK_QUARTER_AHEAD;
        }
        float tilt = state->stick.length * STICK_TILT_RADIANS;
        if (angle >= ANGLE_QUARTER_TURN && angle <= 3 * ANGLE_QUARTER_TURN) {
            if (angle > 3 * ANGLE_TURN / 8 && angle < 5 * ANGLE_TURN / 8) {
                if ((state->contact_normals[0] & NORMAL_DOWN) ||
                    state->water_distance <= TILT_CLEARANCE_LEAST) {
                    tilt = sin(angle_radians(angle)) * tilt;
                    angle = ANGLE_QUARTER_TURN;
                } else if (state->water_distance < TILT_CLEARANCE_FULL) {
                    float radians = angle_radians(angle);
                    float side = sin(radians);
                    float back = cos(radians) *
                                 (state->water_distance - TILT_CLEARANCE_LEAST);
                    tilt = sqrt(back * back + side * side) * tilt;
                    angle = (int)(atan2(side, back) * RADIANS_TO_ANGLE);
                }
            }
        } else if (state->surroundings.found ||
                   (state->contact_normals[0] & NORMAL_UP) ||
                   state->surroundings.ground_height <= TILT_CLEARANCE_LEAST) {
            tilt = sin(angle_radians(angle)) * tilt;
            angle = ANGLE_QUARTER_TURN;
        } else if (state->surroundings.ground_height < TILT_CLEARANCE_FULL) {
            float radians = angle_radians(angle);
            float side = sin(radians);
            float ahead = cos(radians) * (state->surroundings.ground_height -
                                          TILT_CLEARANCE_LEAST);
            tilt = sqrt(ahead * ahead + side * side) * tilt;
            angle = (int)(atan2(side, ahead) * RADIANS_TO_ANGLE);
        }
        vector_copy3(&tilted, &world_up);
        if (0.0F != tilt) {
            matrix_push(&state->heading_space);
            matrix_rotate_y(angle);
            matrix_rotate_x_radians(tilt);
            matrix_current_transform_direction_in_place(&tilted.x);
            matrix_pop(1);
        }
    } else {
        state->stick_quarter = STICK_QUARTER_REST;
        vector_copy3(&tilted, &world_up);
    }
    vector_copy3(body_up, &tilted);
    vector_copy3(heading_up, &world_up);
}

// keep body_up perpendicular to the stick direction without normalizing it
void current_axes_stick_way(Vector *heading_up, Vector *body_up)
{
    Vector up;
    if (current_state->stick.band & STICK_OFF_REST) {
        Vector way;
        Vector across;
        current_stick_direction(&way);
        vector_cross_inline(&across, &world_up, &way);
        vector_cross_inline(&up, &way, &across);
    } else {
        vector_copy3(&up, &world_up);
    }
    vector_copy3(body_up, &up);
    vector_copy3(heading_up, &world_up);
}

// as in current_axes_stick_way, using the direction to the goal
void current_axes_toward(Vector *heading_up, Vector *body_up)
{
    Vector up;
    CharacterState *state = current_state;
    if (state->goal_set) {
        Vector way;
        Vector across;
        vector_subtract(&way, &state->goal, &current_unit->positions[0]);
        vector_cross_inline(&across, &world_up, &way);
        vector_cross_inline(&up, &way, &across);
    } else {
        vector_copy3(&up, &world_up);
    }
    vector_copy3(body_up, &up);
    vector_copy3(heading_up, &world_up);
}

// the other character's previous facing rules set our goal and direction.
// transform both from the other character's snapshot space
void current_face_by_rules(Unit *other)
{
    CharacterState *other_state = &character_states[other->record];
    Vector point;
    Vector way;
    UnitRule *rule = unit_rule(
        other, UNIT_RULE_KEY(RULE_KIND_FACING_GOAL, UNIT_RULE_BEFORE));
    if (rule) {
        point_set(&point, rule->float_a, rule->float_b, rule->float_c);
        matrix_stack_push();
        matrix_load_at(&other_state->decision.snapshot.unit_matrix,
                       &other_state->decision.snapshot.unit_point.x);
        matrix_current_transform_point(&current_state->goal.x, &point.x);
        matrix_pop(1);
        current_state->goal_set = 1;
        current_state->goal_kept = 1;
    }
    rule = unit_rule(
        other, UNIT_RULE_KEY(RULE_KIND_FACING_DIRECTION, UNIT_RULE_BEFORE));
    if (rule) {
        point_set(&way, rule->float_a, rule->float_b, rule->float_c);
        point_transform_inline(&way.x, &way.x,
                               &other_state->decision.snapshot.unit_matrix);
        current_direction_set(&way);
    }
}

#define OBJECT_AHEAD_REACH 6.0F
#define TARGET_AHEAD_REACH 20.0F
#define TARGET_NEAR_REACH 6.0F

void current_face_by_action(void)
{
    CharacterState *state = current_state;
    int rule_heading;
    Vector to_point;
    Vector stick_way;
    Vector object_offset;
    Vector pushed_offset;
    Vector target_way;
    Vector ahead_way;
    Vector flat;
    Vector turned;
    Vector travel;
    Vector sent;
    switch (state->action) {
    case ACTION_STEER:
    case ACTION_STEER_08:
    case ACTION_STEER_09:
    case ACTION_SURFACE_STICK_SNAP:
    case ACTION_SURFACE_STICK:
    case ACTION_AFLOAT_TURN:
    case ACTION_SINK_TURN:
        current_heading_set((state->stick.band & STICK_OFF_REST)
                                ? state->stick.heading
                                : current_direction_heading());
        break;
    case ACTION_STRAIGHT_07:
    case ACTION_STRAIGHT_0B:
    case ACTION_STRAIGHT_GUARD_HELD_MORE:
    case ACTION_AIM_TOUCH_STRAIGHT:
    case ACTION_SURFACE_STRAIGHT:
    case ACTION_STRAIGHT_2D:
    case ACTION_STRAIGHT_36:
    case ACTION_LEAN_AHEAD_38:
    case ACTION_SURFACE_AHEAD:
    case ACTION_LEAN_AHEAD_3D:
    case ACTION_STRAIGHT_3E:
    case ACTION_STRAIGHT_3F:
    case ACTION_STRAIGHT_40:
    case ACTION_STRAIGHT_42:
    case ACTION_STRAIGHT_RATE_TURN:
    case ACTION_ADVANCE_UNLESS_IN_REACH:
    case ACTION_STRAIGHT_65:
    case ACTION_STRAIGHT_66:
    case ACTION_STRAIGHT_9A:
    case ACTION_SLIDE:
    case ACTION_PULL_AHEAD:
    case ACTION_ADVANCE_GUARD_INPUT:
        current_heading_set(0);
        break;
    case ACTION_FOLLOW_DIRECTION:
    case ACTION_SURFACE_HEADING:
        current_heading_set(current_direction_heading());
        break;
    case ACTION_RULE_HEADING:
    case ACTION_HOLD_RULE_FACING:
        if (unit_rule_heading(&rule_heading, current_unit)) {
            current_heading_set(rule_heading);
        } else {
            current_heading_set(0);
        }
        break;
    case ACTION_TURN_TO_PUSH:
        if (current_unit->motion_request) {
            current_heading_set(state->stick.push_heading);
        } else {
            current_heading_set(current_direction_heading());
        }
        break;
    case ACTION_FOLLOW_RULE_OR_PUSH:
        if (current_unit->motion_request) {
            if (unit_rule_heading(&rule_heading, current_unit)) {
                current_heading_set(rule_heading);
            } else {
                current_heading_set(state->stick.push_heading);
            }
        } else {
            current_heading_set(current_direction_heading());
        }
        break;
    case ACTION_SURFACE_STICK_HELD:
        if (current_unit->motion_request) {
            current_heading_set(current_upright_heading_held());
        } else {
            current_heading_set(current_surface_stick_heading());
        }
        break;
    case ACTION_LEAN_STEER_OPEN:
    case ACTION_SURFACE_STEER_27:
    case ACTION_LEAN_STEER_CAMERA_BEHIND:
    case ACTION_SURFACE_STEER_29:
    case ACTION_LEAN_STEER:
    case ACTION_LEAN_STEER_AIM:
    case ACTION_LEAN_STEER_START_ON_SURFACE:
        current_heading_set(current_surface_stick_heading());
        break;
    case ACTION_LEAN_TO_POINT:
        if (state->toward_point_set) {
            to_point.x = state->toward_point.x - current_unit->position[0];
            to_point.y = state->toward_point.y - current_unit->position[1];
            to_point.z = state->toward_point.z - current_unit->position[2];
            vector_normalize(&to_point, &to_point);
            current_direction_set(&to_point);
        } else {
            current_heading_set(0);
        }
        break;
    case ACTION_TURN_TO_RULE_OR_PUSH:
    case ACTION_TURN_IN_PLACE:
        if (current_unit->motion_request) {
            current_heading_set(unit_rule_heading(&rule_heading, current_unit)
                                    ? rule_heading
                                    : state->stick.push_heading);
        } else if (state->strike_continued) {
            current_heading_set(0);
        } else {
            current_heading_set(current_direction_heading());
        }
        break;
    case ACTION_UPRIGHT_ADVANCE:
        current_heading_set(current_upright_headings(0));
        break;
    case ACTION_SURFACE_FACE_UP:
        current_direction_set(&world_up);
        break;
    case ACTION_SLOPE_HEADING:
    case ACTION_SLOPE_KEEP_JUMP:
        if (current_unit->motion_request) {
            int heading = state->surroundings.heading;
            if (unit_rule_heading(&rule_heading, current_unit)) {
                heading += rule_heading;
            }
            current_heading_set(heading);
        } else {
            current_heading_set(current_direction_heading());
        }
        break;
    case ACTION_TURN_WRAPPED_BY_RULE:
        if (current_unit->motion_request) {
            current_heading_set(state->stick.heading);
        } else {
            current_heading_set(current_direction_heading());
        }
        break;
    case ACTION_FOLLOW_PUSH:
    case ACTION_DROP:
        if (current_unit->motion_request) {
            if (current_unit->move_class == MOVE_CLASS_GROUND) {
                current_heading_set(state->stick.push_heading);
            } else {
                current_heading_set(0);
            }
        } else {
            current_heading_set(current_direction_heading());
        }
        break;
    case ACTION_STICK_ADVANCE:
    case ACTION_STICK_FACE_POINT:
    case ACTION_STICK_ALONG_UP_52:
    case ACTION_STICK_GOAL:
    case ACTION_STICK_UPRIGHT:
    case ACTION_STICK_ALONG_UP_AE:
        current_stick_direction(&stick_way);
        current_direction_set(&stick_way);
        break;
    case ACTION_AIR_STICK_THRUST:
        if (current_unit->motion_request) {
            if (current_unit->move_class == MOVE_CLASS_GROUND) {
                current_heading_set(state->stick.push_heading);
            } else {
                current_heading_set(0);
            }
        } else if (current_unit->move_class != MOVE_CLASS_GROUND) {
            current_heading_set(state->stick.heading);
        } else {
            current_heading_set(current_direction_heading());
        }
        break;
    case ACTION_SEEK_OBJECT:
        if (current_unit->motion_request) {
            if (current_unit->move_class == MOVE_CLASS_GROUND) {
                int heading = 0;
                unsigned short kind = current_unit->kind;
                if ((kind == CHAR_RYU || kind == CHAR_E_RYU) &&
                    current_nearest_object_ahead(&object_offset.x, 0,
                                                 OBJECT_AHEAD_REACH,
                                                 ANGLE_TURN / 16)) {
                    point_transform(&object_offset.x, &object_offset.x,
                                    &state->body_space_inverse);
                    heading = (int)(atan2(object_offset.x, object_offset.z) *
                                    RADIANS_TO_ANGLE);
                }
                current_heading_set(heading);
            } else {
                current_heading_set(0);
            }
        } else {
            current_heading_set(current_direction_heading());
        }
        break;
    case ACTION_PUSH_TO_OBJECT:
        if (current_unit->motion_request) {
            if (current_unit->move_class == MOVE_CLASS_GROUND) {
                unsigned short kind = current_unit->kind;
                // @hack type: narrow push_heading to short before assigning
                // it to an int
                int heading = (short)state->stick.push_heading;
                if ((kind == CHAR_RYU || kind == CHAR_E_RYU) &&
                    current_nearest_object_ahead(&pushed_offset.x, heading,
                                                 OBJECT_AHEAD_REACH,
                                                 ANGLE_TURN / 16)) {
                    point_transform(&pushed_offset.x, &pushed_offset.x,
                                    &state->body_space_inverse);
                    heading = (int)(atan2(pushed_offset.x, pushed_offset.z) *
                                    RADIANS_TO_ANGLE);
                }
                current_heading_set(heading);
            } else {
                current_heading_set(0);
            }
        } else {
            current_heading_set(current_direction_heading());
        }
        break;
    case ACTION_SEEK_TARGET:
    case ACTION_SEEK_TARGET_SKIP_PRIOR_TALLY: {
        Unit *unit = current_unit;
        if (unit->motion_request) {
            int heading = state->stick.push_heading;
            if (current_target_ahead(&target_way.x, heading, TARGET_AHEAD_REACH,
                                     ANGLE_HALF_TURN)) {
                current_direction_set_flat(&target_way);
            } else if ((unit->kind == CHAR_RYU || unit->kind == CHAR_E_RYU) &&
                       current_nearest_object_ahead(&target_way.x, 0,
                                                    OBJECT_AHEAD_REACH,
                                                    ANGLE_HALF_TURN)) {
                point_transform(&target_way.x, &target_way.x,
                                &state->body_space_inverse);
                current_heading_set((int)(atan2(target_way.x, target_way.z) *
                                          RADIANS_TO_ANGLE));
            } else {
                current_heading_set(state->stick.push_heading);
            }
        } else {
            current_heading_set(current_direction_heading());
        }
        break;
    }
    case ACTION_SEEK_NEAR_TARGET:
        if (current_unit->motion_request) {
            if (current_target_ahead(&ahead_way.x, 0, TARGET_NEAR_REACH,
                                     ANGLE_TURN / 12)) {
                current_direction_set_flat(&ahead_way);
            } else {
                current_heading_set(0);
            }
        } else {
            current_heading_set(current_direction_heading());
        }
        break;
    case ACTION_REVERSE_PROBE_63:
    case ACTION_REVERSE_PROBE_64:
        current_heading_set(state->surroundings.heading + ANGLE_HALF_TURN);
        break;
    case ACTION_HIT_67:
    case ACTION_HIT_68:
    case ACTION_HIT_6A:
    case ACTION_FATAL_HIT:
    case ACTION_HIT:
    case ACTION_HIT_REST_RUMBLE:
        if (current_unit->motion_request) {
            // remove the component of the blow along heading_up
            vector_scale_along(&flat, &state->blow.direction,
                               &state->heading_up, 0.0F);
            current_direction_set(&flat);
        } else {
            current_heading_set(current_direction_heading());
        }
        break;
    case ACTION_JUMP_LAUNCH:
    case ACTION_JUMP_TO_POINT:
        if (current_unit->motion_request) {
            current_heading_set(current_direction_heading());
        } else {
            current_heading_set(state->stick.heading);
        }
        break;
    case ACTION_JUMP_FACE_UP:
        if (current_unit->motion_request) {
            current_direction_set(&state->heading_up);
        }
        break;
    case ACTION_JUMP_FORWARD:
    case ACTION_JUMP_STRAIGHT:
    case ACTION_JUMP_ALONG_UP:
    case ACTION_JUMP_FORWARD_UP:
    case ACTION_JUMP_AHEAD:
    case ACTION_JUMP_TILTED:
        if (current_unit->motion_request) {
            current_heading_set(0);
        }
        break;
    case ACTION_ANGLED_JUMP:
        if (current_unit->motion_request) {
            // bisect the ground normal and its rotation by the negative rule
            // heading. keep only the horizontal direction
            vector_copy3(&turned, &state->decision.ground_normal);
            if (unit_rule_heading(&rule_heading, current_unit)) {
                matrix_push_base();
                matrix_rotate_y(-rule_heading);
                matrix_current_transform_direction_in_place(&turned.x);
                matrix_pop(1);
            }
            vector_set_length(&turned, &turned, 1.0F);
            // @hack redundant: reread current_state even though state
            // already holds it
            state = current_state;
            vector_add(&turned, &turned, &state->decision.ground_normal);
            turned.y = 0.0F;
            vector_normalize(&turned, &turned);
            current_direction_set(&turned);
        }
        break;
    case ACTION_JUMP_NORMAL:
    case ACTION_JUMP_NORMAL_KEEP_COUNT:
        if (current_unit->motion_request) {
            vector_copy3(&travel, &state->smoothed_travel);
            vector_set_length(&travel, &travel, 1.0F);
            // @hack redundant: reread current_state even though state
            // already holds it
            state = current_state;
            vector_add(&travel, &travel, &state->decision.ground_normal);
            travel.y = 0.0F;
            vector_normalize(&travel, &travel);
            current_direction_set(&travel);
        }
        break;
    case ACTION_JUMP_FACE_NORMAL:
        if (current_unit->motion_request) {
            current_direction_set(&state->decision.ground_normal);
        }
        break;
    case ACTION_HIT_LAUNCH:
    case ACTION_HIT_LAUNCH_NO_GRAVITY:
        if (current_unit->motion_request) {
            // @bug uninitialized: without a reaction or valid launch level,
            // blow_level_direction returns 0 and leaves sent uninitialized.
            // current_direction_set still reads it
            blow_level_direction(&sent, &state->blow);
            current_direction_set(&sent);
        }
        break;
    case ACTION_HOLD_APPROACH:
    case ACTION_HOLD_ALIGN:
    case ACTION_HOLD_HIT_OWNER:
        if (!state->hold.state ||
            (!current_unit->motion_request && !state->goal_set)) {
            break;
        }
        if (state->hold.kind == HOLD_FOLLOW_FACING) {
            current_face_by_rules(state->hold.unit);
        } else if (state->action == ACTION_HOLD_ALIGN && !state->hang.hung &&
                   state->hang.released) {
            current_face_by_rules(state->hang.unit);
        }
        break;
    case ACTION_MATCH_PARTNER:
        break;
    case ACTION_SWIM_PULL:
    case ACTION_SWIM_PULL_UPRIGHT:
    case ACTION_SWIM_PROPEL:
    case ACTION_RISE_OR_SINK:
    case ACTION_SINK_SLOW_TURN: {
        // mirror backward input into the forward half and scale the turn by
        // stick deflection
        int heading = (short)state->stick.heading;
        if (heading > ANGLE_QUARTER_TURN || heading < -ANGLE_QUARTER_TURN) {
            heading = (short)(-ANGLE_HALF_TURN - heading);
        }
        if (state->stick.band & STICK_OFF_REST) {
            // @hack type: an unsigned short cast narrows the scaled heading.
            // current_heading_set already masks the int
            heading = (unsigned short)(state->stick.length * heading /
                                       PAD_STICK_FULL);
        }
        current_heading_set(heading);
        break;
    }
    case ACTION_HANG_TURN:
    case ACTION_FIT_GROUND_SLOW:
    case ACTION_CARRY_JUMP:
    case ACTION_AFLOAT_SLOW_TURN_A5:
    case ACTION_AFLOAT_SLOW_TURN_A6:
    case ACTION_AFLOAT_PULL:
        current_heading_set(state->stick.heading);
        break;
    default:
        current_heading_set(state->stick.heading);
        break;
    }
    if (current_unit->move_class == MOVE_CLASS_GROUND ||
        current_unit->move_class == MOVE_CLASS_KEPT_ON_REST) {
        vector_copy3(&state->decision.last_direction, &current_unit->direction);
    }
}

PartTreeEntry *model_tree_entry(Model *model, int part)
{
    return model_file_tree_entry(model->file, part);
}

// RULE_KIND_LOOK.byte_a selects the look target. hanging characters inherit the
// host's move class and subclass for these tests

// on the ground in the default subclass, prefer the nearest character. if none
// is in range, idle characters also check visible items and objects. Ryu skips
// both searches in RYU_SKIP_NEAREST_LOOK_MOVES
#define LOOK_RULE_NEAREST 1
#define LOOK_RULE_PLAYER 2
#define LOOK_RULE_PLAYER_DEFAULT 3
#define LOOK_RULE_PLAYER_GROUND_DEFAULT 4

#define LOOK_CHARACTER_REACH 8.0F
#define LOOK_SIGHT_REACH 15.0F

void unit_look_target_choose(unsigned short index)
{
    unsigned char kind = LOOK_NOTHING;
    unsigned char target = 0;
    Unit *unit = current_unit_set(index);
    if (!unit) {
        return;
    }
    current_index = index;
    current_info = &character_infos[unit->record];
    current_state = &character_states[unit->record];
    UnitRule *rule = unit_look_rule(unit);
    if (rule) {
        unsigned char look = rule->byte_a;
        unsigned char move_class = unit->move_class;
        unsigned char subclass = unit->move_subclass;
        if (subclass == MOVE_SUBCLASS_HUNG && current_state->hang.hung) {
            move_class = current_state->hang.unit->move_class;
            subclass = current_state->hang.unit->move_subclass;
        }
        switch (look) {
        case LOOK_RULE_NEAREST:
            if (move_class == MOVE_CLASS_GROUND &&
                subclass == MOVE_SUBCLASS_DEFAULT &&
                !ryu_skips_nearest_look(unit)) {
                float nearest = 0.0F;
                int found_index = 0;
                int found = 0;
                int i;
                float distance;
                for (i = 0; i < UNITS; i++) {
                    if (index == i) {
                        continue;
                    }
                    // @hack redundant: character_in_range_signed rechecks the
                    // loop bound on i. a call to character_at skips the repeat
                    Unit *other = character_in_range_signed(i);
                    if (!other) {
                        continue;
                    }
                    Vector apart;
                    vector_subtract(&apart, &other->positions[0],
                                    &unit->positions[0]);
                    distance = vector_length(&apart);
                    if ((!found || distance < nearest) &&
                        distance < LOOK_CHARACTER_REACH) {
                        found = 1;
                        found_index = i;
                        nearest = distance;
                    }
                }
                if (found) {
                    kind = LOOK_UNIT;
                    target = found_index;
                } else if (current_state->action == ACTION_IDLE) {
                    // trace from the first child of the focus part (fallback
                    // part 0) to the center of the target's first mesh
                    int part = 0;
                    PartTreeEntry *focus = unit_focus_entry(unit);
                    if (focus) {
                        part = focus->children[0];
                    }
                    Vector from;
                    vector_copy3(&from, &unit->points[part]);
                    nearest = LOOK_SIGHT_REACH;
                    found = 0;
                    for (i = 0; i < UNITS; i++) {
                        if ((units[i].family == UNIT_ITEM &&
                             item_unit_is_look_target(i)) ||
                            (units[i].family == UNIT_OBJECT &&
                             object_is_look_target(i))) {
                            Unit *other = &units[i];
                            Vector apart;
                            vector_subtract(&apart, &other->positions[0],
                                            &unit->positions[0]);
                            distance = vector_length(&apart);
                            if (distance < nearest) {
                                Vector to;
                                vector_copy3(&to, &other->positions[0]);
                                if (other->model) {
                                    Mesh *mesh =
                                        model_file_mesh(other->model->file, 0);
                                    matrix_push(&other->matrices[0]);
                                    floats3_copy(&apart.x, mesh->centre);
                                    // @hack redundant: the unused w set to 1
                                    apart.w = 1.0F;
                                    matrix_current_transform_direction_in_place(
                                        &apart.x);
                                    matrix_pop(1);
                                    vector_add(&to, &to, &apart);
                                }
                                if (!probe_segment_sight(&from.x, &to.x, 0, 0,
                                                         0, 0)) {
                                    found = 1;
                                    found_index = i;
                                    nearest = distance;
                                }
                            }
                        }
                    }
                    if (found) {
                        kind = LOOK_UNIT;
                        target = found_index;
                    }
                }
            }
            break;
        case LOOK_RULE_PLAYER:
            kind = LOOK_UNIT;
            target = 0;
            break;
        case LOOK_RULE_PLAYER_DEFAULT:
            if (subclass == MOVE_SUBCLASS_DEFAULT) {
                kind = LOOK_UNIT;
                target = 0;
            }
            break;
        case LOOK_RULE_PLAYER_GROUND_DEFAULT:
            if (move_class == MOVE_CLASS_GROUND &&
                subclass == MOVE_SUBCLASS_DEFAULT) {
                kind = LOOK_UNIT;
                target = 0;
            }
            break;
        }
    }
    current_info->look.kind = kind;
    current_info->look.unit = target;
}
