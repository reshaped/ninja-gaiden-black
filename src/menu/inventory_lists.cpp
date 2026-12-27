// builds the inventory's lists, sorts them in item order and limits the levels
// an item may rise to

#include "character/info.h"
#include "game/chapter.h"
#include "game/data_file.h"
#include "game/play.h"
#include "game/world.h"
#include "item/inventory.h"
#include "item/level.h"
#include "item/table.h"
#include "map/ids.h"
#include "map/map.h"
#include "menu/inventory_lists.h"
#include "menu/request.h"
#include "menu/shop.h"
#include "save/saved_game.h"
#include "unit/unit.h"

// an item's record in LEVEL_CHAPTERS_SECTION. ITEM_NONE ends the records
struct LevelChapters {
    unsigned short item;
    char pad_2[2];
    // offset in the data file to one int per item level, giving the chapter
    // from which the item may rise past that level
    int chapters;
};

void ids_sort_by_item_order(int count, unsigned short *ids,
                            unsigned char *marks, unsigned char *bytes,
                            int *values);

// item_has_levels_inline, but id is copied first
static inline int item_has_levels_by_copy(unsigned short id)
{
    // @hack redundant: a one-pass loop copies id into key for item_for(key).
    // item_for(id) takes the value directly
    unsigned short key = 0;
    for (unsigned j = 0; j < 1; j++) {
        key |= id;
    }
    Item *item = item_for(key);
    return item &&
           (item->base != 0 || item->limit != 0 || item->next != ITEM_NONE);
}

// the place of item id in the lists' order, or 0 for an id with no entry
static inline unsigned char item_order(int id)
{
    unsigned char order;
    Item *item = item_for(id);
    if (!item) {
        order = 0;
    } else {
        order = item->order;
    }
    return order;
}

unsigned char inventory_slot_0_marks[INVENTORY_LIST_SIZE];

unsigned short inventory_slot_1_ids[INVENTORY_LIST_SIZE];

unsigned char inventory_slot_0_levels[INVENTORY_LIST_SIZE];

unsigned char inventory_usable_held[INVENTORY_LIST_SIZE];

unsigned short inventory_usable_ids[INVENTORY_LIST_SIZE];

unsigned short inventory_map_count;

int inventory_leveled_values[INVENTORY_LIST_SIZE];

unsigned char inventory_slot_7_flags[INVENTORY_LIST_SIZE];

unsigned short inventory_slot_2_count;

unsigned short inventory_map_ids[INVENTORY_LIST_SIZE];

unsigned short inventory_slot_0_ids[INVENTORY_LIST_SIZE];

unsigned char inventory_leveled_marks[INVENTORY_LIST_SIZE];

unsigned char inventory_slot_1_flags[INVENTORY_LIST_SIZE];

unsigned short inventory_usable_count;

unsigned char inventory_slot_1_marks[INVENTORY_LIST_SIZE];

unsigned char inventory_described_marks[INVENTORY_LIST_SIZE];

unsigned short inventory_described_count;

unsigned short inventory_slot_2_ids[INVENTORY_LIST_SIZE];

unsigned short inventory_leveled_count;

unsigned char inventory_usable_marks[INVENTORY_LIST_SIZE];

unsigned char inventory_map_marks[INVENTORY_LIST_SIZE];

unsigned short inventory_described_ids[INVENTORY_LIST_SIZE];

unsigned char inventory_slot_2_levels[INVENTORY_LIST_SIZE];

unsigned char inventory_slot_2_marks[INVENTORY_LIST_SIZE];

unsigned short *inventory_map_words;

unsigned char inventory_nin_up_count;

unsigned short inventory_slot_7_ids[INVENTORY_LIST_SIZE];

unsigned char inventory_slot_7_marks[INVENTORY_LIST_SIZE];

unsigned short inventory_leveled_ids[INVENTORY_LIST_SIZE];

unsigned char inventory_leveled_levels[INVENTORY_LIST_SIZE];

