#include "character/actions.h"
#include "character/decision_block.h"
#include "character/query.h"
#include "character/state.h"
#include "unit/unit.h"

int unit_program_idle(unsigned short index)
{
    int result = 0;
    Unit *unit = character_in_range(index);
    if (!unit) {
        return 0;
    }
    CharacterState *state = &character_states[unit->record];
    if (state->pad >= PAD_PORTS &&
        state->decision.variables[DECISION_VARIABLE_GROUP] == 1 &&
        unit->carrier == UNIT_NONE && !state->defeat) {
        switch (state->action) {
        case ACTION_IDLE:
        case ACTION_IDLE_04:
        case ACTION_IDLE_ON_SURFACE:
        case ACTION_IDLE_99:
        case ACTION_IDLE_SLOW_TURN:
            result = 1;
        }
    }
    return result;
}
