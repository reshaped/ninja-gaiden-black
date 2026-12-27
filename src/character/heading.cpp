#include <math.h>
#include "ai/aim.h"
#include "character/current.h"
#include "character/decision_block.h"
#include "character/heading.h"
#include "character/hold.h"
#include "character/input.h"
#include "character/links.h"
#include "character/snapshot.h"
#include "character/state.h"
#include "game/pad_control.h"
#include "game/pads.h"
#include "game/play.h"
#include "map/map.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "unit/kinds.h"
#include "unit/unit.h"

static inline int current_camera_action_held(unsigned char pad)
{
    return current_index != 0 && pad_actions[pad].camera_action_enabled &&
           (pad_actions[pad].camera_action_buttons & play_pads[pad].held);
}

// reduce the 90-degree turn limit by the current deviation from uphill
static inline int heading_held_toward(int rise, int heading, int target)
{
    int turn = (short)(target - heading);
    int apart = (short)(rise - heading);
    // @bug arithmetic: beyond a quarter turn from rise the limit goes negative.
    // this can turn heading away from target or past it. with rise 0 a heading
    // of 0x6000 turned toward 0x3000 ends at 0x8000
    int limit = ANGLE_TURN / 4 - ABS(apart);
    if (limit < turn) {
        turn = limit;
    } else if (-limit > turn) {
        turn = -limit;
    }
    return heading + turn;
}

// @hack link: a __forceinline copy of unit_index_of_kind replaces a direct
// call. changing it affects current_kotei_heading
static __forceinline unsigned short unit_index_of_kind_inline(int kind)
{
    unsigned short result = UNITS;
    if (kind < 0 || kind >= KIND_ANY) {
        return UNITS;
    }
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = character_in_range_signed(i);
        if (unit && kind == unit->kind) {
            result = i;
            break;
        }
    }
    return result;
}

int current_stick_heading(const Matrix *matrix, int mode)
{
    int heading = 0;
    int view_heading = matrix_view_heading(matrix, mode);
    unsigned char port = current_state->pad;
    if (port < PAD_PORTS) {
        if (play_pads[port].stick_length >= PAD_STICK_TILTED) {
            PlayPad *pad = &play_pads[port];
            // keep the previous angle on the first step below the push
            // threshold
            if (pad->stick_length < PAD_STICK_PUSHED &&
                pad->lengths[1] >= PAD_STICK_PUSHED) {
                heading = pad->angles[1] + view_heading;
            } else {
                heading = pad->stick_angle + view_heading;
            }
        }
    }
    return heading & (ANGLE_TURN - 1);
}

int matrix_view_heading(const Matrix *matrix, int mode)
{
    Vector up = {0.0F, 1.0F, 0.0F, 0.0F};
    int heading = 0;
    if (map_state == MAP_STATE_STARTED) {
        return 0;
    }
    switch (mode) {
    case VIEW_MODE_ACROSS: {
        Vector x = {1.0F, 0.0F, 0.0F, 0.0F};
        matrix_push(pad_control.view);
        matrix_product(&matrix_current, matrix, &matrix_current);
        matrix_invert_rigid();
        matrix_current_transform_direction_in_place(&x.x);
        matrix_pop(1);
        vector_cross_inline(&x, &up, &x);
        heading = (int)(atan2(x.x, x.z) * RADIANS_TO_ANGLE);
        break;
    }
    case VIEW_MODE_SCREEN: {
        Vector x = {1.0F, 0.0F, 0.0F, 0.0F};
        matrix_push(pad_control.view);
        matrix_product(&matrix_current, matrix, &matrix_current);
        matrix_current_transform_direction_in_place(&x.x);
        matrix_pop(1);
        heading = (int)(atan2(x.y, x.x * -1.0F) * RADIANS_TO_ANGLE);
        break;
    }
    case VIEW_MODE_TILTED: {
        Vector z = {0.0F, 0.0F, 1.0F, 0.0F};
        Vector y;
        matrix_push(pad_control.view);
        matrix_invert_rigid();
        matrix_current_transform_direction_in_place(&z.x);
        matrix_pop(1);
        vector_copy3(&y, (const Vector *)&matrix->m[MATRIX_ROW_Y]);
        vector_normalize(&y, &y);
        float cosine = vector_dot_inline(&up, &y);
        vector_cross_inline(&y, &up, &y);
        matrix_push_base();
        float angle = acos_clamped(cosine);
        matrix_rotate_axis_in(&matrix_current, &y.x, sin(angle), cos(angle));
        matrix_current_transform_direction_in_place(&z.x);
        matrix_pop(1);
        matrix_push(matrix);
        matrix_invert_rigid();
        matrix_current_transform_direction_in_place(&z.x);
        matrix_pop(1);
        heading = (int)(atan2(z.x, z.z) * RADIANS_TO_ANGLE);
        break;
    }
    }
    return heading & (ANGLE_TURN - 1);
}

