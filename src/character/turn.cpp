#include <math.h>
#include "ai/aim.h"
#include "character/spaces.h"
#include "character/links.h"
#include "character/moving.h"
#include "character/rule.h"
#include "character/state.h"
#include "character/strike.h"
#include "character/touch.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/transform.h"
#include "math/vector.h"
#include "unit/unit.h"

void moving_axis_rotation_to_direction(Vector *to, float *angle,
                                       const Vector *direction, int axis)
{
    Matrix *body = &moving_state->body_space;
    Vector about;
    axis_rotation_to_direction(&about, angle, direction, axis, body, 0);
    // matching matrices let us use the body-space axis directly
    if (!matrices_differ(&moving_unit->matrices[0], body)) {
        floats3_copy(&to->x, &about.x);
        return;
    }
    __declspec(align(16)) Matrix between;
    matrix_inverse_rigid(&between, &moving_unit->matrices[0]);
    matrix_product(&between, body, &between);
    point_transform_inline(&to->x, &about.x, &between);
}

// turn at motion start and on a new strike chain. face down also turns on a hit
#define TOUCH_KIND_TURNS_AT_START(kind)                                        \
    ((kind) == TOUCH_KIND_TURN || (kind) == TOUCH_KIND_TURN_EXTENDED ||        \
     (kind) == TOUCH_KIND_CIRCLE_POSITIVE ||                                   \
     (kind) == TOUCH_KIND_CIRCLE_NEGATIVE ||                                   \
     (kind) == TOUCH_KIND_TURN_EXTENDED_FIRST || (kind) == TOUCH_KIND_FACE ||  \
     (kind) == TOUCH_KIND_FACE_EXTENDED ||                                     \
     (kind) == TOUCH_KIND_FACE_CIRCLE_POSITIVE ||                              \
     (kind) == TOUCH_KIND_FACE_CIRCLE_NEGATIVE ||                              \
     (kind) == TOUCH_KIND_FACE_HEADING || (kind) == TOUCH_KIND_FACE_DOWN ||    \
     (kind) == TOUCH_KIND_FACE_BULLT_09)
#define TOUCH_KIND_STOPS_NEAR(kind)                                            \
    ((kind) == TOUCH_KIND_LAND_NEAR ||                                         \
     (kind) == TOUCH_KIND_LAND_EXTENDED_NEAR ||                                \
     (kind) == TOUCH_KIND_LEVEL_NEAR ||                                        \
     (kind) == TOUCH_KIND_LEVEL_EXTENDED_NEAR ||                               \
     (kind) == TOUCH_KIND_LIMITED_NEAR ||                                      \
     (kind) == TOUCH_KIND_LIMITED_EXTENDED_NEAR)
// stopping distance for landing and level pulls
#define TOUCH_STOP_NEAR 0.5F
#define TOUCH_STOP 1.0F
// stopping distance along body z for TOUCH_KIND_PULLS_ONCE
#define TOUCH_PULLS_ONCE_STOP 2.5F
// clearance beyond the mark radius when circling
#define TOUCH_CIRCLE_CLEARANCE 0.5F
// level out below this altitude after a downward hit
#define TOUCH_LEVEL_HEIGHT 0.8F
// pitch toward the target only while airborne or underwater
#define TOUCH_KIND_PITCHES(kind)                                               \
    ((kind) == TOUCH_KIND_FACE || (kind) == TOUCH_KIND_FACE_EXTENDED ||        \
     (kind) == TOUCH_KIND_FACE_CIRCLE_POSITIVE ||                              \
     (kind) == TOUCH_KIND_FACE_CIRCLE_NEGATIVE ||                              \
     (kind) == TOUCH_KIND_FACE_HEADING || (kind) == TOUCH_KIND_FACE_DOWN ||    \
     (kind) == TOUCH_KIND_FACE_BULLT_09 ||                                     \
     (kind) == TOUCH_KIND_KEEP_POINT_PITCH)
// yaw 1 / TURN_DIVISOR of the remaining angle per step. slow from TURN_SLOWED
// to a stop at TURN_NEAREST as the target approaches the unit's axis.
// TOUCH_KIND_TURNS_ANYWHERE ignores this slowdown. pitch turns the whole angle
// at once, but also stops at TURN_NEAREST
#define TURN_NEAREST 0.25F
#define TURN_SLOWED 0.5F
#define TURN_DIVISOR 4.0F

