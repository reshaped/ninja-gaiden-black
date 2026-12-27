#include <string.h>
#include "character/info.h"
#include "character/move.h"
#include "character/player.h"
#include "character/query.h"
#include "file/block.h"
#include "file/list.h"
#include "file/load.h"
#include "file/loaded.h"
#include "item/carried.h"
#include "item/table.h"
#include "map/data.h"
#include "map/load_list.h"
#include "scene/loads.h"
#include "unit/remove.h"
#include "unit/unit.h"

bool player_slot_set(unsigned char slot, unsigned short item)
{
    if (units[0].family != UNIT_CHARACTER) {
        return false;
    }
    if (!character_infos[units[0].record].in_use) {
        return false;
    }
    if (slot >= CHARACTER_SLOTS) {
        return false;
    }
    pending_slots.slots[slot] = 1;
    character_item_clear(&units[0], slot);
    if (item < ITEM_NONE) {
        character_item_set(&units[0], slot, item);
        unsigned char span;
        if (slot > SLOT_ITEM_OWN_SPAN_LAST) {
            span = SLOT_ITEM_SHARED_SPAN;
        } else {
            span = slot;
        }
        FileAddress low =
            (FileAddress)loaded_files[LOADED_SLOT_ITEM_FILES + span].data;
        FileAddress high =
            (FileAddress)loaded_files[LOADED_SLOT_ITEM_FILES + 1 + span].data;
        file_blocks_set_kept_in_range(low, high, 0);
        load_queue_unload_range(low, high);
        file_list_clear(&load_list);
        load_list_add_item(item);
        load_list_add_item_motion(item);
        load_queue_list_at(low, high);
    }
    return true;
}

bool player_slots_check(void)
{
    int given = 0;
    if (units[0].family != UNIT_CHARACTER) {
        return false;
    }
    CharacterInfo *info = &character_infos[units[0].record];
    if (!info->in_use) {
        return false;
    }
    if (load_queue_busy_inline()) {
        return true;
    }
    // preserve any pending load list while checking slot files
    load_list_kept = load_list;
    int slot;
    for (slot = 0; slot < CHARACTER_SLOTS; slot++) {
        unsigned short item = info->slot_items[slot];
        if (item == ITEM_NONE) {
            continue;
        }
        file_list_clear(&load_list);
        file_list_add_kind_row(&load_list, UNIT_ITEM, item, ROW_CHOSEN);
        unsigned short file = data_item_motion_file(item);
        if (file != FILE_KEY_NONE) {
            file_list_add(&load_list, file, 0);
        }
        if (!file_list_is_resident(0, 0, &load_list, FILE_KEY_NONE, 1)) {
            // @hack spelling: reread the slot instead of reusing item
            unsigned short taken = info->slot_items[slot];
            character_item_clear(&units[0], slot);
            character_item_set(&units[0], slot, taken);
            unsigned char span =
                slot <= SLOT_ITEM_OWN_SPAN_LAST ? slot : SLOT_ITEM_SHARED_SPAN;
            FileAddress low =
                (FileAddress)loaded_files[LOADED_SLOT_ITEM_FILES + span].data;
            FileAddress high =
                (FileAddress)loaded_files[LOADED_SLOT_ITEM_FILES + 1 + span]
                    .data;
            file_blocks_set_kept_in_range(low, high, 0);
            load_queue_unload_range(low, high);
            load_queue_list_at(low, high);
            pending_slots.slots[slot] = 1;
            break;
        }
    }
    load_list = load_list_kept;
    file_list_clear(&load_list_kept);
    if (slot < CHARACTER_SLOTS) {
        return true;
    }
    for (int i = 0; i < CHARACTER_SLOTS; i++) {
        if (pending_slots.slots[i] == 1) {
            character_slot_equip(&units[0], i, info->slot_items[i]);
            player_slot_block_set(i, info->slot_items[i]);
            given = 1;
        }
        pending_slots.slots[i] = 0;
    }
    // @hack redundant: the loop already cleared every slot
    memset(pending_slots.slots, 0, sizeof(pending_slots.slots));
    if (given) {
        unsigned short move = unit_class_first_move_allowed(&units[0]);
        units[0].start_move = move;
        if (move != MOVE_NONE) {
            character_items_equip(0);
        }
        unit_trail_cloths_and_effects_reset(0);
    }
    return false;
}
