// the inventory and shop list items in item order. when item_inventory_list
// (item/table.h) assigns no list, item_category decides. a slot list holds the
// items the player can equip in that slot
#ifndef MENU_INVENTORY_LISTS_H
#define MENU_INVENTORY_LISTS_H

// the most items a list holds
#ifdef NGB_ARM64
// room for every entry of the inventory and the two items listed with none
// held, and an empty place at any other row that a MenuLevel can hold
#define INVENTORY_LIST_SIZE 256
#else
#define INVENTORY_LIST_SIZE 64
#endif

#define INVENTORY_LEVEL_NONE 0xff // the level of an item without levels
#define INVENTORY_VALUE_NONE -1 // the price of an item that can't rise
#define INVENTORY_FLAG_HELD 0xff // in a list's flags: the item is held

// what a list's marks say of the item at each place
#define INVENTORY_MARK_EMPTY 1 // none: the place is past the list's count
#define INVENTORY_MARK_LISTED 2
// mark the equipped item or the map of the player's current area
#define INVENTORY_MARK_READY 3
#define INVENTORY_MARK_NOT_USED 6 // an item of ITEM_CATEGORY_NOT_USED

// empty every list's places. the counts and inventory_leveled_levels stay
void inventory_lists_clear(void);
// fill the lists from the saved game's inventory, and set their counts. call
// inventory_lists_clear first, since only the places in use are written
void inventory_lists_build(void);
// return 1 if item id can't rise past its level now, and 0 if it can or has no
// limit. in the live story's maps the limit is a cap, from the list that
// menu_request_value picks. elsewhere it is the chapter from which the item may
// rise past that level
int item_level_held_back(unsigned short id);

// INVENTORY_LIST_SLOT_0
extern unsigned short inventory_slot_0_ids[INVENTORY_LIST_SIZE];
extern unsigned char inventory_slot_0_marks[INVENTORY_LIST_SIZE];
extern unsigned char inventory_slot_0_levels[INVENTORY_LIST_SIZE];
// what the shop upgrades: the items of INVENTORY_LIST_SLOT_0 that have levels.
// ITEM_SKATA and ITEM_BOKUX are listed too, and ITEM_KOKU never is. the values
// are the prices of the next levels. ITEM_BOKUX has no level and no price
extern unsigned short inventory_leveled_ids[INVENTORY_LIST_SIZE];
extern unsigned char inventory_leveled_marks[INVENTORY_LIST_SIZE];
extern unsigned char inventory_leveled_levels[INVENTORY_LIST_SIZE];
extern int inventory_leveled_values[INVENTORY_LIST_SIZE];
extern unsigned short inventory_leveled_count;
// INVENTORY_LIST_SLOT_1. once its event flag is set, ITEM_EX_SYURI or
// ITEM_SMOKEBOM is listed even with none held. its entry in
// inventory_slot_1_flags is then 0
extern unsigned short inventory_slot_1_ids[INVENTORY_LIST_SIZE];
extern unsigned char inventory_slot_1_marks[INVENTORY_LIST_SIZE];
extern unsigned char inventory_slot_1_flags[INVENTORY_LIST_SIZE];
// INVENTORY_LIST_SLOT_2
extern unsigned short inventory_slot_2_ids[INVENTORY_LIST_SIZE];
extern unsigned char inventory_slot_2_marks[INVENTORY_LIST_SIZE];
extern unsigned char inventory_slot_2_levels[INVENTORY_LIST_SIZE];
extern unsigned short inventory_slot_2_count;
// INVENTORY_LIST_SLOT_7
extern unsigned short inventory_slot_7_ids[INVENTORY_LIST_SIZE];
extern unsigned char inventory_slot_7_marks[INVENTORY_LIST_SIZE];
extern unsigned char inventory_slot_7_flags[INVENTORY_LIST_SIZE];
// INVENTORY_LIST_USABLE
extern unsigned short inventory_usable_ids[INVENTORY_LIST_SIZE];
extern unsigned char inventory_usable_marks[INVENTORY_LIST_SIZE];
extern unsigned char inventory_usable_held[INVENTORY_LIST_SIZE]; // counts
extern unsigned short inventory_usable_count;
// ITEM_CATEGORY_WORD_LIST: the maps
extern unsigned short inventory_map_ids[INVENTORY_LIST_SIZE];
extern unsigned char inventory_map_marks[INVENTORY_LIST_SIZE];
extern unsigned short inventory_map_count;
// the words of the map item that is open, each the index of a map picture
extern unsigned short *inventory_map_words;
extern unsigned short inventory_map_word_count;
// ITEM_CATEGORY_DESCRIBED
extern unsigned short inventory_described_ids[INVENTORY_LIST_SIZE];
extern unsigned char inventory_described_marks[INVENTORY_LIST_SIZE];
extern unsigned short inventory_described_count;

// menu/level_state.c defines these in C
#ifdef __cplusplus
extern "C" {
#endif
extern unsigned short inventory_slot_7_count;
extern unsigned short inventory_slot_0_count;
extern unsigned short inventory_slot_1_count;
#ifdef __cplusplus
}
#endif

// how many ITEM_NIN_UP inventory_lists_build found. inventory_open clears it,
// and nothing reads it
extern unsigned char inventory_nin_up_count;

#endif
