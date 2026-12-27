#include "character/actions.h"
#include "character/defeat.h"
#include "character/hold.h"
#include "character/info.h"
#include "character/move.h"
#include "character/state.h"
#include "unit/routine.h"
#include "unit/unit.h"

// the actions in which current_move_begin empties the character's health
#define ACTION_EMPTIES_HEALTH(action)                                          \
    ((action) == ACTION_EMPTY_HEALTH_97 || (action) == ACTION_FATAL_HIT ||     \
     (action) == ACTION_EMPTY_HEALTH_A8 || (action) == ACTION_EMPTY_HEALTH_B2)

// timeout before removal, in steps
#define SPENT_STEPS 600

int unit_is_spent(unsigned short index)
{
    int result = 0;
    Unit *unit = character_in_range(index);
    if (!unit) {
        return 0;
    }
    CharacterState *state = &character_states[unit->record];
    if (state->defeat == DEFEAT_OVER && unit_routines_finished(unit)) {
        result = 1;
    } else if (ACTION_EMPTIES_HEALTH(state->action) &&
               state->action_steps >= SPENT_STEPS) {
        result = 1;
    } else if (state->defeat == DEFEAT_OVER &&
               state->defeat_steps >= SPENT_STEPS) {
        result = 1;
    }
    return result;
}

int unit_in_defeat(Unit *unit)
{
    if (!unit || unit->family != UNIT_CHARACTER || unit->record >= CHARACTERS) {
        return 0;
    }
    return character_states[unit->record].defeat != DEFEAT_NONE;
}

int unit_undefeated(Unit *unit)
{
    if (!unit || unit->family != UNIT_CHARACTER || unit->record >= CHARACTERS) {
        return 0;
    }
    return character_states[unit->record].defeat == DEFEAT_NONE;
}

// @hack type: return an unused pointer instead of void
void *unit_defeat_end_in(Unit *unit, int steps)
{
    if (!unit || unit->family != UNIT_CHARACTER || unit->record >= CHARACTERS) {
        return unit;
    }
    CharacterState *state = &character_states[unit->record];
    if (state->defeat == DEFEAT_NONE || state->defeat == DEFEAT_BEGUN) {
        state->defeat = DEFEAT_TIMED;
        state->defeat_deadline = state->defeat_steps + steps;
    }
    return state;
}

// ignore the hold if the current move comes from either of these slots
#define HOLD_EXEMPT_SLOT_A 0x6d
#define HOLD_EXEMPT_SLOT_B 0x6e

int unit_held_still(Unit *unit)
{
    int result = 0;
    if (!unit || unit->family != UNIT_CHARACTER || unit->record >= CHARACTERS ||
        character_infos[unit->record].health_total != 0) {
        return 0;
    }
    CharacterState *state = &character_states[unit->record];
    if (unit->move_class == MOVE_CLASS_KEPT_ON_REST ||
        ACTION_EMPTIES_HEALTH(state->action)) {
        result = 1;
    } else if (state->hold.state &&
               unit_move_for_slot(unit, HOLD_EXEMPT_SLOT_A) != unit->move &&
               unit_move_for_slot(unit, HOLD_EXEMPT_SLOT_B) != unit->move) {
        result = 1;
    }
    return result;
}