void moving_turn_toward_touch(void)
{
    int undivided = 0; // 1 to yaw all the way in one step, up to the limit
    if (moving_state->touch.state == TOUCH_NONE) {
        return;
    }
    unsigned char kind = moving_state->touch.kind;
    if (TOUCH_KIND_PASSED_OVER(kind)) {
        return;
    }
    Unit *unit = moving_unit;
    if ((TOUCH_KIND_TURNS_AT_START(kind) || kind == TOUCH_KIND_SNAP_TURN ||
         kind == TOUCH_KIND_SNAP_TURN_EXTENDED ||
         kind == TOUCH_KIND_PULLS_ONCE) &&
        (unit->motion_request || moving_state->strike_continued)) {
        undivided = 1;
    }
    if (!undivided && TOUCH_KIND_TURNS_AT_START(kind) &&
        (kind != TOUCH_KIND_FACE_DOWN || !moving_state->dealt)) {
        return;
    }
    if (moving_state->chain.started == moving_state->chain.ended &&
        !unit_strike_goes_on(moving_index)) {
        return;
    }
    unsigned short first;
    unsigned short last;
    int ruled = unit_rule_pull_steps(&first, &last, unit, 1);
    Vector direction;
    const Vector *point = &moving_state->touch.point;
    // @hack spelling: reread the kind in the switch and the stop and yaw checks
    // instead of using kind
    switch (moving_state->touch.kind) {
    case TOUCH_KIND_LAND:
    case TOUCH_KIND_LAND_NEAR:
    case TOUCH_KIND_LAND_AHEAD:
    case TOUCH_KIND_LAND_EXTENDED:
    case TOUCH_KIND_LAND_EXTENDED_NEAR:
    case TOUCH_KIND_LEVEL:
    case TOUCH_KIND_LEVEL_NEAR:
    case TOUCH_KIND_LEVEL_AHEAD:
    case TOUCH_KIND_LEVEL_EXTENDED:
    case TOUCH_KIND_LEVEL_EXTENDED_NEAR:
    case TOUCH_KIND_LIMITED:
    case TOUCH_KIND_LIMITED_NEAR:
    case TOUCH_KIND_LIMITED_AHEAD:
    case TOUCH_KIND_LIMITED_EXTENDED:
    case TOUCH_KIND_LIMITED_EXTENDED_NEAR:
        floats3_subtract(&direction.x, &point->x, unit->position);
        direction.y = 0.0F;
        // decelerate over RULE_KIND_PULL_STEPS and cover the remaining distance
        // in the last step
        if (ruled && first <= moving_state->move_steps &&
            last >= moving_state->move_steps) {
            float length = vector_length(&direction);
            if (TOUCH_KIND_STOPS_NEAR(moving_state->touch.kind)) {
                length -= TOUCH_STOP_NEAR;
            } else {
                length -= TOUCH_STOP;
            }
            Vector pull;
            vector_set_length(&pull, &direction,
                              length * 2.0F /
                                  (last - moving_state->move_steps + 2));
            vector_copy3(&moving_state->pull, &pull);
        } else {
            vector_set(&moving_state->pull, 0.0F, 0.0F, 0.0F, 0.0F);
        }
        break;
    case TOUCH_KIND_PULLS_ONCE:
        floats3_subtract(&direction.x, &point->x, unit->position);
        direction.y = 0.0F;
        if (ruled && first <= moving_state->move_steps &&
            last >= moving_state->move_steps) {
            // set the pull on the first step and reuse it through the last
            if (first == moving_state->move_steps) {
                const Vector *ahead =
                    (const Vector *)&moving_state->body_space._31;
                float share =
                    (vector_dot(&direction, ahead) - TOUCH_PULLS_ONCE_STOP) /
                    (last - first + 1);
                Vector pull;
                vector_set_length(&pull, ahead, share);
                vector_copy3(&moving_state->pull, &pull);
            }
        } else {
            vector_set(&moving_state->pull, 0.0F, 0.0F, 0.0F, 0.0F);
        }
        break;
    // @hack spelling: separate cases for passing on either side of the mark
    // instead of using signed clearance
    case TOUCH_KIND_CIRCLE_POSITIVE:
    case TOUCH_KIND_FACE_CIRCLE_POSITIVE: {
        Vector offset;
        floats3_subtract(&offset.x, &point->x, unit->position);
        Vector side;
        vector_cross(&side, &offset, &moving_state->heading_up);
        vector_set_length(&side, &side, point->w + TOUCH_CIRCLE_CLEARANCE);
        vector_add(&direction, &side, &offset);
        break;
    }
    case TOUCH_KIND_CIRCLE_NEGATIVE:
    case TOUCH_KIND_FACE_CIRCLE_NEGATIVE: {
        Vector offset;
        floats3_subtract(&offset.x, &point->x, unit->position);
        Vector side;
        vector_cross(&side, &offset, &moving_state->heading_up);
        vector_set_length(&side, &side, -(point->w + TOUCH_CIRCLE_CLEARANCE));
        vector_add(&direction, &side, &offset);
        break;
    }
    case TOUCH_KIND_FACE_DOWN:
        if (moving_state->dealt) {
            if (moving_state->surroundings.level_ground_height <
                TOUCH_LEVEL_HEIGHT) {
                vector_copy3(&direction,
                             (const Vector *)&moving_state->heading_space._31);
            } else {
                vector_copy3(&direction,
                             (const Vector *)&moving_state->body_space._31);
            }
            break;
        }
        // fall through
    default:
        floats3_subtract(&direction.x, &point->x, unit->position);
        break;
    }

    Vector toward;
    point_transform(&toward.x, &direction.x, &moving_state->body_space_inverse);
    // @hack spelling: reread kind instead of using the earlier value
    if (unit->move_class == MOVE_CLASS_ALOFT ||
        unit->move_class == MOVE_CLASS_UNDERWATER) {
        kind = moving_state->touch.kind;
        if (TOUCH_KIND_PITCHES(kind)) {
            float axis_distance =
                sqrt(toward.y * toward.y + toward.z * toward.z);
            float pitch = atan2(-toward.y, toward.z);
            if (pitch > QUARTER_TURN_RADIANS) {
                pitch -= HALF_TURN_RADIANS;
            } else if (pitch < -QUARTER_TURN_RADIANS) {
                pitch += HALF_TURN_RADIANS;
            }
            if (0.0F != pitch && axis_distance > TURN_NEAREST) {
                matrix_push(&unit->matrices[0]);
                matrix_rotate_x_radians(pitch);
                Matrix *matrix = &unit->matrices[0];
                matrix_copy_inline(matrix, &matrix_current);
                matrix_pop(1);
                unit_spaces_update(unit);
                point_transform(&toward.x, &direction.x,
                                &moving_state->body_space_inverse);
            }
        }
    }
    float axis_distance = sqrt(toward.x * toward.x + toward.z * toward.z);
    float yaw = atan2(toward.x, toward.z);
    if (0.0F != yaw && (moving_state->touch.kind == TOUCH_KIND_TURNS_ANYWHERE ||
                        axis_distance > TURN_NEAREST)) {
        if (!undivided) {
            if (moving_state->touch.kind == TOUCH_KIND_PULLS_ONCE) {
                return;
            }
            float divisor = TURN_DIVISOR;
            if (moving_state->touch.kind != TOUCH_KIND_TURNS_ANYWHERE &&
                axis_distance < TURN_SLOWED) {
                divisor = 1.0F / (axis_distance - TURN_NEAREST);
                // @hack redundant: divisor is already above TURN_DIVISOR
                if (divisor < 1.0F) {
                    divisor = 1.0F;
                }
            }
            yaw /= divisor;
        }
        // scale the turn limit by the motion rate
        int rate;
        if (unit_rule_turn_rate(&rate, unit)) {
            float most = (rate & 0xffff) * ANGLE_TO_RADIANS;
            if (1.0F != unit->motion_rate) {
                most *= unit->motion_rate;
            }
            if (yaw > most) {
                yaw = most;
            } else if (yaw < -most) {
                yaw = -most;
            }
        }
        moving_turn_y_radians(yaw);
    }
}

