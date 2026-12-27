#ifndef ITEM_LEVEL_H
#define ITEM_LEVEL_H
#include "item/table.h"

struct Unit;

// each copy after the first adds one level to Item.base, up to Item.limit.
// return 0 for a missing entry
unsigned char item_level(unsigned short item);
// read Item.levels_offset[level] without checking level. return 0 if the table
// is missing
int item_value_at_level(unsigned short item, unsigned short level);
// level_word scaled by level, or 0 without parameters. caps weapon charge
unsigned short item_level_word(unsigned short item);
// damage multiplier. defaults to 1 at level 0 or without a scale table
float item_level_damage_scale(unsigned short item);
// use the damage multiplier from the first equipped item that lists this one
// and has a scale table. default 1
float player_items_scale_for(unsigned short item);
// scale damage by the wielder's remaining health fraction. return 1 for
// non-characters or items without ITEM_USE_SHARE_SCALED
float item_share_scale(struct Unit *unit, unsigned short item);

int item_has_levels(unsigned short item);
inline int item_has_levels_inline(unsigned short item)
{
    Item *entry = item_for(item);
    return entry &&
           (entry->base != 0 || entry->limit != 0 || entry->next != ITEM_NONE);
}
// highest level in the Item.next chain. a final item without levels adds one to
// the previous limit. subtract one for chains starting at ITEM_KATANA,
// ITEM_SABER, ITEM_E_KATA or ITEM_E_SABER. return -1 for items without levels
// or chains ending at ITEM_KOKU or ITEM_E_KOKU
int item_chain_top_level(unsigned short item);
// upgrade an item already in the inventory and return its new ID. at Item.limit
// switch to one copy of Item.next if available. leave entries above the limit
// alone
unsigned short inventory_level_up(unsigned short item);

#endif
