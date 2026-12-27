#include "character/info.h"
#include "item/carried.h"
#include "item/category.h"
#include "item/level.h"
#include "item/table.h"
#include "item/unit.h"
#include "unit/kinds.h"
#include "unit/unit.h"

int item_list_first_two(unsigned short id, unsigned short *to)
{
    int count = 0;
    // @hack redundant: id < ITEM_NONE, which item_list's test implies while
    // item_count is at most ITEM_NONE
    if (id < ITEM_NONE) {
        unsigned short *list = item_list(id);
        if (list) {
            for (; *list != ITEM_NONE; list++) {
                *to++ = *list;
                if (++count >= 2) {
                    break;
                }
            }
        }
    }
    return count;
}

int item_unit_is_look_target(int index)
{
    int look_target = 0;
    Unit *unit = &units[index];
    if (unit->family == UNIT_ITEM) {
        Item *item = item_for(unit->kind);
        if (item) {
            ItemMove *moves = item_category_moves_inline(item->category);
            if (moves) {
                look_target = moves[unit->move].look_target;
            }
        }
    }
    return look_target;
}

unsigned short item_component(unsigned short id)
{
    return item_component_inline(id);
}

int character_carries_component(unsigned char index, unsigned short component)
{
    int carries = 0;
    if (units[index].family == UNIT_CHARACTER) {
        int record = units[index].record;
        for (int i = 0; i < CHARACTER_SLOTS; i++) {
            if (character_infos[record].slot_items[i] < ITEM_NONE &&
                component == item_component_inline(
                                 character_infos[record].slot_items[i])) {
                carries = 1;
                break;
            }
        }
    }
    return carries;
}

int character_item_slot(unsigned short item, Unit *unit)
{
    int slot = -1;
    unsigned short *items = character_infos[unit->record].slot_items;
    for (int i = 0; i < CHARACTER_SLOTS; i++) {
        if (items[i] < ITEM_NONE && item == items[i]) {
            slot = i;
            break;
        }
    }
    return slot;
}

unsigned short item_class_id(unsigned short id)
{
    return item_class_id_inline(id);
}

unsigned char character_slot_value(Unit *unit, int slot)
{
    unsigned char value = 0;
    if (unit->family == UNIT_CHARACTER &&
        (unit->kind == CHAR_RYU || unit->kind == CHAR_E_RYU)) {
        unsigned short item = character_infos[unit->record].slot_items[slot];
        unsigned char level = item_level(item);
        Item *entry = item_for(item);
        if (entry) {
            level -= entry->base;
            // @hack redundant: a test that skips only a product of 0
            if (level) {
                level *= entry->level_value[1];
            }
            value = entry->level_value[0] + level;
        }
    }
    return value;
}
