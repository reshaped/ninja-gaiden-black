#include "character/blow.h"
#include "character/state.h"
#include "unit/unit.h"

int unit_dealt_blow(Unit *unit)
{
    if (!unit || unit->family != UNIT_CHARACTER || unit->record >= CHARACTERS) {
        return 0;
    }
    return character_states[unit->record].dealt != 0;
}

int unit_contact_index_get(unsigned short *index, Unit *unit)
{
    int found = 0;
    if (!unit || unit->family != UNIT_CHARACTER || unit->record >= CHARACTERS) {
        return 0;
    }
    CharacterState *state = &character_states[unit->record];
    if (state->contact.kind) {
        found = 1;
        if (index) {
            *index = state->contact.index;
        }
    }
    return found;
}
