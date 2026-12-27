#include "character/decision_block.h"
#include "character/file.h"
#include "character/hold.h"
#include "character/rule.h"
#include "character/snapshot.h"
#include "character/state.h"
#include "character/strike.h"
#include "game/difficulty.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "unit/kinds.h"
#include "unit/lookup.h"
#include "unit/unit.h"
#include "unit/records/text.inc"

#define DEFEAT_SOUNDS_TABLE 4 // in the player's UNIT_TABLES
#define DEFEAT_SOUNDS_END 0xffff // kind sentinel

// a hold rule pairs this character with another kind. the condition always
// tests the holder. UNIT_CONDITION_MOVE_NOW rules belong to the held unit, all
// others to the holder. UNIT_CONDITION_END terminates the list
struct HoldRule {
    unsigned short condition; // a UnitCondition
    // condition operand, or the held unit's starting move for MOVE_NOW
    unsigned short value;
    unsigned short kind; // partner kind
    // held unit's starting move, or the holder's current move for MOVE_NOW
    unsigned short move;
    unsigned char hold_kind : 4; // Hold.kind for this character
    unsigned char unk_8_4 : 2;
    unsigned char lapses : 1; // as Hold.lapses
    unsigned char takes_matrix : 1; // as Hold.takes_matrix
    unsigned char part; // as Hold.part
    // xyz angles in 65536ths of a turn
    unsigned short angle_x, angle_y, angle_z;
    float offset[3]; // attachment offset
};

// defeat sound indexed by character kind
struct DefeatSound {
    unsigned short kind;
    char pad_2[2];
    int sound;
};

HoldRule *hold_rule_find(Unit *unit, int previous, int held, Unit *other);

unsigned char hold_kind_partners[HOLD_KINDS] = {
#include "unit/records/hold_kind_partners.inc"
};

// unused text
char unread_text[] = UNREAD_TEXT;

// unused null-terminated text list
const char *item_component_names[15] = {
    ITEM_COMPONENT_NAME_0_TEXT,
    ITEM_COMPONENT_NAME_1_TEXT,
    ITEM_COMPONENT_NAME_2_TEXT,
    ITEM_COMPONENT_NAME_3_TEXT,
    ITEM_COMPONENT_NAME_4_TEXT,
    ITEM_COMPONENT_NAME_5_TEXT,
    ITEM_COMPONENT_NAME_6_TEXT,
    ITEM_COMPONENT_NAME_7_TEXT,
    ITEM_COMPONENT_NAME_8_TEXT,
    ITEM_COMPONENT_NAME_9_TEXT,
    ITEM_COMPONENT_NAME_10_TEXT,
    ITEM_COMPONENT_NAME_11_TEXT,
    ITEM_COMPONENT_NAME_12_TEXT,
    ITEM_COMPONENT_NAME_13_TEXT,
    0,
};

int unit_has_trait(Unit *unit, int trait)
{
    int found = 0;
    unsigned char *traits = (unsigned char *)unit_section(unit, UNIT_TRAITS);
    if (!traits) {
        return 0;
    }
    for (; *traits; traits++) {
        if (trait == *traits) {
            found = 1;
            break;
        }
    }
    return found;
}

int unit_strike_kind(unsigned short index)
{
    Strike *strike = unit_strike(index, 0, 0, STATE_BEFORE);
    if (!strike) {
        return STRIKE_KIND_NONE;
    }
    return strike->strike_kind;
}

Strike *unit_strike(unsigned short index, int *goes_on, int *count,
                    int previous)
{
    Strike *result = 0;
    Unit *unit = unit_hang_root(index);
    if (!unit) {
        return 0;
    }
    CharacterState *state = &character_states[unit->record];
    Strike *strike = (Strike *)unit_section(unit, UNIT_STRIKES);
    if (!strike) {
        return 0;
    }
    switch (previous) {
    case STATE_NOW:
        for (; strike->move != MOVE_NONE; strike++) {
            if (strike->kind != STRIKE_JOINED && unit->move == strike->move) {
                result = strike;
                break;
            }
        }
        break;
    case STATE_BEFORE:
        if (state->decision.snapshot.blow_pending) {
            return 0;
        }
        for (; strike->move != MOVE_NONE; strike++) {
            if (strike->kind != STRIKE_JOINED &&
                unit->move_before == strike->move) {
                result = strike;
                break;
            }
        }
        break;
    }
    if (result) {
        int joined = 1;
        int taken = 1;
        // @hack redundant: left already covers the ended check
        if (state->chain.ended >= 1) {
            int left = state->chain.ended;
            for (; strike[1].move != MOVE_NONE; strike++) {
                if (left < 1) {
                    break;
                }
                if (strike[1].kind != STRIKE_JOINED) {
                    joined = 0;
                    break;
                }
                taken++;
                left--;
            }
            result = strike;
        }
        if (goes_on) {
            *goes_on = joined;
        }
        if (count) {
            *count = taken;
        }
    }
    return result;
}

