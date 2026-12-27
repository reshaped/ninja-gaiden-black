#include "character/state.h"
#include "character/touch.h"
#include "unit/unit.h"

unsigned short unit_touched(unsigned short index)
{
    unsigned short result = UNITS;
    Unit *unit = character_in_range(index);
    if (unit) {
        CharacterState *state = &character_states[unit->record];
        if (unit->move_subclass == MOVE_SUBCLASS_STRIKE && state->touch.state) {
            result = state->touch.unit;
        }
    }
    return result;
}

int unit_touched_is_struck(unsigned short index)
{
    // @hack type: result is declared unsigned short. the local can be
    // declared int
    unsigned short result = 0;
    Unit *unit = character_in_range(index);
    if (unit && unit->move_subclass == MOVE_SUBCLASS_STRIKE) {
        CharacterState *state = &character_states[unit->record];
        if (state->touch.state && state->touch.unit < UNITS) {
            Unit *touched = character_at(state->touch.unit);
            if (touched && touched->move_subclass == MOVE_SUBCLASS_STRUCK) {
                result = 1;
            }
        }
    }
    return result;
}
