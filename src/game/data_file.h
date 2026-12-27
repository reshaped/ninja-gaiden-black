// offsets are relative to the start of the file. zero means absent
#ifndef GAME_DATA_FILE_H
#define GAME_DATA_FILE_H
#include "file/loaded.h"
#include "game/difficulty.h"

// null until loaded
#define DATA_FILE ((DataFile *)loaded_files[LOADED_DATA_FILE].data)

// last row in score_spans and result_bounds, after the chapter rows
#define DATA_WHOLE_GAME_ROW 16

// KIND_SCRIPT_SETUP and KIND_SCRIPT_ITEM each begin a command sequence.
// commands and operands are ints except for chances and scales, which are
// floats. CHAPTERS in a chapter operand allows every chapter
enum KindScriptCommand {
    KIND_SCRIPT_SETUP = (int)0x85000001,
    // run the following commands if the given slot holds the item. a slot index
    // of CHARACTER_SLOTS or higher accepts any slot
    KIND_SCRIPT_ITEM,
    KIND_SCRIPT_HEALTH, // health word index and maximum
    // health word index, chapter and 16 possible maxima. pick one at random
    KIND_SCRIPT_RANDOM_HEALTH,
    KIND_SCRIPT_POINTS, // maximum points
    // drop operands are chapter, quantity or scale, then probability
    KIND_SCRIPT_HEALTH_DROP,
    KIND_SCRIPT_HEALTH_DROP_SCALE,
    KIND_SCRIPT_POINTS_DROP,
    KIND_SCRIPT_POINTS_DROP_SCALE,
    KIND_SCRIPT_MONEY_DROP, // chapter, amount and probability
    KIND_SCRIPT_UNK_27A9,
    KIND_SCRIPT_SLOT_ITEM, // item for the next slot
    // set removed_at_once or fade_mode. ignore values >= DROPS_MODES
    KIND_SCRIPT_DROPS_REMOVED_AT_ONCE,
    KIND_SCRIPT_DROPS_FADE_MODE,
    KIND_SCRIPT_END
};

// family_rows_added uses this order, which differs from UnitFamily
#define ROWS_ADDED_CHARACTERS 0
#define ROWS_ADDED_ITEMS 1
#define ROWS_ADDED_OBJECTS 2

// offsets at the start of the data file
struct DataFile {
    int row_tables; // offsets indexed by FileRowTable
    int header; // DataHeader
    int online_levels; // OnlineLevels
    // offsets to int counts of extra rows beyond the fixed rows in file/rows.h.
    // index family_rows_added with ROWS_ADDED_ constants
    int map_rows_added;
    int stage_rows_added;
    int family_rows_added[3];
    char unk_20[0x14];
    int sections; // array of section offsets
};

// offsets relative to DATA_FILE
struct DataHeader {
    int player_set_files[2]; // one file per player_set in each list
    int item_level_files; // ItemLevelFiles terminated by ITEM_NONE
    // item and motion file in each WordPair. ITEM_NONE terminates the list
    int item_motion_files;
    int kind_scripts; // one script offset per character kind
    // three ints per entry. family, kind and offset to the list of carried
    // children. UNIT_NO_FAMILY terminates the list
    int children;
    // upper and lower rank bounds for each chapter and the whole game
    int score_spans;
    // map IDs with MapMemory, one word each, terminated by MAP_NONE.
    // CHAPTER_LINKS_ROW replaces entries 4 through 12
    int maps;
    int joins; // MapJoin array ending at from == MAP_NONE
    int links; // one DataLink list offset per chapter
    int score_amounts; // ScoreAmounts in score.cpp
    // pairs of ints giving the character kind and points per defeat.
    // the last kind is 0xffff
    int defeat_values;
    // one int per chapter and difficulty, plus a row for the whole game.
    // tables 0 and 1 give the times for zero and full bonus respectively.
    // table 2 gives the minimum defeat count for the full bonus
    int result_bounds[3];
    // pairs of ints giving map ID and slot key. MAP_NONE ends the list
    int map_keys;
};

// route from map through key. to == MAP_NONE ends the list
struct DataLink {
    unsigned short map;
    unsigned short key;
    // destination map ID, LINK_ action or MAP_IDS at the end of a mission
    unsigned short to;
    unsigned short stage; // entry stage or STAGE_ID_NONE
    unsigned short exit; // arrival exit or MAP_NONE
};

struct ItemLevelFiles {
    unsigned short item;
    unsigned char count;
    char pad_3;
    int files; // offset to count file IDs, one word each
};

struct OnlineLevels {
    unsigned int count;
    int entries; // offset to count OnlineLevel entries, or 0
};

struct OnlineLevel {
    unsigned short map;
    char pad_2[2];
    unsigned char difficulty;
    char pad_5[3];
};

struct WordPair {
    unsigned short key;
    unsigned short value;
};

// indices for data_file_section
#define SHOP_STOCK_COUNT_SECTION 0 // number of ShopStock entries (int)
#define SHOP_STOCK_SECTION 1 // ShopStock
// two lists of ShopStock indices per difficulty
#define SHOP_LISTS_SECTION 2
#define REWARD_COUNT_SECTION 3 // number of rewards (int)
#define REWARDS_SECTION 4
// earliest chapter for each item upgrade
#define LEVEL_CHAPTERS_SECTION 5
// LiveStoryList offsets indexed by menu_request_value
#define LIVE_STORY_LISTS_SECTION 6

// a new game copies kind, state and new_mark to saved_game.shop_stock
struct ShopStock {
    unsigned short item;
    unsigned char count; // units for sale or SHOP_LEFT_ENDLESS
    char pad_3;
    unsigned short kind; // see ShopStockState.kind
    char state; // SHOP_STOCK_ state or 0
    char unk_7;
    unsigned char new_mark;
    char pad_9[3];
    unsigned int prices[DIFFICULTIES];
};

// stock and upgrade limits for one live story map
struct LiveStoryList {
    int entries; // offset to count indices into saved_game.shop_stock
    unsigned short count;
    char pad_6[2];
    // offset to WordPair entries mapping items to maximum levels.
    // ITEM_NONE ends the list
    int caps;
};

// these lookups require a loaded data file

inline DataHeader *data_header(void)
{
    DataFile *data = DATA_FILE;
    return (DataHeader *)((char *)data + data->header);
}
// an absent list or index > count gives MAP_NONE for the map and DIFFICULTIES
// for the difficulty. index == count reads past the last level
unsigned short online_level_map(unsigned int index);
unsigned char online_level_difficulty(unsigned int index);

// @hack redundant: table cannot be null with the data file loaded
inline int *data_kind_script(unsigned short kind)
{
    DataFile *data = DATA_FILE;
    int *table = (int *)((char *)data + data_header()->kind_scripts);
    int *script = 0;
    if (table) {
        script = (int *)((char *)data + table[kind]);
    }
    return script;
}

inline char *data_file_section(int index)
{
    DataFile *data = DATA_FILE;
    return (char *)data + ((int *)((char *)data + data->sections))[index];
}

#endif