unsigned short inventory_map_word_count;

void inventory_lists_clear(void)
{
    for (int i = 0; i < INVENTORY_LIST_SIZE; i++) {
        inventory_slot_0_ids[i] = ITEM_NONE;
        inventory_slot_1_ids[i] = ITEM_NONE;
        inventory_slot_7_ids[i] = ITEM_NONE;
        inventory_usable_ids[i] = ITEM_NONE;
        inventory_slot_2_ids[i] = ITEM_NONE;
        inventory_described_ids[i] = ITEM_NONE;
        inventory_map_ids[i] = ITEM_NONE;
        inventory_slot_0_marks[i] = INVENTORY_MARK_EMPTY;
        inventory_slot_1_marks[i] = INVENTORY_MARK_EMPTY;
        inventory_slot_7_marks[i] = INVENTORY_MARK_EMPTY;
        inventory_usable_marks[i] = INVENTORY_MARK_EMPTY;
        inventory_slot_2_marks[i] = INVENTORY_MARK_EMPTY;
        inventory_described_marks[i] = INVENTORY_MARK_EMPTY;
        inventory_map_marks[i] = INVENTORY_MARK_EMPTY;
        inventory_slot_0_levels[i] = INVENTORY_LEVEL_NONE;
        inventory_slot_1_flags[i] = 0;
        inventory_slot_7_flags[i] = 0;
        inventory_usable_held[i] = 0;
        inventory_slot_2_levels[i] = INVENTORY_LEVEL_NONE;
        inventory_leveled_values[i] = INVENTORY_VALUE_NONE;
        inventory_leveled_ids[i] = ITEM_NONE;
        inventory_leveled_marks[i] = INVENTORY_MARK_EMPTY;
    }
}

