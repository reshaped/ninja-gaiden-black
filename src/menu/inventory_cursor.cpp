// where the cursor of an inventory list goes as the list opens

#include "game/play.h"
#include "item/table.h"
#include "menu/inventory.h"
#include "menu/inventory_lists.h"
#include "menu/level.h"
#include "menu/request.h"

// the rows shown above the cursor, as far as the list allows
#define ROWS_ABOVE_CURSOR 3
#define USABLE_ROWS_ABOVE_CURSOR 2

// inventory_maps_open_at_word sets it to 0.8
float unread_da3d40;

unsigned char inventory_equip_cursor_to_ready(unsigned char list)
{
    unsigned char row = 0;
    unsigned char first;
    unsigned short i;
    unsigned short count;
    unsigned char *marks;
    if (list == EQUIP_WEAPONS) {
        count = inventory_slot_0_count;
        marks = inventory_slot_0_marks;
    } else if (list == EQUIP_PROJECTILES) {
        count = inventory_slot_1_count;
        marks = inventory_slot_1_marks;
    } else {
        count = inventory_slot_7_count;
        marks = inventory_slot_7_marks;
    }
    for (i = 0; count > i; i++) {
        if (marks[i] == INVENTORY_MARK_READY) {
            row = i;
            break;
        }
    }
    menu_levels.levels[1].item = list;
    menu_levels.levels[1].item_before = list;
    menu_levels.levels[1].row = row;
    menu_levels.levels[1].row_before = row;
    // on a short list, subtracting the page size makes first wrap. only lists
    // longer than one page use first when drawing
    first = 0;
    if (row > ROWS_ABOVE_CURSOR) {
        first = row - ROWS_ABOVE_CURSOR;
    }
    if (count - INVENTORY_ROWS_SHOWN < first) {
        first = count - INVENTORY_ROWS_SHOWN;
    }
    menu_levels.levels[1].first_row = first;
    kept_equip_list = list;
    return row;
}

unsigned char inventory_ninpo_cursor_to_ready(void)
{
    int count = inventory_slot_2_count;
    unsigned char row = 0;
    for (int i = 0; count > i; i++) {
        if (inventory_slot_2_marks[i] == INVENTORY_MARK_READY) {
            row = i;
            break;
        }
    }
    menu_levels.levels[1].row = row;
    menu_levels.levels[1].row_before = row;
    unsigned char first = 0;
    if (row > ROWS_ABOVE_CURSOR) {
        first = row - ROWS_ABOVE_CURSOR;
    }
    if (count - INVENTORY_ROWS_SHOWN < first) {
        first = inventory_slot_2_count - INVENTORY_ROWS_SHOWN;
    }
    menu_levels.levels[1].first_row = first;
    return row;
}

unsigned char inventory_sublist_cursor_to_ready(void)
{
    unsigned char row = 0;
    for (int i = 0; inventory_slot_0_count > i; i++) {
        if (inventory_slot_0_marks[i] == INVENTORY_MARK_READY) {
            row = i;
            break;
        }
    }
    menu_levels.levels[1].row = row;
    menu_levels.levels[1].row_before = row;
    unsigned char first = 0;
    if (row > USABLE_ROWS_ABOVE_CURSOR) {
        first = row - USABLE_ROWS_ABOVE_CURSOR;
    }
    if (inventory_slot_0_count - INVENTORY_USABLE_ROWS_SHOWN < first) {
        first = inventory_slot_0_count - INVENTORY_USABLE_ROWS_SHOWN;
    }
    menu_levels.levels[1].first_row = first;
    return row;
}

unsigned char inventory_usable_cursor_restore(void)
{
    unsigned char row = 0;
    if (inventory_usable_count > inventory_usable_kept_row) {
        row = inventory_usable_kept_row;
    }
    int count = inventory_usable_count;
    for (int i = 0; count > i; i++) {
        if (inventory_usable_kept_id == inventory_usable_ids[i]) {
            row = i;
            break;
        }
    }
    int wide_row = row;
    // @bug logic: this keeps a described item, which the usable list never
    // holds. the next restore goes by the row, unless inventory_row_spend has
    // kept a usable item since
    inventory_usable_kept_id = inventory_described_ids[wide_row];
    menu_levels.levels[1].row = row;
    menu_levels.levels[1].row_before = row;
    inventory_usable_kept_row = row;
    unsigned char first = 0;
    if (wide_row > USABLE_ROWS_ABOVE_CURSOR) {
        first = row - USABLE_ROWS_ABOVE_CURSOR;
    }
    if (count - INVENTORY_USABLE_ROWS_SHOWN < first) {
        first = inventory_usable_count - INVENTORY_USABLE_ROWS_SHOWN;
    }
    menu_levels.levels[1].first_row = first;
    return row;
}

