#include <math.h>
#include "character/blow.h"
#include "character/file.h"
#include "character/hold.h"
#include "character/info.h"
#include "character/move.h"
#include "character/query.h"
#include "character/reaction.h"
#include "character/rule.h"
#include "character/state.h"
#include "character/strike.h"
#include "item/table.h"
#include "item/use.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/scalar.h"
#include "math/vector.h"
#include "unit/unit.h"

// strike_class_firsts marks the lower bound of each class. STRIKE_CLASSES means
// unclassified
#define STRIKE_CLASSES 7

#define REACTION_THROWS_TABLE 1 // among the player's UNIT_TABLES

// launch direction relative to the hit
struct ReactionThrow {
    int pitch; // upward
    int heading;
    float rate; // the speed
};

extern unsigned char strike_class_firsts[STRIKE_CLASSES];

static inline void matrix_push_heading(float x, float z)
{
    float heading = atan2(x, z);
    matrix_push_base();
    matrix_rotate_y_radians(heading);
}

static inline unsigned char strike_class(unsigned char kind)
{
    unsigned char result = STRIKE_CLASSES;
    if (kind >= STRIKE_KIND_NONE) {
        return result;
    }
    for (int i = STRIKE_CLASSES - 1; i >= 0; i--) {
        if (strike_class_firsts[i] <= kind) {
            result = i;
            break;
        }
    }
    return result;
}

// @hack spelling: a single test in place of character_in_range
static inline Unit *character_in_range_joined(unsigned short index)
{
    if (index < UNITS && units[index].family == UNIT_CHARACTER &&
        units[index].record < CHARACTERS) {
        return &units[index];
    }
    return 0;
}

unsigned char strike_class_firsts[STRIKE_CLASSES] = {
#include "character/blow_reaction/strike_class_firsts.inc"
};

void reaction_turn(Vector *axis, float *angle, Blow *blow, Unit *unit)
{
    Reaction *reaction = blow->reaction;
    int halve = 0;
    int away = 0;
    if (!unit || unit->family != UNIT_CHARACTER || unit->record >= CHARACTERS) {
        return;
    }
    if (reaction) {
        int taken = AXIS_X;
        switch (reaction->turn) {
        case REACTION_TURN_Z_AWAY:
            taken = AXIS_Z;
            away = 1;
            break;
        case REACTION_TURN_Z:
            taken = AXIS_Z;
            break;
        case REACTION_TURN_X_AWAY:
            away = 1;
            break;
        case REACTION_TURN_X:
            break;
        case REACTION_TURN_Z_AWAY_HALVED:
            taken = AXIS_Z;
            halve = 1;
            away = 1;
            break;
        case REACTION_TURN_Z_HALVED:
            taken = AXIS_Z;
            halve = 1;
            break;
        case REACTION_TURN_X_AWAY_HALVED:
            halve = 1;
            away = 1;
            break;
        case REACTION_TURN_X_HALVED:
            halve = 1;
            break;
        default:
            goto none;
        }
        Vector way;
        vector_scale_along(&way, &character_states[unit->record].blow.direction,
                           (const Vector *)&unit->matrices[0].m[MATRIX_ROW_Y],
                           0.0F);
        axis_rotation_to_direction(axis, angle, &way, taken, &unit->matrices[0],
                                   away);
        if (halve) {
            if (ABS(*angle) <= HALF_TURN_RADIANS / 3) {
                *angle = 0.0F;
            } else {
                *angle *= 0.5F;
            }
        }
        return;
    }
none:
    vector_set(axis, 0.0F, 0.0F, 0.0F, 0.0F);
    *angle = 0.0F;
}

int blow_level_direction(Vector *direction, Blow *blow)
{
    Vector ahead = {0.0F, 0.0F, 1.0F, 0.0F};
    Reaction *reaction = blow->reaction;
    if (!reaction) {
        return 0;
    }
    if (reaction->level >= REACTION_LEVELS) {
        return 0;
    }
    void **tables = (void **)unit_section(&units[0], UNIT_TABLES);
    if (!tables) {
        return 0;
    }
    ReactionThrow *throws = (ReactionThrow *)tables[REACTION_THROWS_TABLE];
    if (!throws) {
        return 0;
    }
    ReactionThrow *level_throw = &throws[reaction->level];
    matrix_push_heading(blow->direction.x, blow->direction.z);
    matrix_rotate_y(level_throw->heading);
    matrix_rotate_x(-level_throw->pitch);
    matrix_current_transform_direction(&direction->x, &ahead.x);
    matrix_pop(1);
    return 1;
}