int current_stand_in_heading(const Matrix *matrix)
{
    int heading = 0;
    if (current_state->stand_in.stick_bands != STICK_REST ||
        current_stand_in_has_gesture(GESTURE_PUSH)) {
        Vector stick;
        matrix_push(matrix);
        matrix_invert_rigid();
        matrix_transform_direction(&matrix_current, &stick.x,
                                   &current_state->stand_in.stick.x);
        matrix_pop(1);
        heading = (int)(atan2(stick.x, stick.z) * RADIANS_TO_ANGLE);
    }
    return heading & (ANGLE_TURN - 1);
}

void current_stick_direction(Vector *way)
{
    CharacterState *state = current_state;
    // @hack redundant: every path below writes way again
    if (!state->input_on) {
        vector_copy3(way,
                     (const Vector *)&state->heading_space.m[MATRIX_ROW_Z]);
    }
    if (state->pad < PAD_PORTS) {
        Vector stick;
        int heading;
        // @hack spelling: initialize and transform the stick separately in each
        // branch
        if (current_camera_action_held(state->pad)) {
            Matrix view;
            Vector behind;
            vector_set(&stick, 0.0F, 0.0F, 1.0F, 0.0F);
            matrix_inverse_rigid(&view, pad_control.view);
            vector_scale(&behind, (Vector *)&view.m[MATRIX_ROW_Z], -1.0F);
            matrix_rotate_y_to_direction(&view, &state->body_space, &behind);
            heading = current_stick_heading(&view, state->view_mode);
            matrix_push(&view);
            matrix_rotate_y(heading);
            matrix_current_transform_direction_in_place(&stick.x);
            matrix_pop(1);
            vector_normalize(way, &stick);
        } else {
            vector_set(&stick, 0.0F, 0.0F, 1.0F, 0.0F);
            heading =
                current_stick_heading(&state->heading_space, state->view_mode);
            matrix_push(&state->heading_space);
            matrix_rotate_y(heading);
            matrix_current_transform_direction_in_place(&stick.x);
            matrix_pop(1);
            vector_normalize(way, &stick);
        }
        return;
    }
    if (state->stand_in.stick_bands == STICK_REST &&
        !current_stand_in_has_gesture(GESTURE_PUSH)) {
        vector_copy3(way,
                     (const Vector *)&state->heading_space.m[MATRIX_ROW_Z]);
    } else {
        vector_copy3(way, &state->stand_in.stick);
    }
}

int current_direction_heading(void)
{
    Vector axis;
    float radians;
    Matrix turned;
    Vector direction;
    CharacterState *state = current_state;
    axis_rotation_to_direction(&axis, &radians,
                               &state->decision.snapshot.heading_up, AXIS_Y,
                               &state->heading_space, 0);
    matrix_rotate_axis_radians_to(&turned, &state->heading_space, &axis,
                                  radians);
    direction.x = current_state->direction.x;
    direction.y = current_state->direction.y;
    direction.z = current_state->direction.z;
    matrix_push(&turned);
    matrix_invert_rigid();
    matrix_transform_direction(&matrix_current, &direction.x, &direction.x);
    matrix_pop(1);
    return (int)(atan2(direction.x, direction.z) * RADIANS_TO_ANGLE) &
           (ANGLE_TURN - 1);
}

