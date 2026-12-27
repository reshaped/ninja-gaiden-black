#include <math.h>
#include <stdlib.h>
#include "character/actions.h"
#include "ai/decision.h"
#include "ai/decision_codes.h"
#include "ai/group.h"
#include "ai/route.h"
#include "character/current.h"
#include "character/decision_block.h"
#include "character/info.h"
#include "character/links.h"
#include "character/move_rules.h"
#include "character/passes.h"
#include "character/snapshot.h"
#include "character/state.h"
#include "character/move.h"
#include "collision/probe.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/transform.h"
#include "math/vector.h"
#include "system/compiler.h"
#include "unit/place.h"
#include "unit/unit.h"

// how far down DECISION_CODE_GROUND looks, in world units
#define DROP_DEPTH 10.0F

Unit *decision_code_unit_direct(int code);
void decision_value_space(DecisionValue *value, Matrix *to);

static inline unsigned char group_area(int id)
{
    Group *group = group_for_id(id);
    if (!group) {
        return ROUTE_NONE;
    }
    if (group->state == GROUP_FREE) {
        return ROUTE_NONE;
    }
    return group->area;
}

// push the horizontal rotation from +z to direction
// @hack spelling: force inlining instead of using static inline
static __forceinline void heading_push(const Vector *direction)
{
    // @hack type: widen x and z to double instead of passing floats
    float angle = (float)atan2((double)direction->x, (double)direction->z);
    matrix_push_base();
    matrix_rotate_y_radians(angle);
}

// @hack spelling: disable optimization here to retain a separate copy of
// floats3_copy
#pragma optimize("", off)
int decision_code_point(float *to, int code)
{
    int found = 0;
    // @hack spelling: test for the target twice instead of once outside both
    // branches. return found instead of 1
    if (current_state->struck_ahead) {
        if ((code & DECISION_CODE_THING) == DECISION_CODE_TARGET) {
            floats3_copy(to, &current_state->struck_from.x);
            found = 1;
            return found;
        }
    } else if (held_point.on) {
        if ((code & DECISION_CODE_THING) == DECISION_CODE_TARGET) {
            floats3_copy(to, &held_point.point.x);
            found = 1;
            return found;
        }
    }
    Unit *unit = decision_code_unit_direct(code);
    Vector point;
    if (unit) {
        switch (code & DECISION_CODE_POINT) {
        case DECISION_CODE_GROUND:
            if (unit->move_class == MOVE_CLASS_GROUND ||
                unit->move_class == MOVE_CLASS_KEPT_ON_REST) {
                CharacterState *state = &character_states[unit->record];
                if (!ACTION_COLUMN_ALONG_HEADING_UP(state->action)) {
                    if (state->surroundings.found) {
                        floats3_copy(&point.x,
                                     &state->surroundings.rest_point.x);
                    } else {
                        unit_offset_point(&point.x, unit);
                    }
                    // the rest point already accounts for the ground
                    code &= ~DECISION_CODE_POINT;
                } else {
                    floats3_copy(&point.x, &unit->points[0].x);
                }
            } else {
                floats3_copy(&point.x, &unit->points[0].x);
            }
            break;
        case DECISION_CODE_PART_0:
            floats3_copy(&point.x, &unit->points[0].x);
            break;
        case DECISION_CODE_ALOFT:
            unit_class_point(&point.x, unit, 0, MOVE_CLASS_ALOFT);
            break;
        default:
            floats3_copy(&point.x, unit->position);
            break;
        }
        found = 1;
    }
    if (!found) {
        switch (code & DECISION_CODE_THING) {
        case DECISION_CODE_ROUTE_POINT:
            floats3_copy(&point.x, &decision_block_current->route_point.x);
            found = 1;
            break;
        case DECISION_CODE_START_POINT:
            floats3_copy(&point.x, &current_state->decision.start_point.x);
            found = 1;
            break;
        case DECISION_CODE_AREA_POINT:
            floats3_copy(&point.x, &decision_block_current->area_point.x);
            found = 1;
            break;
        }
    }
    if (!found) {
        DecisionValue *value = decision_code_value(code);
        if (value) {
            decision_value_point(&point.x, value);
            found = 1;
        }
    }
    if (found) {
        if ((code & DECISION_CODE_POINT) == DECISION_CODE_GROUND) {
            Vector below;
            Vector ground;
            floats3_copy(&below.x, &point.x);
            below.y -= DROP_DEPTH;
            int met = probe_segment(current_unit, &point.x, &below.x, &ground,
                                    0, 0, 0);
            if (met) {
                floats3_copy(to, &ground.x);
            } else {
                floats3_copy(to, &below.x);
            }
        } else {
            floats3_copy(to, &point.x);
        }
    } else {
        // @hack spelling: use floats4_set instead of floats4_clear to keep a
        // separate copy of floats4_set
        floats4_set(to, 0.0F, 0.0F, 0.0F, 0.0F);
    }
    return found;
}
#pragma optimize("", on)

