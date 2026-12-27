#include "character/defeat.h"
#include "character/state.h"
#include "character/vitals.h"
#include "item/drop.h"
#include "unit/fade.h"
#include "unit/routine.h"
#include "unit/unit.h"

#define FINISH_FADE_STEPS 50

void unit_defeat_finish(unsigned short index)
{
    Unit *unit = character_in_range(index);
    if (!unit) {
        return;
    }
    CharacterState *state = &character_states[unit->record];
    unit_health_set_all(unit, HEALTH_SET_EMPTY);
    if (state->defeat == DEFEAT_NONE) {
        state->defeat = DEFEAT_BEGUN;
        unit_routine_start(index, UNIT_ROUTINE_DEFEAT_EFFECT,
                           DEFEAT_EFFECT_VARIANT, DEFEAT_EFFECT_STEPS, 0);
    }
    if (state->defeat == DEFEAT_BEGUN) {
        state->defeat = DEFEAT_TIMED;
        unit_routine_start(index, UNIT_ROUTINE_FADE_OUT, UNIT_FADE_HOLD,
                           FINISH_FADE_STEPS, 0);
    }
    if (state->defeat == DEFEAT_TIMED) {
        state->defeat = DEFEAT_OVER;
        unit_drop(unit);
    }
}
