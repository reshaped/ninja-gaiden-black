#include "item/table.h"
#include "item/unit.h"
#include "unit/kinds.h"
#include "unit/unit.h"

int item_unit_in_listed_move(Unit *item_unit, Unit *wielder)
{
    if (!wielder || wielder->kind != CHAR_RYU) {
        return 0;
    }
    Item *item = item_for(item_unit->kind);
    if (!item || item->class_id != ITEM_HAND) {
        return 0;
    }
    // these weapon moves qualify for both the equipment damage multiplier
    // in character/blow.cpp and the extra impact flash in effect/hit.cpp
    unsigned short move = item_unit->move;
    return move == 0xf || move == 0x10 || move == 0x42 || move == 0x43 ||
           move == 0x62 || move == 0xb7;
}