int current_smoothed_travel_heading(void)
{
    CharacterState *state = current_state;
    Vector travel;
    vector_copy3(&travel, &state->smoothed_travel);
    point_transform(&travel.x, &travel.x, &state->heading_space_inverse);
    return (int)(atan2(travel.x, travel.z) * RADIANS_TO_ANGLE) &
           (ANGLE_TURN - 1);
}

int current_upright_headings(int *other)
{
    Vector axis;
    float radians;
    Matrix turned;
    Vector way;
    Vector across;
    CharacterState *state = current_state;
    axis_rotation_to_direction(&axis, &radians, &world_up, AXIS_Y,
                               &state->body_space, 0);
    matrix_rotate_axis_radians_to(&turned, &state->body_space, &axis, radians);
    matrix_push(&turned);
    matrix_invert_rigid();
    matrix_transform_direction(&matrix_current, &way.x,
                               &state->decision.last_travel.x);
    matrix_transform_direction(&matrix_current, &across.x,
                               &state->decision.last_across.x);
    matrix_pop(1);
    int heading = (int)(atan2(way.x, way.z) * RADIANS_TO_ANGLE);
    if (other) {
        vector_cross_inline(&across, &across, &world_up);
        *other = (int)(atan2(across.x, across.z) * RADIANS_TO_ANGLE);
    }
    return heading & (ANGLE_TURN - 1);
}

void current_heading_set(int heading)
{
    CharacterState *state = current_state;
    Vector direction = {0.0F, 0.0F, 1.0F, 0.0F};
    heading &= ANGLE_TURN - 1;
    state->heading = heading;
    matrix_push(&state->heading_space);
    matrix_rotate_y(heading);
    matrix_transform_direction(&matrix_current, &direction.x, &direction.x);
    matrix_pop(1);
    vector_normalize(&current_unit->direction, &direction);
    vector_copy3(&state->direction, &current_unit->direction);
}

void current_direction_set(const Vector *direction)
{
    Vector turned;
    vector_normalize(&current_unit->direction, direction);
    vector_copy3(&current_state->direction, &current_unit->direction);
    point_transform_inline(&turned.x, &direction->x,
                           &current_state->heading_space_inverse);
    current_state->heading =
        (int)(atan2(turned.x, turned.z) * RADIANS_TO_ANGLE);
}

void current_direction_set_flat(const Vector *direction)
{
    Vector flat;
    Vector turned;
    CharacterState *state = current_state;
    vector_scale_along(&flat, direction,
                       (const Vector *)&state->body_space.m[MATRIX_ROW_Y],
                       0.0F);
    vector_normalize(&current_unit->direction, &flat);
    vector_copy3(&state->direction, &current_unit->direction);
    point_transform_inline(&turned.x, &flat.x, &state->heading_space_inverse);
    state->heading = (int)(atan2(turned.x, turned.z) * RADIANS_TO_ANGLE);
}

#define SURFACE_HEADING_DIVISOR 16.0F