// transform the offset as a point into world space. return 1 and write four
// floats, or return 0 without writing for DECISION_OFFSET_NONE
int decision_value_offset(DecisionValue *value, float *to)
{
    int result = 0;
    if (value->offset_mode != DECISION_OFFSET_NONE) {
        __declspec(align(16)) Matrix space;
        decision_value_space(value, &space);
        matrix_transform_point(&space, to, value->offset);
        result = 1;
    }
    return result;
}

void decision_value_point(float *to, DecisionValue *value)
{
    Vector base;
    if (value->code == DECISION_CODE_KEPT) {
        floats3_copy(&base.x, value->point);
    } else {
        decision_code_point(&base.x, value->code);
    }
    Vector offset;
    if (decision_value_offset(value, &offset.x)) {
        vector_add(&base, &base, &offset);
    }
    floats3_copy(to, &base.x);
}

void decision_code_measure(int code)
{
    Vector local;
    if (!decision_code_point(&local.x, code)) {
        decision_measure_clear(code);
        return;
    }
    Vector point;
    vector_copy3(&point, &local);
    floats3_subtract(&local.x, &local.x, current_unit->position);
    point_transform_inline(&local.x, &local.x,
                           &current_state->heading_space_inverse);
    DecisionMeasure *measure = &decision_measures[code & DECISION_CODE_THING];
    // @hack spelling: parenthesize the square of x instead of using length_xz
    float distance = sqrt((local.x * local.x) + local.z * local.z);
    measure->tilt = (short)(atan2(local.y, distance) * RADIANS_TO_ANGLE);
    // at pi, the cast through int wraps 0x8000 to -0x8000
    measure->turn = (short)(int)(atan2(local.x, local.z) * RADIANS_TO_ANGLE);
    measure->distance = distance;
    floats3_copy(measure->point, &point.x);
    floats3_copy(measure->local, &local.x);
}

int decision_random_between(int a, int b)
{
    int low, range;
    if (a <= b) {
        low = a;
        range = b - a;
    } else {
        low = b;
        range = a - b;
    }
    if (range != 0) {
        low += rand() * range / (RAND_MAX + 1);
    }
    return low;
}

Unit *decision_code_unit(int code)
{
    Unit *unit = decision_code_unit_direct(code);
    if (!unit) {
        DecisionValue *value = decision_code_value(code);
        if (value) {
            unit = decision_code_unit(value->code);
        }
    }
    return unit;
}

// ignore codes that need a lookup through a DecisionValue
Unit *decision_code_unit_direct(int code)
{
    Unit *result = 0;
    switch (code & DECISION_CODE_THING) {
    case DECISION_CODE_TARGET: {
        // @hack redundant: expand
        // character_in_range(decision_block_current->target) and add a barrier
        unsigned short index = decision_block_current->target;
        if (index < UNITS) {
            result = character_at(index);
        } else {
            _WriteBarrier();
            result = 0;
        }
        break;
    }
    case DECISION_CODE_SELF:
        result = current_unit;
        break;
    case DECISION_CODE_OTHER:
        result = character_in_range(decision_block_current->other);
        break;
    }
    return result;
}

DecisionValue *decision_code_value(int code)
{
    DecisionValue *result = 0;
    code &= DECISION_CODE_THING;
    if (code >= DECISION_VALUE_FIRST && code < DECISION_CODE_NONE) {
        result = &decision_block_current->values[code - DECISION_VALUE_FIRST];
    }
    return result;
}

void decision_value_reset(unsigned char code, unsigned char stand_on)
{
    DecisionValue *value = decision_code_value(code);
    if (!value) {
        return;
    }
    decision_value_stand_on(value, stand_on);
}

void decision_value_set_move(unsigned char code, unsigned char space,
                             unsigned char direction, float amount)
{
    DecisionValue *value = decision_code_value(code);
    if (!value) {
        return;
    }
    Vector offset;
    vector_set_xyz(&offset, 0.0F, 0.0F, 0.0F);
    switch (direction) {
    case DECISION_DIRECTION_Z:
        offset.z = amount;
        break;
    case DECISION_DIRECTION_BACK_Z:
        offset.z = -amount;
        break;
    case DECISION_DIRECTION_X:
        offset.x = amount;
        break;
    case DECISION_DIRECTION_BACK_X:
        offset.x = -amount;
        break;
    case DECISION_DIRECTION_Y:
        offset.y = amount;
        break;
    case DECISION_DIRECTION_BACK_Y:
        offset.y = -amount;
        break;
    case DECISION_DIRECTION_RANDOM: {
        float radians = angle_radians(random_below(ANGLE_TURN));
        offset.x = sin(radians) * amount;
        offset.z = cos(radians) * amount;
        break;
    }
    default:
        direction = DECISION_OFFSET_NONE;
        break;
    }
    value->space = space;
    value->offset_mode = direction;
    floats3_copy(value->offset, &offset.x);
}

