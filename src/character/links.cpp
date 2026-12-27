#include "character/current.h"
#include "character/hold.h"
#include "character/links.h"
#include "character/state.h"
#include "item/unit.h"
#include "unit/unit.h"

int current_hung_from(Unit **unit, int kind)
{
    CharacterState *state = current_state;
    if (!state->hang.hung) {
        return 0;
    }
    Unit *carrier = character_in_range(state->hang.index);
    if (!carrier) {
        return 0;
    }
    if (kind == KIND_ANY || carrier->kind == kind) {
        if (unit) {
            *unit = carrier;
        }
        return 1;
    }
    return 0;
}

int current_released_from(Unit **unit, int kind)
{
    CharacterState *state = current_state;
    if (state->hang.hung || !state->hang.released) {
        return 0;
    }
    Unit *carrier = character_in_range(state->hang.index);
    if (!carrier) {
        return 0;
    }
    if (kind == KIND_ANY || carrier->kind == kind) {
        if (unit) {
            *unit = carrier;
        }
        return 1;
    }
    return 0;
}

int unit_hung_from_current(Unit **unit, int kind)
{
    int found = 0;
    Unit *other;
    for (int i = 0; i < UNITS; i++) {
        if (current_index == i) {
            continue;
        }
        // @hack redundant: character_in_range_signed(i) repeats the loop's
        // range check. the loop can call character_at(i) directly
        other = character_in_range_signed(i);
        if (!other) {
            continue;
        }
        if (kind != KIND_ANY && other->kind != kind) {
            continue;
        }
        CharacterState *state = &character_states[other->record];
        if (state->hang.hung && current_index == state->hang.index) {
            found = 1;
            break;
        }
    }
    if (found && unit) {
        *unit = other;
    }
    return found;
}

int unit_released_from_current(Unit **unit, int kind)
{
    int found = 0;
    Unit *other;
    for (int i = 0; i < UNITS; i++) {
        if (current_index == i) {
            continue;
        }
        // @hack redundant: character_in_range_signed(i) repeats the loop's
        // range check. the loop can call character_at(i) directly
        other = character_in_range_signed(i);
        if (!other) {
            continue;
        }
        if (kind != KIND_ANY && other->kind != kind) {
            continue;
        }
        CharacterState *state = &character_states[other->record];
        if (!state->hang.hung && state->hang.released &&
            current_index == state->hang.index) {
            found = 1;
            break;
        }
    }
    if (found && unit) {
        *unit = other;
    }
    return found;
}

int item_unit_owned_by_current(Unit **unit, int kind)
{
    int found = 0;
    Unit *other;
    for (int i = 0; i < UNITS; i++) {
        // @hack redundant: the current unit is a character, so the item test
        // alone would skip it
        if (current_index == i) {
            continue;
        }
        other = &units[i];
        if (other->family != UNIT_ITEM) {
            continue;
        }
        if (other->kind != kind) {
            continue;
        }
        if (current_index == item_unit_first_owner(i)) {
            found = 1;
            break;
        }
    }
    if (found && unit) {
        *unit = other;
    }
    return found;
}

void current_link_restore(void)
{
    CharacterState *state = current_state;
    if (state->hang.hung || !state->hang.released) {
        return;
    }
    Unit *carrier = &units[state->hang.index];
    CharacterState *carrier_state = &character_states[carrier->record];
    state->hang.hung = 1;
    state->hang.released = 0;
    if (!state->hold.state) {
        return;
    }
    Unit *held = character_in_range(state->hold.partner);
    if (held) {
        character_states[held->record].hold.state = HOLD_NONE;
    }
    state->hold.state = HOLD_NONE;
    hold_take(&carrier_state->hold, carrier, state->hold.partner);
}