int moving_aim_heading(void)
{
    int heading = 0;
    Vector point;
    if (aim_point_of(moving_index, &point.x)) {
        floats3_subtract(&point.x, &point.x, moving_unit->position);
        heading = moving_heading_of(&point.x);
    }
    return heading;
}

int moving_face_point_heading(void)
{
    int heading = 0;
    Vector point;
    if (face_point_of(moving_index, &point.x)) {
        floats3_subtract(&point.x, &point.x, moving_unit->position);
        heading = moving_heading_of(&point.x);
    }
    return heading;
}

void moving_offset_add(const float *offset)
{
    if (offset[0] != offset[0] || offset[1] != offset[1] ||
        offset[2] != offset[2]) {
        return;
    }
    floats3_add(moving_unit->position, moving_unit->position, offset);
}

void moving_turn_y(int angle)
{
    if (angle == 0) {
        return;
    }
    matrix_push(&moving_unit->matrices[0]);
    matrix_rotate_y(angle);
    matrix_copy_inline(&moving_unit->matrices[0], &matrix_current);
    matrix_pop(1);
    unit_spaces_update(moving_unit);
}

void moving_turn_y_radians(float radians)
{
    if (0.0F == radians) {
        return;
    }
    matrix_push(&moving_unit->matrices[0]);
    matrix_rotate_y_radians(radians);
    matrix_copy_inline(&moving_unit->matrices[0], &matrix_current);
    matrix_pop(1);
    unit_spaces_update(moving_unit);
}

void moving_turn_about_up(int angle)
{
    if (angle == 0) {
        return;
    }
    __declspec(align(16)) Matrix turn;
    matrix_push_base();
    matrix_rotate_axis_inline(&moving_state->heading_up.x, angle);
    matrix_copy_inline(&turn, &matrix_current);
    matrix_pop(1);
    matrix_product(&moving_unit->matrices[0], &moving_unit->matrices[0], &turn);
}

void moving_hang_turn_y_radians(float radians)
{
    if (0.0F == radians || !moving_state->hang.hung) {
        return;
    }
    matrix_push(&moving_state->hang.matrix);
    matrix_rotate_y_radians(radians);
    matrix_copy_inline(&moving_state->hang.matrix, &matrix_current);
    matrix_pop(1);
}

void moving_travel_in_space(Vector *to)
{
    point_transform_inline(&to->x, moving_unit->velocity_before,
                           &moving_state->heading_space_inverse);
}

int moving_heading_of(const float *direction)
{
    Vector seen;
    point_transform_inline(&seen.x, direction,
                           &moving_state->heading_space_inverse);
    return atan2(seen.x, seen.z) * RADIANS_TO_ANGLE;
}
