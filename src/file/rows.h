// the data file lists files by map, stage and unit kind. some stages and kinds
// have multiple rows. load the data file before accessing the rows. the
// selection indices and extra row counts are available earlier
#ifndef FILE_ROWS_H
#define FILE_ROWS_H

#include "file/loaded.h"
#include "game/data_file.h"
#include "map/ids.h"
#include "stage/ids.h"

// a file id from here up names no file of the directory
#define FILE_ID_LIMIT 0xed6

// row_file_resolve replaces these placeholders with file IDs. the first two
// select indices 0 and 1 of data_player_set_file (map/data.h)
#define ROW_FILE_PLAYER_SET_LIST_0 0xfffd
#define ROW_FILE_PLAYER_SET_LIST_1 0xfffc
// the file that data_item_level_file (map/data.h) gives for the item, or none
// in the row of a kind that isn't an item
#define ROW_FILE_ITEM_LEVEL 0xfffb
#define ROW_FILE_OVERRIDE 0xfffa // the file that row_file_override gives

// how many maps and stages the game is built with. those that the data file
// adds have ids from these up, and their rows are in the _ADDED tables
#define MAP_ROWS_FIXED MAP_IDS
#define STAGE_ROWS_FIXED STAGE_IDS

// row for a stage or unit kind. FILE_KEY_NONE marks empty columns
struct FileRow {
    unsigned short files[5];
};

// a unit kind's columns
enum UnitRowColumn {
    UNIT_ROW_FILE, // the unit's own file
    UNIT_ROW_MODEL,
    UNIT_ROW_SECOND_MODEL,
    UNIT_ROW_MOTION_FILE,
    UNIT_ROW_SOUND_BANK
};

// a stage's columns. nothing reads the file in column 3
#define STAGE_ROW_PACK 0
// the model file's trailing block (file/list.h) holds the stage's collision
#define STAGE_ROW_MODEL 1
#define STAGE_ROW_SECOND_MODEL 2
#define STAGE_ROW_SOUND_BANK 4

// one row per map. FILE_KEY_NONE marks empty columns
struct MapFileRow {
    unsigned short files[4];
};

// a map's columns
#define MAP_ROW_FILE 0 // the map's own file (map/file.h)
#define MAP_ROW_SOUND_BANK 2

#define ROW_CHOICES 16

struct StageRowChoice {
    unsigned short stage; // FILE_KEY_NONE for a free entry
    unsigned char pinned; // as stage_row_choice_set was given it
    unsigned char row;
};

struct UnitRowChoice {
    unsigned short kind;
    unsigned char pinned; // as kind_row_choice_set was given it
    // a UnitFamily (unit/unit.h), or UNIT_NO_FAMILY for a free entry
    unsigned char family;
    unsigned char row;
    char pad_5;
};

extern StageRowChoice stage_row_choices[ROW_CHOICES];
extern UnitRowChoice kind_row_choices[ROW_CHOICES];

// the places in file_row_tables. a family's tables are at ROW_TABLE_FAMILIES +
// its UnitFamily and at ROW_TABLE_FAMILIES_ADDED + its UnitFamily
enum FileRowTable {
    ROW_TABLE_MAPS,
    ROW_TABLE_STAGES,
    ROW_TABLE_FAMILIES,
    ROW_TABLE_OVERRIDES = 5,
    // the rows that the data file adds
    ROW_TABLE_MAPS_ADDED,
    ROW_TABLE_STAGES_ADDED,
    ROW_TABLE_FAMILIES_ADDED,
    ROW_TABLES = 11
};

// the offset of each FileRowTable from the data file's start
inline int *file_row_tables(void)
{
    DataFile *data = DATA_FILE;
    return (int *)((char *)data + data->row_tables);
}

// the rows of table, ROW_TABLE_MAPS or ROW_TABLE_MAPS_ADDED
inline MapFileRow *map_row_table(FileRowTable table)
{
    return (MapFileRow *)((char *)DATA_FILE + file_row_tables()[table]);
}

// how many maps the data file adds, and how many stages. each is 0 where no
// data file is loaded
inline unsigned int map_rows_added(void)
{
    unsigned int count = 0;
    DataFile *data = DATA_FILE;
    if (data && data->map_rows_added) {
        count = *(int *)((char *)data + data->map_rows_added);
    }
    return count;
}

inline unsigned int stage_rows_added(void)
{
    unsigned int count = 0;
    DataFile *data = DATA_FILE;
    if (data && data->stage_rows_added) {
        count = *(int *)((char *)data + data->stage_rows_added);
    }
    return count;
}

// the next three functions return null for a stage or a kind with no rows. a
// row index past the last gives the first row

// return the unit kind's row by its index
FileRow *kind_row(unsigned char row, unsigned char family, unsigned short kind);
// return the selected stage row or the first row by default. stages added by
// the data file share the selection for stage - STAGE_ROWS_FIXED
FileRow *stage_row(unsigned short stage);
// return the stage's row by its index. only row 0 is right. the address of any
// other row n is 2 * n bytes too low
FileRow *stage_row_at(unsigned char row, unsigned short stage);
// return the file in column of map's row, or FILE_KEY_NONE for none
unsigned short map_row_file(unsigned short map, unsigned char column);
// resolve a ROW_FILE_ placeholder in this column to a file ID or FILE_KEY_NONE.
// return ordinary file IDs unchanged
unsigned short row_file_resolve(unsigned char family, unsigned short kind,
                                unsigned short file, unsigned char column);
// select the file for this kind and column using system_save.voice_language.
// return FILE_KEY_NONE on a miss
unsigned short row_file_override(unsigned char family, unsigned short kind,
                                 unsigned char column);

// the row chosen for a unit kind, or 0 for none
unsigned char kind_row_choice(unsigned char family, unsigned short kind);
// row 0 clears an existing choice but consumes a slot if none exists. a pinned
// choice accepts only pinned changes. a full table silently drops new choices
void kind_row_choice_set(unsigned char family, unsigned short kind,
                         unsigned char row, unsigned char pinned);
void stage_row_choice_set(unsigned short stage, unsigned char row,
                          unsigned char pinned);
// forget every choice
void row_choices_clear(void);
// forget every choice that isn't pinned
void row_choices_clear_unpinned(void);
// forget every choice, and every saved one
void row_choices_reset(void);
// saved choices are marked free, so restoring clears every choice
void row_choices_save(void);
void row_choices_restore(void);

#endif