unsigned char inventory_cards_cursor_restore(unsigned char list)
{
    unsigned char row = 0;
    if (list == CARDS_ITEMS) {
        if (inventory_described_count > inventory_described_kept_row) {
            row = inventory_described_kept_row;
        }
        for (unsigned short i = 0; inventory_described_count > i; i++) {
            if (inventory_described_kept_id == inventory_described_ids[i]) {
                row = i;
                break;
            }
        }
        int wide_row = row;
        inventory_described_kept_id = inventory_described_ids[wide_row];
        inventory_described_kept_row = row;
        menu_levels.levels[1].row = row;
        menu_levels.levels[1].row_before = row;
        unsigned char first = 0;
        if (wide_row > ROWS_ABOVE_CURSOR) {
            first = row - ROWS_ABOVE_CURSOR;
        }
        if (inventory_described_count - INVENTORY_ROWS_SHOWN < first) {
            first = inventory_described_count - INVENTORY_ROWS_SHOWN;
        }
        menu_levels.levels[1].first_row = first;
    }
    menu_levels.levels[1].item = list;
    menu_levels.levels[1].item_before = list;
    inventory_cards_kept_list = list;
    return row;
}

int inventory_maps_scroll_to_word(unsigned short word)
{
    int found = -1;
    if (word == ITEM_WORD_NONE) {
        word = mark_box_current;
    }
    unsigned short item = item_with_word(word);
    // @bug logic: with no word and no mark box, item is ITEM_NONE. the search
    // runs on into the unused rows, which all hold ITEM_NONE, and finds the
    // first
    int row = 0;
    for (int i = 0; i < INVENTORY_LIST_SIZE; i++) {
        if (item == inventory_map_ids[i]) {
            found = row;
            break;
        }
        row++;
    }
    unsigned char first = 0;
    if (found > ROWS_ABOVE_CURSOR) {
        first = found - ROWS_ABOVE_CURSOR;
    }
    // @bug logic: the test takes the usable list's count, where
    // inventory_map_count belongs. with few usable items, the first row shown
    // can stand below the map found
    if (inventory_usable_count - INVENTORY_ROWS_SHOWN < first) {
        first = inventory_map_count - INVENTORY_ROWS_SHOWN;
    }
    menu_levels.levels[1].first_row = first;
    return found;
}

void inventory_maps_open_at_word(unsigned short word)
{
    if (word == ITEM_WORD_NONE) {
        return;
    }
    unsigned short item = inventory_map_ids[menu_levels.levels[1].row];
    menu_levels.levels[0].flags |= MENU_LEVEL_CURSOR_STILL;
    menu_levels.levels[1].state = INVENTORY_MAP_SHOWN;
    menu_levels.levels[1].state_before = 0;
    menu_levels.levels[1].page_value = 0;
    menu_levels.levels[1].page_value_before = 0;
    unsigned short count = item_word_list(item)->count;
    inventory_map_word_count = count;
    unsigned short *words = item_words(item);
    inventory_map_words = words;
    unread_da3d40 = 0.8F;
    for (int i = 0; i < count; i++) {
        if (word == words[i]) {
            menu_levels.levels[1].page_value = i;
            menu_levels.levels[1].page_value_before = i;
        }
    }
}

int inventory_described_scroll_to_id(unsigned short id)
{
    int found = -1;
    if (id != ITEM_NONE) {
        int row = 0;
        for (int i = 0; i < INVENTORY_LIST_SIZE; i++) {
            if (id == inventory_described_ids[i]) {
                found = row;
                break;
            }
            row++;
        }
        unsigned char first = 0;
        if (found > USABLE_ROWS_ABOVE_CURSOR) {
            first = found - USABLE_ROWS_ABOVE_CURSOR;
        }
        // @bug logic: the test takes tab 2's count and rows, where
        // inventory_described_count and INVENTORY_ROWS_SHOWN belong. with few
        // usable items, the first row shown can stand below the item found
        if (inventory_usable_count - INVENTORY_USABLE_ROWS_SHOWN < first) {
            first = inventory_described_count - INVENTORY_USABLE_ROWS_SHOWN;
        }
        menu_levels.levels[1].first_row = first;
    }
    return found;
}
