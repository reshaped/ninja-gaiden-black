#include <math.h>
#include "ai/aim.h"
#include "ai/decision.h"
#include "ai/group.h"
#include "ai/members.h"
#include "character/decision_block.h"
#include "character/info.h"
#include "character/state.h"
#include "math/angle.h"
#include "math/divisor.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "unit/lookup.h"
#include "unit/unit.h"

#define TABLE_LENGTH 32

int unread_479fe0;
int unread_479ff4;
int unread_479ff8;
int unread_47a098[TABLE_LENGTH];
int unread_47a118;
int unread_47a450[TABLE_LENGTH];
int unread_47a550;
int unread_47a554;

void group_members_remove(int id)
{
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = character_in_range_signed(i);
        if (unit) {
            CharacterInfo *info = &character_infos[unit->record];
            if (id == info->group) {
                info->group = GROUP_NO_ID;
            }
        }
    }
}

int group_member_count_all(int id)
{
    int count = 0;
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = character_in_range_signed(i);
        if (unit) {
            CharacterInfo *info = &character_infos[unit->record];
            if (id == info->group) {
                count++;
            }
        }
    }
    return count;
}

int group_members_find(unsigned short *indices, Vector *positions, int id,
                       int limit, int defeated)
{
    int count = 0;
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = character_in_range_signed(i);
        if (unit) {
            CharacterInfo *info = &character_infos[unit->record];
            if (id == info->group) {
                if (!defeated) {
                    if (info->health_total == 0) {
                        continue;
                    }
                } else {
                    if (info->health_total != 0) {
                        continue;
                    }
                }
                if (indices) {
                    *indices++ = i;
                }
                if (positions) {
                    floats3_copy(&positions->x, unit->position);
                    positions++;
                }
                count++;
                // @hack spelling: count down limit instead of comparing count
                // to limit
                if (limit > 0) {
                    limit--;
                    if (limit == 0) {
                        break;
                    }
                }
            }
        }
    }
    return count;
}

unsigned short group_member_nth(int id, int n)
{
    unsigned short found = UNITS;
    for (int i = 0; i < UNITS && n >= 0; i++) {
        Unit *unit = character_in_range_signed(i);
        if (unit) {
            CharacterInfo *info = &character_infos[unit->record];
            if (id == info->group && info->health_total != 0) {
                found = i;
                n--;
            }
        }
    }
    if (n >= 0) {
        found = UNITS;
    }
    return found;
}

int group_any_raised(int id)
{
    int result = 0;
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = character_in_range_signed(i);
        if (unit && id == character_infos[unit->record].group &&
            character_states[unit->record].decision.raised) {
            result = 1;
            break;
        }
    }
    return result;
}

int aim_pattern_point(float *to, unsigned short index, unsigned char n)
{
    int spread_place = n;
    int lift_place = n;
    Unit *unit = unit_hang_root(index);
    if (!unit) {
        return 0;
    }
    // @bug logic: an object or item at the root borrows the aim of the
    // character with the same record number
    CharacterState *state = &character_states[unit->record];
    if (state->aim.state != AIM_NONE && state->aim.state != AIM_TOUCH) {
        if (state->aim.period != 0 && state->aim.period <= n) {
            spread_place = 0;
            lift_place = 0;
        }
        if (state->aim.period >= 2) {
            if (state->aim.spread_step) {
                int multiple = least_common_multiple(state->aim.spread_step,
                                                     state->aim.period);
                int product = state->aim.spread_step * spread_place;
                spread_place = product % state->aim.period;
                // @hack redundant: neither spread_step nor period is zero, so
                // their least common multiple can't be zero
                if (multiple) {
                    spread_place += product / multiple;
                }
            }
            if (state->aim.spread_shift) {
                spread_place = (state->aim.spread_shift + spread_place) %
                               state->aim.period;
            }
            if (state->aim.lift_shift) {
                lift_place =
                    (state->aim.period - state->aim.lift_shift + lift_place) %
                    state->aim.period;
            }
            if (state->aim.lift_stride) {
                int quotient = lift_place / state->aim.lift_stride;
                int remainder = lift_place % state->aim.lift_stride;
                lift_place =
                    (state->aim.period / state->aim.lift_stride * remainder +
                     quotient) %
                    state->aim.period;
            }
        }
        Vector offset;
        floats3_subtract(&offset.x, &state->aim.point.x, unit->position);
        float reach = state->aim.reach;
        float turn = (short)state->aim.turn * ANGLE_TO_RADIANS;
        float tilt = (short)state->aim.tilt * ANGLE_TO_RADIANS;
        if (state->aim.period >= 2) {
            float last = state->aim.period - 1;
            float scale = (last - spread_place * 2.0F) / last;
            reach = scale * reach;
            turn = scale * turn;
            tilt = scale * tilt;
        }
        if (0.0F != reach) {
            float length = vector_length(&offset);
            vector_scale(&offset, &offset, (reach + length) / length);
        }
        if (0.0F != turn || 0.0F != tilt) {
            // @hack type: pass x and z as doubles instead of floats
            float heading = (float)atan2((double)offset.x, (double)offset.z);
            // @hack spelling: sum the squares in two statements instead of one
            float level = offset.x * offset.x;
            level += offset.z * offset.z;
            // @hack type: pass y and the horizontal distance to atan2 as
            // doubles instead of floats
            float rise = (float)atan2((double)offset.y, (double)sqrt(level));
            // @hack spelling: negate rise separately instead of negating the
            // result of atan2
            rise = -rise;
            float length = vector_length(&offset);
            Vector ahead;
            vector_set(&ahead, 0.0F, 0.0F, length, 1.0F);
            matrix_push_base();
            matrix_rotate_y_radians(heading);
            matrix_rotate_y_radians(-turn);
            matrix_rotate_x_radians(rise);
            matrix_rotate_x_radians(-tilt);
            matrix_current_transform_direction(&offset.x, &ahead.x);
            matrix_pop(1);
        }
        if (state->aim.lift_from <= lift_place && 0.0F != state->aim.lift) {
            Vector lift;
            vector_set(&lift, 0.0F, state->aim.lift, 0.0F, 1.0F);
            matrix_push_base();
            if (state->aim.period >= 2) {
                matrix_rotate_y_radians(atan2(offset.x, offset.z));
                matrix_rotate_z_radians(spread_place * TURN_RADIANS /
                                        state->aim.period);
            }
            matrix_current_transform_direction_in_place(&lift.x);
            matrix_pop(1);
            offset.x += lift.x;
            offset.y += lift.y;
            offset.z += lift.z;
        }
        floats3_add(to, unit->position, &offset.x);
        return 1;
    }
    return 0;
}