int unit_hit_kind(unsigned short index)
{
    UnitHit *hit = unit_hit(index, STATE_BEFORE);
    if (!hit) {
        return STRIKE_KIND_NONE;
    }
    return hit->strike_kind;
}

float unit_hit_scale(unsigned short index)
{
    float scale = 0.0F;
    UnitHit *hit = unit_hit(index, STATE_NOW);
    if (hit) {
        float rate = 1.0F;
        if (index != 0) {
            // @hack redundant: repeat the lookup and null check instead of
            // reading hit->unscaled
            UnitHit *again = unit_hit(index, STATE_NOW);
            if (!again || !again->unscaled) {
                rate = difficulty_hit_scale();
            }
        }
        scale = hit->scale * rate;
    }
    return scale;
}

UnitHit *unit_hit(unsigned short index, int previous)
{
    UnitHit *result = 0;
    Unit *unit = unit_hang_root(index);
    if (!unit) {
        return 0;
    }
    CharacterState *state = &character_states[unit->record];
    UnitHit *hit = (UnitHit *)unit_section(unit, UNIT_HITS);
    if (!hit) {
        return 0;
    }
    switch (previous) {
    case STATE_NOW:
        for (; hit->condition != UNIT_CONDITION_END; hit++) {
            if (unit_state_meets(unit, STATE_NOW, hit->condition, hit->value)) {
                switch (hit->condition & UNIT_TEST_MASK) {
                case UNIT_TEST_STEPS_REACHED:
                    if (hit->steps > state->move_steps) {
                        continue;
                    }
                    break;
                case UNIT_TEST_STEPS:
                    if (hit->steps != state->move_steps) {
                        continue;
                    }
                    break;
                case UNIT_TEST_UNCHAINED:
                    if (state->chain.started >= 1) {
                        continue;
                    }
                    break;
                }
                result = hit;
                break;
            }
        }
        break;
    case STATE_BEFORE:
        if (state->decision.snapshot.blow_pending) {
            return 0;
        }
        for (; hit->condition != UNIT_CONDITION_END; hit++) {
            if (unit_state_meets(unit, STATE_BEFORE, hit->condition,
                                 hit->value)) {
                switch (hit->condition & UNIT_TEST_MASK) {
                case UNIT_TEST_STEPS_REACHED:
                    if (hit->steps > state->decision.snapshot.move_steps) {
                        continue;
                    }
                    break;
                case UNIT_TEST_STEPS:
                    if (hit->steps != state->decision.snapshot.move_steps) {
                        continue;
                    }
                    break;
                case UNIT_TEST_UNCHAINED:
                    if (state->decision.snapshot.chain_started >= 1) {
                        continue;
                    }
                    break;
                }
                result = hit;
                break;
            }
        }
        break;
    }
    return result;
}

int hold_find(Hold *hold, Unit *unit, Unit *other)
{
    // @hack spelling: assign the second result inside the condition instead of
    // before it
    int result = 0;
    HoldRule *rule = hold_rule_find(unit, STATE_NOW, 0, other);
    if (rule || (rule = hold_rule_find(other, STATE_NOW, 1, unit))) {
        if (hold) {
            hold->kind = rule->hold_kind;
            hold->takes_matrix = rule->takes_matrix;
            hold->lapses = rule->lapses;
            hold->part = rule->part;
            if (rule->condition == UNIT_CONDITION_MOVE_NOW) {
                // @bug memory: hold->kind values 12 through 15 index past
                // hold_kind_partners
                hold->kind = hold_kind_partners[hold->kind];
                hold->held_move = rule->value;
            } else {
                hold->held_move = rule->move;
            }
            matrix_push_base();
            matrix_translate(rule->offset);
            matrix_rotate_y(rule->angle_y);
            matrix_rotate_x(rule->angle_x);
            matrix_rotate_z(rule->angle_z);
            matrix_current_get(&hold->matrix);
            matrix_pop(1);
        }
        result = 1;
    }
    return result;
}

