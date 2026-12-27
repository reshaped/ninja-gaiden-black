#include "unit/lookup.h"
#include "unit/remove.h"
#include "unit/unit.h"

void unit_carried_remove(unsigned char index)
{
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit->family != UNIT_NO_FAMILY && i != 0) {
            char carry = unit_carry_kind(index, i);
            if (carry == UNIT_CARRY_HUNG || carry == UNIT_CARRY_ITEM) {
                unit_remove(i, unit);
            }
        }
    }
}
