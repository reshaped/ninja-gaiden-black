#ifndef CHARACTER_HAND_H
#define CHARACTER_HAND_H

struct Unit;

// copy the items saved at impact to the current state
void current_items_from_blow(void);
// equip items from the current state in list order
void current_items_put(void);
// search the character's slots, then its linked units. return the first item of
// the requested class or component, or ITEM_NONE
int unit_slot_item_with_class(Unit *unit, int item_class);
int unit_slot_item_with_component(Unit *unit, int component);

#endif
