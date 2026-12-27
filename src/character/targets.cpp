#include <math.h>
#include "character/actions.h"
#include "character/current.h"
#include "character/info.h"
#include "character/state.h"
#include "character/targets.h"
#include "character/touch.h"
#include "contact/contact.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "object/object.h"
#include "object/state.h"
#include "unit/kinds.h"
#include "unit/lookup.h"
#include "unit/unit.h"

// @hack link: calling object_rules_answer directly changes its code and its
// callers in object/link.cpp
static inline int object_counts_nearest_ahead(Unit *unit)
{
    ObjectRulesHead *rules = object_states[unit->record].rules;
    int counts = 0;
    if (rules) {
        object_rules_answer(RULE_NEAREST_AHEAD, &counts, rules, unit);
    }
    return counts;
}

#define HALF_TURNS_PER_RADIAN (1.0F / HALF_TURN_RADIANS)

// for CHAR_KASEK and CHAR_KAS_F, aim at the closer of two parts. both use the
// same first part
#define KASEK_FIRST_PART 14
#define KASEK_SECOND_PART 23
#define KAS_F_SECOND_PART 22

int current_target_ahead(float *way, int heading, float range, int spread)
{
    int found = 0;
    // @hack redundant: least set before any candidate is found
    float least = 0.0F;
    matrix_push(&current_state->heading_space);
    matrix_rotate_y(heading);
    matrix_invert_rigid();
    Matrix to_ahead;
    matrix_current_get(&to_ahead);
    matrix_pop(1);
    Unit *self = current_unit;
    Vector chosen;
    for (int i = 0; i < UNITS; i++) {
        if (current_index == i) {
            continue;
        }
        // @hack redundant: character_in_range_signed repeats the range check
        // from the loop. character_at avoids the second check
        Unit *unit = character_in_range_signed(i);
        if (!unit) {
            continue;
        }
        CharacterInfo *info = &character_infos[unit->record];
        CharacterState *state = &character_states[unit->record];
        if (state->defeat || state->action == ACTION_INACTIVE ||
            info->side == SIDE_NEUTRAL || current_info->side == info->side) {
            continue;
        }
        Vector to;
        float distance;
        // @hack spelling: repeat the distance comparison for each kind instead
        // of selecting only the second part
        if (unit->kind == CHAR_KASEK) {
            Vector to_first;
            floats3_subtract(&to_first.x, &unit->points[KASEK_FIRST_PART].x,
                             self->position);
            Vector to_second;
            floats3_subtract(&to_second.x, &unit->points[KASEK_SECOND_PART].x,
                             self->position);
            float first = vector_length(&to_first);
            float second = vector_length(&to_second);
            if (second >= first) {
                vector_copy3(&to, &to_first);
                distance = first;
            } else {
                vector_copy3(&to, &to_second);
                distance = second;
            }
        } else if (unit->kind == CHAR_KAS_F) {
            Vector to_first;
            floats3_subtract(&to_first.x, &unit->points[KASEK_FIRST_PART].x,
                             self->position);
            Vector to_second;
            floats3_subtract(&to_second.x, &unit->points[KAS_F_SECOND_PART].x,
                             self->position);
            float first = vector_length(&to_first);
            float second = vector_length(&to_second);
            if (second >= first) {
                vector_copy3(&to, &to_first);
                distance = first;
            } else {
                vector_copy3(&to, &to_second);
                distance = second;
            }
        } else {
            floats3_subtract(&to.x, unit->position, self->position);
            distance = vector_length(&to);
        }
        if (distance > range) {
            continue;
        }
        vector_normalize(&to, &to);
        Vector seen;
        point_transform(&seen.x, &to.x, &to_ahead);
        vector_normalize(&seen, &seen);
        // @hack type: cast the scaled atan2 result to short before storing it
        // in int turn
        int turn = (short)(atan2(seen.x, seen.z) * RADIANS_TO_ANGLE);
        if (spread < ABS(turn)) {
            continue;
        }
        float bend = acos_clamped(seen.z) * distance * HALF_TURNS_PER_RADIAN;
        // @hack redundant: ABS of a nonnegative bend
        float cost = ABS(bend) + distance;
        if (!found || cost < least) {
            least = cost;
            vector_copy3(&chosen, &to);
            found = 1;
        }
    }
    if (found) {
        floats3_copy(way, &chosen.x);
    }
    return found;
}

int current_paired_with(unsigned short index)
{
    int found = 0;
    for (int i = 0; i < CONTACT_PAIRS; i++) {
        ContactPair *pair = &current_unit->contacts[0].pairs[i];
        if (pair->used && index == pair->other) {
            found = 1;
            break;
        }
    }
    return found;
}

int current_nearest_object_ahead(float *offset, int heading, float range,
                                 int spread)
{
    Vector to;
    Vector nearest;
    float nearest_distance;
    int found = 0;
    matrix_push(&current_state->heading_space);
    matrix_rotate_y(heading);
    matrix_invert_rigid();
    Matrix to_ahead;
    matrix_current_get(&to_ahead);
    matrix_pop(1);
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit->family == UNIT_OBJECT && object_counts_nearest_ahead(unit)) {
            floats3_subtract(&to.x, unit->position, current_unit->position);
            float distance = sqrt(to.z * to.z + to.x * to.x);
            if (distance <= range) {
                if (!found || distance < nearest_distance) {
                    point_transform_inline(&to.x, &to.x, &to_ahead);
                    // @hack type: cast the scaled atan2 result to short before
                    // storing it in int turn
                    int turn = (short)(atan2(to.x, to.z) * RADIANS_TO_ANGLE);
                    if (spread >= ABS(turn)) {
                        vector_copy3(&nearest, &unit->positions[0]);
                        nearest_distance = distance;
                        found = 1;
                    }
                }
            }
        }
    }
    if (found) {
        floats3_subtract(offset, &nearest.x, current_unit->position);
    }
    return found;
}

int unit_touch_reaches_current(unsigned short index)
{
    int result = 0;
    Unit *unit = character_in_range(index);
    if (unit) {
        CharacterState *state = &character_states[unit->record];
        if (state->touch.state &&
            current_index == unit_hang_root_index(state->touch.unit)) {
            result = 1;
        }
    }
    return result;
}