int aim_point_of(unsigned short index, float *out)
{
    Unit *unit = character_in_range(index);
    if (!unit) {
        return 0;
    }
    CharacterState *state = &character_states[unit->record];
    if (state->aim.state == AIM_NONE) {
        return 0;
    }
    floats3_copy(out, &state->aim.point.x);
    return 1;
}

int face_point_of(unsigned short index, float *out)
{
    Unit *unit = character_in_range(index);
    if (!unit) {
        return 0;
    }
    CharacterState *state = &character_states[unit->record];
    if (!state->face_point_set) {
        return 0;
    }
    floats3_copy(out, &state->face_point.x);
    return 1;
}

int decision_group_variable_set(unsigned short index, unsigned char value)
{
    DecisionBlock *block = decision_block_of(index);
    if (!block) {
        return 0;
    }
    block->settled = 0;
    block->variables[DECISION_VARIABLE_GROUP] = value;
    return 1;
}

int decision_formation_reset(unsigned short index, unsigned char code)
{
    DecisionBlock *block = decision_block_of(index);
    if (!block) {
        return 0;
    }
    DecisionValue *value =
        &block->values[DECISION_VALUE_FORMATION - DECISION_VALUE_FIRST];
    decision_value_stand_on(value, code);
    return 1;
}

int decision_formation_set(unsigned short index, const float *offset,
                           unsigned char space)
{
    DecisionBlock *block = decision_block_of(index);
    if (!block) {
        return 0;
    }
    DecisionValue *value =
        &block->values[DECISION_VALUE_FORMATION - DECISION_VALUE_FIRST];
    value->space = space;
    value->offset_mode = DECISION_OFFSET_POINT;
    floats3_copy(value->offset, offset);
    return 1;
}

int decision_face_reset(unsigned short index, unsigned char code)
{
    DecisionBlock *block = decision_block_of(index);
    if (!block) {
        return 0;
    }
    DecisionValue *value =
        &block->values[DECISION_VALUE_FACE - DECISION_VALUE_FIRST];
    decision_value_stand_on(value, code);
    return 1;
}

int decision_face_set(unsigned short index, const float *offset)
{
    DecisionBlock *block = decision_block_of(index);
    if (!block) {
        return 0;
    }
    DecisionValue *value =
        &block->values[DECISION_VALUE_FACE - DECISION_VALUE_FIRST];
    value->space = DECISION_SPACE_BASE;
    value->offset_mode = DECISION_OFFSET_POINT;
    floats3_copy(value->offset, offset);
    return 1;
}

int decision_level_ready_of(unsigned short index)
{
    DecisionBlock *block = decision_block_of(index);
    if (!block) {
        return 0;
    }
    return block->level_ready;
}

void members_unread_clear(void)
{
    // @hack spelling: clear the tables between the fifth and sixth ints instead
    // of grouping all six
    unread_479fe0 = 0;
    unread_47a118 = 0;
    unread_47a554 = 0;
    unread_47a550 = 0;
    unread_479ff4 = 0;
    for (int i = 0; i < TABLE_LENGTH; i++) {
        unread_47a098[i] = 0;
    }
    for (int i = 0; i < TABLE_LENGTH; i++) {
        unread_47a450[i] = 0;
    }
    unread_479ff8 = 0;
}