void inventory_lists_build(void)
{
    unsigned short map_item = item_with_word(mark_box_current);
    int slot_1_count = 0;
    int slot_2_count = 0;
    int described_count = 0;
    int map_count = 0;
    int leveled_count = 0;
    int slot_7_count = 0;
    int slot_0_count = 0;
    int usable_count = 0;
    int ex_syuri_held = 0;
    int smokebom_held = 0;
    for (int i = 0; i < INVENTORY_ENTRIES; i++) {
        InventoryEntry *entry = &saved_game.inventory[i];
        if (entry->count == 0) {
            continue;
        }
        unsigned short id = entry->item;
        if (id == ITEM_NIN_UP) {
            inventory_nin_up_count = entry->count;
        }
        char list = item_inventory_list_inline(id);
        if (list == INVENTORY_LIST_SLOT_0) {
            inventory_slot_0_ids[slot_0_count] = id;
            if (character_infos[units[0].record].slot_items[0] != id) {
                inventory_slot_0_marks[slot_0_count] = INVENTORY_MARK_LISTED;
            } else {
                inventory_slot_0_marks[slot_0_count] = INVENTORY_MARK_READY;
            }
            int leveled = 0;
            if (item_has_levels_by_copy(id) || id == ITEM_SKATA ||
                id == ITEM_BOKUX) {
                leveled = 1;
            }
            if (id != ITEM_KOKU && leveled) {
                // ITEM_BOKUX keeps INVENTORY_LEVEL_NONE and
                // INVENTORY_VALUE_NONE, as inventory_lists_clear left them
                if (id != ITEM_BOKUX) {
                    unsigned char level = item_level(id);
                    inventory_slot_0_levels[slot_0_count] = level;
                    if (item_chain_top_level(id) > level) {
                        inventory_leveled_values[leveled_count] =
                            item_value_at_level(id, level);
                    }
                }
                inventory_leveled_marks[leveled_count] =
                    inventory_slot_0_marks[slot_0_count];
                inventory_leveled_ids[leveled_count] = id;
                inventory_leveled_levels[leveled_count] =
                    inventory_slot_0_levels[slot_0_count];
                leveled_count++;
            }
            slot_0_count++;
        } else if (list == INVENTORY_LIST_SLOT_1) {
            inventory_slot_1_ids[slot_1_count] = id;
            inventory_slot_1_marks[slot_1_count] =
                character_infos[units[0].record].slot_items[1] == id
                    ? INVENTORY_MARK_READY
                    : INVENTORY_MARK_LISTED;
            if (id == ITEM_EX_SYURI) {
                ex_syuri_held = 1;
            }
            if (entry->item == ITEM_SMOKEBOM) {
                smokebom_held = 1;
            }
            inventory_slot_1_flags[slot_1_count] = INVENTORY_FLAG_HELD;
            slot_1_count++;
        } else if (list == INVENTORY_LIST_SLOT_2) {
            inventory_slot_2_ids[slot_2_count] = id;
            inventory_slot_2_marks[slot_2_count] =
                character_infos[units[0].record].slot_items[2] == id
                    ? INVENTORY_MARK_READY
                    : INVENTORY_MARK_LISTED;
            if (item_has_levels(id)) {
                inventory_slot_2_levels[slot_2_count] = item_level(id);
            }
            slot_2_count++;
        } else if (list == INVENTORY_LIST_SLOT_7) {
            inventory_slot_7_ids[slot_7_count] = id;
            inventory_slot_7_marks[slot_7_count] =
                character_infos[units[0].record].slot_items[7] == id
                    ? INVENTORY_MARK_READY
                    : INVENTORY_MARK_LISTED;
            inventory_slot_7_flags[slot_7_count] = INVENTORY_FLAG_HELD;
            slot_7_count++;
        } else if (list == INVENTORY_LIST_USABLE) {
            inventory_usable_ids[usable_count] = saved_game.inventory[i].item;
            // @hack spelling: writes the mark twice for ITEM_CATEGORY_NOT_USED.
            // a single conditional can choose the mark once
            inventory_usable_marks[usable_count] = INVENTORY_MARK_LISTED;
            inventory_usable_held[usable_count] = entry->count;
            if (item_category(saved_game.inventory[i].item) ==
                ITEM_CATEGORY_NOT_USED) {
                inventory_usable_marks[usable_count] = INVENTORY_MARK_NOT_USED;
            }
            usable_count++;
        } else {
            char category = item_category(id);
            if (category == ITEM_CATEGORY_WORD_LIST) {
                inventory_map_ids[map_count] = saved_game.inventory[i].item;
                inventory_map_marks[map_count] =
                    map_item == saved_game.inventory[i].item
                        ? INVENTORY_MARK_READY
                        : INVENTORY_MARK_LISTED;
                map_count++;
            } else if (category == ITEM_CATEGORY_DESCRIBED) {
                inventory_described_ids[described_count] = id;
                inventory_described_marks[described_count] =
                    INVENTORY_MARK_LISTED;
                described_count++;
            }
        }
    }
    if (!ex_syuri_held && saved_game.event_flags[EVENT_FLAG_EX_SYURI]) {
        inventory_slot_1_ids[slot_1_count] = ITEM_EX_SYURI;
        inventory_slot_1_marks[slot_1_count] =
            character_infos[units[0].record].slot_items[1] == ITEM_EX_SYURI
                ? INVENTORY_MARK_READY
                : INVENTORY_MARK_LISTED;
        inventory_slot_1_flags[slot_1_count] = 0;
        slot_1_count++;
    }
    if (!smokebom_held && saved_game.event_flags[EVENT_FLAG_SMOKEBOM]) {
        inventory_slot_1_ids[slot_1_count] = ITEM_SMOKEBOM;
        inventory_slot_1_marks[slot_1_count] =
            character_infos[units[0].record].slot_items[1] == ITEM_SMOKEBOM
                ? INVENTORY_MARK_READY
                : INVENTORY_MARK_LISTED;
        inventory_slot_1_flags[slot_1_count] = 0;
        slot_1_count++;
    }
    inventory_slot_0_count = slot_0_count;
    inventory_slot_1_count = slot_1_count;
    inventory_described_count = described_count;
    inventory_slot_7_count = slot_7_count;
    inventory_usable_count = usable_count;
    inventory_slot_2_count = slot_2_count;
    inventory_map_count = map_count;
    inventory_leveled_count = leveled_count;
    ids_sort_by_item_order(inventory_slot_0_count, inventory_slot_0_ids,
                           inventory_slot_0_marks, inventory_slot_0_levels, 0);
    ids_sort_by_item_order(inventory_slot_1_count, inventory_slot_1_ids,
                           inventory_slot_1_marks, inventory_slot_1_flags, 0);
    ids_sort_by_item_order(inventory_slot_7_count, inventory_slot_7_ids,
                           inventory_slot_7_marks, inventory_slot_7_flags, 0);
    ids_sort_by_item_order(inventory_usable_count, inventory_usable_ids,
                           inventory_usable_marks, inventory_usable_held, 0);
    ids_sort_by_item_order(inventory_slot_2_count, inventory_slot_2_ids,
                           inventory_slot_2_marks, inventory_slot_2_levels, 0);
    ids_sort_by_item_order(inventory_described_count, inventory_described_ids,
                           inventory_described_marks, 0, 0);
    ids_sort_by_item_order(inventory_map_count, inventory_map_ids,
                           inventory_map_marks, 0, 0);
    ids_sort_by_item_order(inventory_leveled_count, inventory_leveled_ids,
                           inventory_leveled_marks, inventory_leveled_levels,
                           inventory_leveled_values);
}

