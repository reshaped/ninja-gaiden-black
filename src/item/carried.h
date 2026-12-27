// the first two entries in item_list follow the main item in and out of the
// slots starting at CARRIED_LINKED_FIRST
#ifndef ITEM_CARRIED_H
#define ITEM_CARRIED_H

struct Unit;

#define CARRIED_LINKED_FIRST 3

// whether the character at index carries item. an empty slot carries ITEM_NONE.
// 0 for a unit that is no character
int character_carries(unsigned char index, unsigned short item);
// whether the character at index carries an item whose Item.component is
// component. 0 for a unit that is no character
int character_carries_component(unsigned char index, unsigned short component);
// the slot of unit, a character, that holds item, or -1. ITEM_NONE gives -1
int character_item_slot(unsigned short item, struct Unit *unit);
// the value of the item in slot at its level: Item.level_value[0] at Item.base,
// and level_value[1] more for each level above. 0 for any unit but CHAR_RYU and
// CHAR_E_RYU
unsigned char character_slot_value(struct Unit *unit, int slot);

// the next three return false, and change nothing, for a slot of
// CHARACTER_SLOTS or more, or a unit that is no character in use

// assign the item to slot. put each linked item in the first free slot starting
// at CARRIED_LINKED_FIRST. skip duplicates and links that don't fit. return
// false for item >= ITEM_NONE
//
// call character_item_clear before replacing an item. otherwise its units stay
// active and its linked items keep their slots
bool character_item_set(struct Unit *unit, unsigned char slot,
                        unsigned short item);
// bring out the units of the item in unit's slot, and of its linked items, by
// character_item_equip. item is read only to return false for ITEM_NONE
bool character_slot_equip(struct Unit *unit, unsigned char slot,
                          unsigned short item);
// clear the slot and linked slots. remove units matching each slot's item ID
// and slot_numbers entry, regardless of owner. HAND_NUMBER_ANY matches all
// numbers
bool character_item_clear(struct Unit *unit, unsigned char slot);

// both equip functions leave the last equipped item in hand slot 0. skip
// items without a carry move or a matching attachment on the character

// bring out item for the character's slot. save its Unit.number in
// CharacterInfo.slot_numbers, or HAND_NUMBER_ANY on failure. for the player as
// CHAR_RYU, also save the level in SavedGame.slot_item_levels
void character_item_equip(unsigned char slot, unsigned char unit,
                          unsigned short item);
// equip each carried item. reuse the unit named by slot_numbers if present.
// leave slot_numbers unchanged even when creating a new unit
void character_items_equip(unsigned char unit);

#endif