// return the first applicable rule for the partner's kind, or null. holders
// test their own state at the requested step and skip MOVE_NOW. held units test
// only MOVE_NOW against the partner's current move and return null for
// STATE_BEFORE
HoldRule *hold_rule_find(Unit *unit, int previous, int held, Unit *other)
{
    HoldRule *found = 0;
    HoldRule *rule = (HoldRule *)unit_section(unit, UNIT_HOLD_RULES);
    if (!rule) {
        return 0;
    }
    if (held) {
        for (; rule->condition != UNIT_CONDITION_END; rule++) {
            if (other->kind == rule->kind &&
                rule->condition == UNIT_CONDITION_MOVE_NOW &&
                unit_state_meets(other, previous, UNIT_CONDITION_MOVE_NOW,
                                 rule->move)) {
                found = rule;
                break;
            }
        }
    } else {
        for (; rule->condition != UNIT_CONDITION_END; rule++) {
            if (other->kind == rule->kind &&
                rule->condition != UNIT_CONDITION_MOVE_NOW &&
                unit_state_meets(unit, previous, rule->condition,
                                 rule->value)) {
                found = rule;
                break;
            }
        }
    }
    return found;
}

UnitStateScale *unit_state_scale(unsigned short index, int previous)
{
    UnitStateScale *result = 0;
    Unit *unit = character_in_range(index);
    if (!unit) {
        return 0;
    }
    CharacterState *state = &character_states[unit->record];
    UnitStateScale *scale =
        (UnitStateScale *)unit_section(unit, UNIT_STATE_SCALES);
    if (!scale) {
        return 0;
    }
    switch (previous) {
    case STATE_NOW:
        for (; scale->condition != UNIT_CONDITION_END; scale++) {
            if (unit_state_meets(unit, STATE_NOW, scale->condition,
                                 scale->value)) {
                result = scale;
                break;
            }
        }
        break;
    case STATE_BEFORE:
        if (state->decision.snapshot.blow_pending) {
            return 0;
        }
        for (; scale->condition != UNIT_CONDITION_END; scale++) {
            if (unit_state_meets(unit, STATE_BEFORE, scale->condition,
                                 scale->value)) {
                result = scale;
                break;
            }
        }
        break;
    }
    if (result) {
        // @hack redundant: the loop's left check covers empty chain_contacts
        if (state->decision.snapshot.chain_contacts >= 1) {
            int left = state->decision.snapshot.chain_contacts;
            for (; scale[1].condition != UNIT_CONDITION_END; scale++) {
                if (left < 1) {
                    break;
                }
                if (result->condition != scale[1].condition ||
                    result->value != scale[1].value) {
                    scale = 0;
                    break;
                }
                left--;
            }
            result = scale;
        }
    }
    return result;
}

float unit_hold_scale(unsigned short index)
{
    float scale = 1.0F;
    if (index != 0) {
        UnitHit *hit = unit_hit(index, STATE_NOW);
        if (!hit || !hit->unscaled) {
            scale = difficulty_hold_scale();
        }
    }
    Unit *unit = character_in_range(index);
    if (unit && (unit->kind == CHAR_MIST || unit->kind == CHAR_MIMIC)) {
        int holders = 0;
        int i = 0;
        do {
            // @hack redundant: character_at would skip the extra range check
            Unit *other = character_in_range_signed(i);
            if (other &&
                (other->kind == CHAR_MIST || other->kind == CHAR_MIMIC)) {
                CharacterState *state = &character_states[other->record];
                if (state->hold.state != HOLD_NONE &&
                    state->hold.kind == HOLD_AT_PLACE) {
                    holders++;
                }
            }
            i++;
        } while (i < UNITS);
        if (holders) {
            scale *= holders;
        }
    }
    return scale;
}

int unit_defeat_sound(unsigned short index)
{
    int sound = -1;
    Unit *unit = character_in_range(index);
    if (!unit) {
        return -1;
    }
    DefeatSound *list = 0;
    void **tables = (void **)unit_section(&units[0], UNIT_TABLES);
    if (tables) {
        list = (DefeatSound *)tables[DEFEAT_SOUNDS_TABLE];
    }
    DefeatSound *entry = list;
    if (!list) {
        return -1;
    }
    for (; entry->kind != DEFEAT_SOUNDS_END; entry++) {
        if (unit->kind == entry->kind) {
            sound = entry->sound;
            break;
        }
    }
    return sound;
}

int unit_strike_goes_on(unsigned short index)
{
    int result = 0;
    int goes_on;
    if (unit_strike(index, &goes_on, 0, STATE_NOW)) {
        result = goes_on;
    }
    return result;
}
