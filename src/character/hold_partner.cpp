#include "character/current.h"
#include "character/hold.h"
#include "character/state.h"
#include "unit/unit.h"

void hold_partner_mirror(void)
{
    Unit *partner = character_in_range_signed(hold_partner_index);
    if (partner) {
        hold_mirror(current_index, &character_states[partner->record].hold);
    }
}
