#include "character/hand.h"
#include "character/info.h"

#include "character/query.h"
#include "character/state.h"
#include "item/table.h"
#include "unit/unit.h"

int unit_slot_item_with_class(Unit *unit, int item_class)
{
    int result = ITEM_NONE;
    CharacterState *state = &character_states[unit->record];
    for (int i = 0; i < (state->linked.count + 1) * CHARACTER_SLOTS; i++) {
        int item = unit_slot_item(unit, 0, i);
        // @hack redundant: item >= 0, true for every slot item
        if (item >= 0 && item < ITEM_NONE &&
            item_class == item_class_id(item)) {
            result = item;
            break;
        }
    }
    return result;
}

int unit_slot_item_with_component(Unit *unit, int component)
{
    int result = ITEM_NONE;
    CharacterState *state = &character_states[unit->record];
    for (int i = 0; i < (state->linked.count + 1) * CHARACTER_SLOTS; i++) {
        int item = unit_slot_item(unit, 0, i);
        // @hack redundant: item >= 0, true for every slot item
        if (item >= 0 && item < ITEM_NONE &&
            component == item_component(item)) {
            result = item;
            break;
        }
    }
    return result;
}