void decision_direction_axis(int *axis, int *back, int direction)
{
    int along = AXIS_X;
    int backward = 0;
    switch (direction) {
    case DECISION_DIRECTION_Z:
        along = AXIS_Z;
        break;
    case DECISION_DIRECTION_BACK_Z:
        along = AXIS_Z;
        backward = 1;
        break;
    // @hack redundant: along already holds AXIS_X
    case DECISION_DIRECTION_X:
        along = AXIS_X;
        break;
    case DECISION_DIRECTION_BACK_X:
        along = AXIS_X;
        backward = 1;
        break;
    case DECISION_DIRECTION_Y:
        along = AXIS_Y;
        break;
    case DECISION_DIRECTION_BACK_Y:
        along = AXIS_Y;
        backward = 1;
        break;
    }
    *axis = along;
    *back = backward;
}

void decision_value_set_offset(unsigned char code, unsigned char space,
                               const float *offset)
{
    DecisionValue *value = decision_code_value(code);
    if (!value) {
        return;
    }
    value->space = space;
    value->offset_mode = DECISION_OFFSET_POINT;
    floats3_copy(value->offset, offset);
}

void decision_value_keep_point(unsigned char code)
{
    DecisionValue *value = decision_code_value(code);
    if (!value) {
        return;
    }
    Vector point;
    decision_value_point(&point.x, value);
    decision_value_stand_on(value, DECISION_CODE_KEPT);
    floats3_copy(value->point, &point.x);
}

unsigned char decision_code_area(unsigned char code)
{
    unsigned char area = ROUTE_NONE;
    if (code == DECISION_CODE_TARGET) {
        if (current_state->struck_ahead) {
            area = group_area_at(current_info->group,
                                 &current_state->struck_from.x);
        } else if (held_point.on) {
            area = group_area_at(current_info->group, &held_point.point.x);
        } else {
            area = group_area(current_info->group);
        }
    } else if (code == DECISION_CODE_SELF) {
        area = decision_block_current->area;
    } else {
        Vector point;
        if (decision_code_point(&point.x, code)) {
            area = group_area_at(current_info->group, &point.x);
        }
    }
    return area;
}

// write the matrix for the offset's coordinate space. to must be 16-byte
// aligned
void decision_value_space(DecisionValue *value, Matrix *to)
{
    int code = DECISION_CODE_NONE;
    Vector point;
    Unit *carrier;
    Unit *unit;
    switch (value->space) {
    case DECISION_SPACE_HEADING:
        if (value->code == DECISION_CODE_KEPT) {
            floats3_copy(&point.x, value->point);
        } else if (!decision_code_point(&point.x, value->code)) {
            break;
        }
        floats3_subtract(&point.x, &point.x, current_unit->position);
        heading_push(&point);
        matrix_current_get(to);
        matrix_pop(1);
        // @hack redundant: unnecessary barrier before returning
        _WriteBarrier();
        return;
    case DECISION_SPACE_TARGET_HEADING:
        // @bug uninitialized: struck_ahead and held_point.on both skip
        // initialization of point, leaving the heading undefined
        if (current_state->struck_ahead) {
            floats3_subtract(&point.x, &point.x, &current_state->struck_from.x);
            heading_push(&point);
            matrix_current_get(to);
            matrix_pop(1);
            return;
        }
        if (held_point.on) {
            floats3_subtract(&point.x, &point.x, &held_point.point.x);
            heading_push(&point);
            matrix_current_get(to);
            matrix_pop(1);
            // @hack redundant: unnecessary barrier before returning
            _ReadWriteBarrier();
            return;
        }
        if (!decision_code_point(&point.x, DECISION_CODE_TARGET)) {
            break;
        }
        floats3_subtract(&point.x, &point.x, current_unit->position);
        heading_push(&point);
        matrix_current_get(to);
        matrix_pop(1);
        // @hack spelling: jump to the end instead of returning
        goto done;
    case DECISION_SPACE_TARGET:
        code = DECISION_CODE_TARGET;
        if (current_state->struck_ahead) {
            matrix_copy(to, &current_state->struck_from_matrix);
            return;
        }
        break;
    case DECISION_SPACE_SELF:
        code = DECISION_CODE_SELF;
        break;
    case DECISION_SPACE_OTHER:
        code = DECISION_CODE_OTHER;
        break;
    case DECISION_SPACE_HUNG_FROM:
        if (!current_hung_from(&carrier, KIND_ANY)) {
            break;
        }
        // @hack spelling: jump into the next case instead of combining the
        // cases
        goto on_carrier;
    case DECISION_SPACE_RELEASED_FROM:
        if (!current_released_from(&carrier, KIND_ANY)) {
            break;
        }
    on_carrier: {
        matrix_push(
            &character_states[carrier->record].decision.snapshot.unit_matrix);
        unsigned char part = current_unit->carrier_part;
        if (part < UNIT_PARTS) {
            matrix_multiply(&carrier->matrices[UNIT_OWN_MATRICES + part]);
        }
        matrix_current_get(to);
        matrix_pop(1);
        return;
    }
    }
    // @hack link: inline_depth(0) keeps the linker from placing
    // decision_code_unit's body here
#pragma inline_depth(0)
    unit = decision_code_unit(code);
#pragma inline_depth()
    if (unit) {
        matrix_copy(to, &unit->matrices[0]);
        return;
    }
    matrix_base_get(to);
done:
    return;
}