int current_surface_stick_heading(void)
{
    CharacterState *state = current_state;
    if (!state->input_on) {
        return 0;
    }
    int heading = (short)state->stick.heading;
    if (state->surroundings.tilt > ANGLE_TURN / 3) {
        heading = 0;
    } else if (state->surroundings.tilt > ANGLE_TURN / 6) {
        int turned;
        if (state->surroundings.ground_probed &&
            (state->pad >= PAD_PORTS ||
             play_pads[state->pad].stick_length >= PAD_STICK_PUSHED)) {
            int rise = (short)state->surroundings.heading;
            // @bug arithmetic: apart doesn't wrap. a stick at 0x7f00 and
            // a rise at -0x7f00 differ by 0x200, but apart is 0xfe00.
            // this sends the character downhill instead of uphill
            int apart = heading - rise;
            int step;
            if (apart < -ANGLE_HALF_TURN) {
                step = -ANGLE_HALF_TURN;
            } else if (apart < -ANGLE_TURN / 8) {
                step = -ANGLE_TURN / 4;
            } else if (apart <= ANGLE_TURN / 8) {
                step = 0;
            } else if (apart <= ANGLE_HALF_TURN) {
                step = ANGLE_TURN / 4;
            } else {
                step = ANGLE_HALF_TURN;
            }
            turned = rise + step;
        } else {
            turned = state->surroundings.heading + ANGLE_HALF_TURN;
        }
        heading = (short)turned;
    }
    // @hack redundant: multiplying by zero cancels the contribution from
    // the ground normal and uphill heading
    float c = cos(angle_radians(state->surroundings.heading)) + 1.0F;
    return (int)(heading / (((1.0F - state->decision.ground_normal.y) *
                                 (c * c - 1.0F) * 0.0F +
                             1.0F) *
                            SURFACE_HEADING_DIVISOR)) &
           (ANGLE_TURN - 1);
}

int current_upright_heading_held(void)
{
    int other;
    int heading = current_upright_headings(&other);
    heading = heading_held_toward(current_state->surroundings.heading, heading,
                                  current_state->surroundings.heading_limit);
    return heading_held_toward(current_state->surroundings.heading, other,
                               heading) &
           (ANGLE_TURN - 1);
}

int current_hold_way_heading(void)
{
    CharacterState *state = current_state;
    Vector way;
    vector_copy3(&way, &state->hold_target.way);
    point_transform(&way.x, &way.x, &state->heading_space_inverse);
    return ((int)(atan2(way.x, way.z) * RADIANS_TO_ANGLE) - ANGLE_TURN / 4) &
           (ANGLE_TURN - 1);
}

int current_ledge_heading(void)
{
    CharacterState *state = current_state;
    return (int)(atan2(state->ledges[1].point.x, state->ledges[1].point.z) *
                 RADIANS_TO_ANGLE) &
           (ANGLE_TURN - 1);
}

int current_brink_heading(void)
{
    CharacterState *state = current_state;
    return (int)(atan2(state->brinks[1].point.x, state->brinks[1].point.z) *
                 RADIANS_TO_ANGLE) &
           (ANGLE_TURN - 1);
}

int current_away_direction_heading(void)
{
    CharacterState *state = current_state;
    Vector way;
    vector_copy3(&way, &state->away_direction);
    point_transform(&way.x, &way.x, &state->heading_space_inverse);
    return ((int)(atan2(way.x, way.z) * RADIANS_TO_ANGLE) - ANGLE_HALF_TURN) &
           (ANGLE_TURN - 1);
}

int current_aim_heading(void)
{
    CharacterState *state = current_state;
    if (state->aim.state == AIM_NONE) {
        return 0;
    }
    Vector toward;
    vector_subtract(&toward, &state->aim.point, &current_unit->positions[0]);
    point_transform(&toward.x, &toward.x, &state->heading_space_inverse);
    return (int)(atan2(toward.x, toward.z) * RADIANS_TO_ANGLE) &
           (ANGLE_TURN - 1);
}

int current_kotei_heading(void)
{
    unsigned short index = unit_index_of_kind_inline(CHAR_KOTEI);
    if (index >= UNITS) {
        return 0;
    }
    Unit *current = current_unit;
    float *position = units[index].position;
    Vector toward;
    toward.x = position[0] - current->position[0];
    toward.y = position[1] - current->position[1];
    toward.z = position[2] - current->position[2];
    point_transform(&toward.x, &toward.x,
                    &current_state->heading_space_inverse);
    return (int)(atan2(toward.x, toward.z) * RADIANS_TO_ANGLE) &
           (ANGLE_TURN - 1);
}
