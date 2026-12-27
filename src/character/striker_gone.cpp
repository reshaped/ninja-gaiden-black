#include "character/blow.h"
#include "character/state.h"
#include "unit/unit.h"

int unit_striker_carrier_gone(Unit *unit)
{
    int result = 0;
    CharacterState *state = &character_states[unit->record];
    // @hack spelling: each arm repeats the body of character_in_range and sets
    // result to 1. the alternative returns !character_in_range(carrier)
    if (state->blow.pending) {
        unsigned char carrier = state->blow.attacker_unit->carrier;
        if (carrier >= UNITS || !character_at(carrier)) {
            result = 1;
        }
    } else if (state->contact.kind == CONTACT_STRUCK) {
        unsigned char carrier = state->contact.unit->carrier;
        if (carrier >= UNITS || !character_at(carrier)) {
            result = 1;
        }
    }
    return result;
}
