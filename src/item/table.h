// item IDs index LOADED_ITEM_TABLE and double as unit kinds
#ifndef ITEM_TABLE_H
#define ITEM_TABLE_H
#include "file/loaded.h"
#include "unit/kinds.h"

#define ITEM_NONE 0xffff

// player-owned items consume one copy from inventory. skip the point cost even
// when the count is zero
#define ITEM_STOCKED 0x01
// try to deduct Item.cost points from the owner on a spending move
#define ITEM_COSTED 0x02
// look up damage and strike index by move
#define ITEM_DAMAGE_BY_MOVE 0x04
// exclude items carried by their owner from the owner's limit
#define ITEM_CARRIED_UNCOUNTED 0x40
// apply ItemParameters.owner_limit separately to each owner
#define ITEM_OWNER_LIMITED 0x80

// Item.category. some categories are known only by how they hit or attach
// like an arrow, this item aims at a body part before it attaches
#define ITEM_CATEGORY_PART_ATTACH 1
#define ITEM_CATEGORY_DOWNWARD_02 2
#define ITEM_CATEGORY_PLAYER_STRIKE 9 // objects check the item's first owner
#define ITEM_CATEGORY_LIGHT_ZONE_HIT 0x0f
#define ITEM_CATEGORY_BOW 0x10 // the first item in the list is an arrow
#define ITEM_CATEGORY_ARW 0x11
// the carrier can find a partner through this item's contacts
#define ITEM_CATEGORY_PAIRING 0x12
// all attachment answers lead to SINGLE_ATTACH_MOVE
#define ITEM_CATEGORY_SINGLE_ATTACH 0x13
#define ITEM_CATEGORY_DOWNWARD_15 0x15 // the rod group excludes ITEM_BOKUX
#define ITEM_CATEGORY_ROD_GROUP_EXTRA 0x16
#define ITEM_CATEGORY_NO_PAUSE_17 0x17
#define ITEM_CATEGORY_NO_PAUSE_18 0x18 // move 12 passes the category test

// when the player is the first owner, these items block pause and
// units_filter_action_open skips the player
#define ITEM_CATEGORY_BLOCKS_PAUSE(category)                                   \
    ((category) == ITEM_CATEGORY_ROD_GROUP_EXTRA ||                            \
     (category) == ITEM_CATEGORY_NO_PAUSE_17 ||                                \
     (category) == ITEM_CATEGORY_NO_PAUSE_18)

// the inventory asks for confirmation but never uses the item
#define ITEM_CATEGORY_NOT_USED 0x19
#define ITEM_CATEGORY_WORD_LIST 0x1a // data_offset points to an ItemWordList
#define ITEM_CATEGORY_DESCRIBED 0x1b // see tab 3 in the inventory

// component is independent of category. both values below extend the guard
// window after a chain. names follow touch_candidates_add_objects
#define ITEM_COMPONENT_CHECK_BOKUX 2
#define ITEM_COMPONENT_CHECK_SLOT 13

// Item.inventory_list. INVENTORY_LIST_SLOT_n is for the player's slot n
#define INVENTORY_LIST_SLOT_0 1
#define INVENTORY_LIST_SLOT_1 2
#define INVENTORY_LIST_SLOT_2 3
#define INVENTORY_LIST_SLOT_7 4
#define INVENTORY_LIST_USABLE 5 // consumables

#define ITEM_COUNT_UNLIMITED 0xff

// offsets start at the item table. zero means absent
typedef struct Item {
    int unk_0;
    // related item IDs, terminated by ITEM_NONE. characters carry the first
    // two alongside this item
    int list_offset;
    unsigned char category; // index into the category table
    char unk_9[2];
    // zero keeps the item in a missing or unreachable room
    unsigned char room_rebind;
    // nonzero counts toward ITEM_COUNTED_UNITS. only 1 and 3 enforce the cap
    unsigned char count_kind;
    char inventory_list; // slot list or INVENTORY_LIST_USABLE
    char pad_e[2];
    int data_offset; // ItemUse array or ItemWordList
    int levels_offset; // an int for each level
    unsigned short component;
    // shared ID for character checks, such as ITEM_HAND for bare hands
    unsigned short class_id;
    unsigned char flags;
    unsigned char has_uses; // zero disables ItemUse effects
    unsigned char base; // lowest level
    unsigned char limit; // highest level
    // character_slot_value starts at [0] and adds [1] per level above base
    char level_value[2];
    unsigned short next; // upgrade past limit, or ITEM_NONE
    unsigned char count_limit; // inventory cap
    unsigned char cost; // points charged by ITEM_COSTED
    unsigned char order; // menu sort key
} Item;