float blow_level_rate(Blow *blow)
{
    Reaction *reaction = blow->reaction;
    if (!reaction) {
        return 0.0F;
    }
    if (reaction->level >= REACTION_LEVELS) {
        return 0.0F;
    }
    void **tables = (void **)unit_section(&units[0], UNIT_TABLES);
    if (!tables) {
        return 0.0F;
    }
    ReactionThrow *throws = (ReactionThrow *)tables[REACTION_THROWS_TABLE];
    if (!throws) {
        return 0.0F;
    }
    return throws[reaction->level].rate;
}

// minimum tilt of heading space from vertical
#define UPENDED_LEAST (135 * ANGLE_TURN / 360)
// accepted range for the angle from vertical to the attacker
#define ATTACKER_LEVEL_LEAST (65 * ANGLE_TURN / 360)
#define ATTACKER_LEVEL_MOST (115 * ANGLE_TURN / 360)

Reaction *unit_reaction_for_blow(Blow *marked, Unit *unit, Blow *blow)
{
    CharacterInfo *info = &character_infos[unit->record];
    CharacterState *state = &character_states[unit->record];
    Reaction *reaction = 0;
    if (unit->kind < 0xffff) {
        ReactionGroup *group =
            (ReactionGroup *)unit_section(unit, UNIT_REACTION_GROUPS);
        if (group) {
            for (; group->reactions; group++) {
                if (reaction_group_applies(blow, group, unit)) {
                    reaction = group->reactions;
                    break;
                }
            }
        }
    }
    if (!reaction) {
        return 0;
    }
    for (;; reaction++) {
        int applies = 0;
        if (unit_state_meets(unit, STATE_NOW, reaction->condition,
                             reaction->value)) {
            applies = 1;
        }
        switch (reaction->condition & UNIT_TEST_MASK) {
        case UNIT_TEST_STEPS_REACHED:
            if (reaction->test_a > state->move_steps) {
                continue;
            }
            break;
        case UNIT_TEST_STEPS:
            if (reaction->test_a != state->move_steps) {
                continue;
            }
            break;
        case UNIT_TEST_ARGUMENT: {
            Unit *owner = character_in_range(blow->owner);
            int kind = unit_taken_kind(owner);
            if (reaction->test_a != kind) {
                continue;
            }
            break;
        }
        case UNIT_TEST_ARGUMENT_BETWEEN:
            if ((reaction->test_a & 0xff) > blow->part ||
                (reaction->test_a >> 8) < blow->part) {
                continue;
            }
            break;
        case UNIT_TEST_ITEM_CLASS: {
            Unit *hitter = &units[blow->hitter];
            if (hitter->family != UNIT_ITEM ||
                reaction->test_a != item_class_id(hitter->kind)) {
                continue;
            }
            break;
        }
        case UNIT_TEST_ITEM_COMPONENT: {
            Unit *hitter = &units[blow->hitter];
            if (hitter->family == UNIT_ITEM &&
                reaction->test_a == item_component(hitter->kind)) {
                break;
            }
            continue;
        }
        case UNIT_TEST_OTHER_MOVE: {
            Unit *owner = character_in_range_joined(blow->owner);
            int kind = unit_taken_kind(owner);
            // @bug memory: a missing owner gives kind 0xffff. if test_a also
            // equals 0xffff, the move lookup dereferences null
            if (reaction->test_a != kind || reaction->test_b != owner->move) {
                continue;
            }
            break;
        }
        case UNIT_TEST_OTHER_MOVE_LISTED: {
            Unit *owner = character_in_range_joined(blow->owner);
            int kind = unit_taken_kind(owner);
            // @bug memory: test_a == 0xffff lets a missing owner pass the kind
            // check. the move lookup then dereferences null
            if (reaction->test_a != kind ||
                !unit_move_listed(owner, owner->move, reaction->test_b)) {
                continue;
            }
            break;
        }
        }
        if (!applies) {
            continue;
        }
        switch (reaction->strike_test) {
        case REACTION_STRIKE_KIND:
            if (reaction->strike != blow->kind) {
                continue;
            }
            break;
        case REACTION_STRIKE_CLASS:
            if (reaction->strike != strike_class(blow->kind)) {
                continue;
            }
            break;
        case REACTION_STRIKE_OTHER_CLASS: {
            int kind_class = strike_class(blow->kind);
            if (kind_class == STRIKE_CLASSES) {
                continue;
            }
            if (reaction->strike == kind_class) {
                continue;
            }
            break;
        }
        }
        switch (reaction->final_test & REACTION_FINAL_TEST_MASK) {
        case REACTION_FINAL_PART_Z_DOWN:
            if (unit->matrices[UNIT_OWN_MATRICES + state->rule_part]._32 <
                0.0F) {
                return reaction;
            }
            break;
        case REACTION_FINAL_PART_Y_DOWN:
            if (unit->matrices[UNIT_OWN_MATRICES + state->rule_part]._22 <
                0.0F) {
                return reaction;
            }
            break;
        case REACTION_FINAL_UPENDED: {
            float *y = &state->heading_space.m[MATRIX_ROW_Y];
            if ((int)(atan2(sqrt(y[0] * y[0] + y[2] * y[2]), y[1]) *
                      RADIANS_TO_ANGLE) >= UPENDED_LEAST) {
                return reaction;
            }
            break;
        }
        case REACTION_FINAL_WALL_NEAR:
            if (blow->wall == BLOW_WALL_NEAR) {
                return reaction;
            }
            break;
        case REACTION_FINAL_WALL:
            if (blow->wall) {
                return reaction;
            }
            break;
        case REACTION_FINAL_NEAR:
            if (blow->near) {
                return reaction;
            }
            break;
        case REACTION_FINAL_OWN:
            if (blow->own) {
                return reaction;
            }
            break;
        case REACTION_FINAL_NO_HEALTH:
            if (!info->health_total) {
                return reaction;
            }
            break;
        case REACTION_FINAL_WORD_EMPTY: {
            int word = reaction->final_test >> REACTION_FINAL_WORD_SHIFT;
            // @hack redundant: three bits always hold less than HEALTH_WORDS
            if (word < HEALTH_WORDS && !info->health[word]) {
                return reaction;
            }
            break;
        }
        case REACTION_FINAL_JUMP:
            if (blow->jump_recent) {
                if (marked) {
                    marked->queue_restart = 1;
                }
                return reaction;
            }
            break;
        case REACTION_FINAL_SPECIAL_ATTACK:
            if (blow->special_attack_recent) {
                if (marked) {
                    marked->queue_restart = 1;
                }
                return reaction;
            }
            break;
        case REACTION_FINAL_SLOT_0:
            if (blow->slot_0_recent) {
                if (marked) {
                    marked->queue_restart = 1;
                }
                return reaction;
            }
            break;
        case REACTION_FINAL_JUMP_FREE:
            if (!blow->slot_0_recent && blow->jump_recent &&
                info->health_total && !state->hold.state) {
                if (marked) {
                    marked->queue_restart = 1;
                }
                return reaction;
            }
            break;
        case REACTION_FINAL_SPECIAL_ATTACK_FREE:
            if (blow->special_attack_recent && info->health_total &&
                !state->hold.state) {
                if (marked) {
                    marked->queue_restart = 1;
                }
                return reaction;
            }
            break;
        case REACTION_FINAL_SLOT_0_FREE:
            if (blow->slot_0_recent && info->health_total &&
                !state->hold.state) {
                if (marked) {
                    marked->queue_restart = 1;
                }
                return reaction;
            }
            break;
        case REACTION_FINAL_AHEAD:
            if (blow->side == BLOW_SIDE_AHEAD) {
                return reaction;
            }
            break;
        case REACTION_FINAL_BEHIND:
            if (blow->side == BLOW_SIDE_BEHIND) {
                return reaction;
            }
            break;
        case REACTION_FINAL_SIDE_PLUS_X:
            if (blow->side == BLOW_SIDE_PLUS_X) {
                return reaction;
            }
            break;
        case REACTION_FINAL_SIDE_MINUS_X:
            if (blow->side == BLOW_SIDE_MINUS_X) {
                return reaction;
            }
            break;
        case REACTION_FINAL_FACE_PLUS_X:
            if (blow->face == BLOW_SIDE_PLUS_X) {
                return reaction;
            }
            break;
        case REACTION_FINAL_FACE_MINUS_X:
            if (blow->face == BLOW_SIDE_MINUS_X) {
                return reaction;
            }
            break;
        case REACTION_FINAL_JUMP_SLOT_0_TECHNIQUES:
            if (blow->jump_recent && blow->slot_0_recent &&
                unit_key_item_allows(blow->owner_unit, ITEM_USE_TECHNIQUES_2)) {
                if (marked) {
                    marked->queue_restart = 1;
                }
                return reaction;
            }
            break;
        case REACTION_FINAL_LEVEL_2:
            if (blow->hit_level & HIT_LEVEL_REACTION_2) {
                return reaction;
            }
            break;
        case REACTION_FINAL_LEVEL_4:
            if (blow->hit_level & HIT_LEVEL_REACTION_4) {
                return reaction;
            }
            break;
        case REACTION_FINAL_ATTACKER_LEVEL: {
            Unit *attacker = blow->attacker_unit;
            if (!attacker) {
                break;
            }
            Vector way;
            vector_subtract(&way, &attacker->positions[0], &unit->positions[0]);
            int from_up =
                (int)(atan2(sqrt(way.x * way.x + way.z * way.z), way.y) *
                      RADIANS_TO_ANGLE);
            if (from_up <= ATTACKER_LEVEL_MOST &&
                from_up >= ATTACKER_LEVEL_LEAST) {
                return reaction;
            }
            break;
        }
        default:
            return reaction;
        }
    }
}
