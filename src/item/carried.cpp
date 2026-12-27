#include "character/info.h"
#include "item/carried.h"
#include "item/hand.h"
#include "item/table.h"
#include "save/watched_totals.h"
#include "unit/remove.h"
#include "unit/unit.h"

bool character_item_set(Unit *unit, unsigned char slot, unsigned short item)
{
    if (unit->family != UNIT_CHARACTER) {
        return false;
    }
    CharacterInfo *info = &character_infos[unit->record];
    if (!info->in_use) {
        return false;
    }
    if (slot >= CHARACTER_SLOTS) {
        return false;
    }
    if (item >= ITEM_NONE) {
        return false;
    }
    info->slot_items[slot] = item;
    unsigned short list[2];
    int count = item_list_first_two(item, list);
    for (int i = 0; i < count; i++) {
        unsigned short listed = list[i];
        int empty = CHARACTER_SLOTS; // the first empty slot, once found
        int linked;
        for (linked = CARRIED_LINKED_FIRST; linked < CHARACTER_SLOTS;
             linked++) {
            if (info->slot_items[linked] == ITEM_NONE) {
                if (empty == CHARACTER_SLOTS) {
                    empty = linked;
                }
            } else if (listed == info->slot_items[linked]) {
                break;
            }
        }
        if (linked >= CHARACTER_SLOTS && empty != CHARACTER_SLOTS) {
            character_item_set(unit, empty, listed);
        }
    }
    if (info - character_infos == 0) {
        watched_changed[WATCHED_PLAYER_SLOT_ITEMS] = 1;
    }
    return true;
}

bool character_slot_equip(Unit *unit, unsigned char slot, unsigned short item)
{
    if (unit->family != UNIT_CHARACTER) {
        return false;
    }
    CharacterInfo *info = &character_infos[unit->record];
    if (!info->in_use) {
        return false;
    }
    if (slot >= CHARACTER_SLOTS) {
        return false;
    }
    if (item >= ITEM_NONE) {
        return false;
    }
    unsigned short equipped = info->slot_items[slot];
    int index = unit - units;
    if (index < 0 || index >= UNITS) {
        return false;
    }
    character_item_equip(slot, index, equipped);
    unsigned short list[2];
    int count = item_list_first_two(equipped, list);
    for (int i = 0; i < count; i++) {
        unsigned short listed = list[i];
        for (int linked = CARRIED_LINKED_FIRST; linked < CHARACTER_SLOTS;
             linked++) {
            // @hack redundant: the list never includes ITEM_NONE
            if (info->slot_items[linked] != ITEM_NONE &&
                listed == info->slot_items[linked]) {
                character_slot_equip(unit, linked, listed);
                break;
            }
        }
    }
    return true;
}

bool character_item_clear(Unit *unit, unsigned char slot)
{
    if (unit->family != UNIT_CHARACTER) {
        return false;
    }
    CharacterInfo *info = &character_infos[unit->record];
    if (!info->in_use) {
        return false;
    }
    if (slot >= CHARACTER_SLOTS) {
        return false;
    }
    unsigned char number = info->slot_numbers[slot];
    unsigned short item = info->slot_items[slot];
    info->slot_items[slot] = ITEM_NONE;
    info->slot_numbers[slot] = HAND_NUMBER_ANY;
    for (int i = 0; i < UNITS; i++) {
        Unit *item_unit = &units[i];
        if (item_unit->family == UNIT_ITEM && item_unit->kind == item &&
            (item_unit->number == number || number == HAND_NUMBER_ANY)) {
            unit_remove_item(i, item_unit);
        }
    }
    unsigned short list[2];
    int count = item_list_first_two(item, list);
    for (int i = 0; i < count; i++) {
        unsigned short listed = list[i];
        for (int linked = CARRIED_LINKED_FIRST; linked < CHARACTER_SLOTS;
             linked++) {
            // @hack redundant: the list never includes ITEM_NONE
            if (info->slot_items[linked] != ITEM_NONE &&
                listed == info->slot_items[linked]) {
                character_item_clear(unit, linked);
                break;
            }
        }
    }
    if (info - character_infos == 0) {
        watched_changed[WATCHED_PLAYER_SLOT_ITEMS] = 1;
    }
    return true;
}