// ITEM_CATEGORY_WORD_LIST stores count words at an offset from the item table
typedef struct ItemWordList {
    unsigned short count;
    char pad_2[2];
    int words_offset;
} ItemWordList;

#define ITEM_WORD_NONE 0xffff

extern int item_count; // includes extra rows from the data file

// requires id below item_count. a zero offset leaves a hole in the table
inline Item *item_at(int id)
{
    int *offsets = (int *)loaded_files[LOADED_ITEM_TABLE].data;
    int offset = offsets[id];
    if (!offset) {
        return 0;
    }
    return (Item *)((char *)offsets + offset);
}

// return null for a missing entry or an ID at or above item_count
inline Item *item_for(int id)
{
    int *offsets;
    if (item_count <= id) {
        return 0;
    }
    offsets = (int *)loaded_files[LOADED_ITEM_TABLE].data;
    if (offsets[id] == 0) {
        return 0;
    }
    return (Item *)((char *)offsets + offsets[id]);
}

inline Item *item_for_one_exit(int id)
{
    Item *item;
    if (item_count <= id) {
        item = 0;
    } else {
        int *offsets = (int *)loaded_files[LOADED_ITEM_TABLE].data;
        int offset = offsets[id];
        item = 0;
        if (offset) {
            item = (Item *)((char *)offsets + offset);
        }
    }
    return item;
}

// related item IDs through ITEM_NONE, or null if there is no list
inline unsigned short *item_list(int id)
{
    unsigned short *list;
    Item *item = item_for(id);
    if (!item) {
        list = 0;
    } else {
        int offset = item->list_offset;
        list = 0;
        if (offset) {
            list = (unsigned short *)((char *)loaded_files[LOADED_ITEM_TABLE]
                                          .data +
                                      offset);
        }
    }
    return list;
}

// missing entries give ITEM_NONE for component and class ID, zero for the
// other fields
unsigned char item_category(unsigned short id);
char item_inventory_list(unsigned short id);
unsigned short item_component(unsigned short id);
unsigned short item_class_id(unsigned short id);
unsigned char item_count_limit(int id);

inline char item_inventory_list_inline(unsigned short id)
{
    char result = 0;
    // @hack redundant: id < ITEM_NONE, which item_count > id implies while
    // item_count is at most ITEM_NONE
    if (id < ITEM_NONE && item_count > id) {
        Item *item = item_at(id);
        if (item) {
            result = item->inventory_list;
        }
    }
    return result;
}

inline unsigned short item_component_inline(unsigned short id)
{
    unsigned short result = ITEM_NONE;
    Item *item = item_for(id);
    if (item) {
        result = item->component;
    }
    return result;
}

inline unsigned short item_class_id_inline(unsigned short id)
{
    unsigned short result = ITEM_NONE;
    Item *item = item_for(id);
    if (item) {
        result = item->class_id;
    }
    return result;
}

// both functions require a table entry except for ITEM_NONE, which
// returns false or zero
bool item_uses_stock(unsigned short id);
// zero unless ITEM_COSTED is set
unsigned char item_cost(unsigned short id);

// return null if the item has no data
void *item_data(int id);
// copy up to two related item IDs and return the number copied
int item_list_first_two(unsigned short id, unsigned short *to);

// both return null outside ITEM_CATEGORY_WORD_LIST or if the data is missing
ItemWordList *item_word_list(unsigned short id);
unsigned short *item_words(unsigned short id);
// return the first item containing word, or item_count if absent.
// ITEM_WORD_NONE returns ITEM_NONE
unsigned short item_with_word(int word);

#endif
