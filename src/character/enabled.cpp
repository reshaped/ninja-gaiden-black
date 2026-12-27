#include "character/query.h"
#include "character/state.h"
#include "unit/unit.h"

void unit_enabled_set(unsigned short index, char enabled)
{
    Unit *unit = character_in_range(index);
    if (!unit) {
        return;
    }
    character_states[unit->record].enabled = enabled;
}

bool unit_enabled_at(unsigned short index)
{
    Unit *unit = character_in_range(index);
    if (!unit) {
        return false;
    }
    return character_states[unit->record].enabled;
}