int item_level_held_back(unsigned short id)
{
    int result = 0;
    int level = item_level(id);
    if (map_current >= MAP_LIVE_STORY_00 && map_current <= MAP_LIVE_STORY_03) {
        DataFile *data = DATA_FILE;
        int *lists = (int *)data_file_section(LIVE_STORY_LISTS_SECTION);
        LiveStoryList *list =
            (LiveStoryList *)((char *)data + lists[menu_request_value]);
        WordPair *cap = (WordPair *)((char *)data + list->caps);
        while (cap->key != ITEM_NONE) {
            if (id == cap->key) {
                if (level >= cap->value) {
                    result = 1;
                }
                break;
            }
            cap++;
        }
    } else {
        DataFile *data = DATA_FILE;
        LevelChapters *entry =
            (LevelChapters *)data_file_section(LEVEL_CHAPTERS_SECTION);
        while (entry->item != ITEM_NONE) {
            if (id == entry->item) {
                int *chapters = (int *)((char *)data + entry->chapters);
                if (chapter_current < chapters[level]) {
                    result = 1;
                }
                break;
            }
            entry++;
        }
    }
    return result;
}

// sort ids in item order, and swap the other arrays that aren't null along with
// it. bytes holds the list's levels, flags or counts. a null ids sorts
// nothing
void ids_sort_by_item_order(int count, unsigned short *ids,
                            unsigned char *marks, unsigned char *bytes,
                            int *values)
{
    if (!ids) {
        return;
    }
    for (int i = 0; i < count; i++) {
        unsigned char least = item_order(ids[i]);
        for (int j = i; count > j; j++) {
            unsigned short id = ids[j];
            unsigned char order = item_order(id);
            if (least > order) {
                least = order;
                unsigned short swapped_id = ids[i];
                ids[i] = id;
                ids[j] = swapped_id;
                if (marks) {
                    unsigned char mark = marks[i];
                    marks[i] = marks[j];
                    marks[j] = mark;
                }
                if (bytes) {
                    unsigned char byte = bytes[i];
                    bytes[i] = bytes[j];
                    bytes[j] = byte;
                }
                if (values) {
                    int value = values[i];
                    values[i] = values[j];
                    values[j] = value;
                }
            }
        }
    }
}
