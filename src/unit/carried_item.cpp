#include "character/info.h"
#include "item/table.h"
#include "unit/lookup.h"
#include "unit/unit.h"

Unit *unit_carried_item(Unit *unit, unsigned char slot)
{
    if (unit->family != UNIT_CHARACTER) {
        return 0;
    }
    if (slot >= CHARACTER_SLOTS) {
        return 0;
    }
    unsigned short kind = character_infos[unit->record].slot_items[slot];
    if (kind >= ITEM_NONE) {
        return 0;
    }
    for (int i = 0; i < UNITS; i++) {
        if (units[i].family == UNIT_ITEM && kind == units[i].kind &&
            units[i].carrier == unit - units) {
            return &units[i];
        }
    }
    return 0;
}
