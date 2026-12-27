#include "character/info.h"
#include "item/unit.h"
#include "unit/lookup.h"
#include "unit/unit.h"

char unit_carry_kind(unsigned char carrier, unsigned char unit)
{
    if (carrier >= UNITS) {
        return UNIT_CARRY_NONE;
    }
    if (unit >= UNITS) {
        return UNIT_CARRY_NONE;
    }
    Unit *carrying = &units[carrier];
    Unit *carried = &units[unit];
    if (carrying->family == UNIT_NO_FAMILY) {
        return UNIT_CARRY_NONE;
    }
    if (carried->family == UNIT_NO_FAMILY) {
        return UNIT_CARRY_NONE;
    }
    if (carrier != carried->carrier) {
        return UNIT_CARRY_NONE;
    }
    if (carrier == carried->hung_on) {
        return UNIT_CARRY_HUNG;
    }
    // unit_place_find keeps record below CHARACTERS. the weaker check here
    // would allow an out-of-bounds read of character_infos
    if (carrying->family == UNIT_CHARACTER && carried->family == UNIT_ITEM &&
        carrying->record < UNITS) {
        CharacterInfo *info = &character_infos[carrying->record];
        if (info->in_use) {
            for (int i = 0; i < CHARACTER_SLOTS; i++) {
                if (info->slot_items[i] == carried->kind &&
                    info->slot_numbers[i] == carried->number) {
                    return UNIT_CARRY_ITEM;
                }
            }
            if (carrier == item_unit_first_owner(unit)) {
                return UNIT_CARRY_ITEM;
            }
        }
    }
    return UNIT_CARRY_OTHER;
}
