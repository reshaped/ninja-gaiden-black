// missions build map links from these tables. SavedGame.chapter indexes
// chapter_rows in PLAY_MODE_CHAPTER_ROW and chapter_maps in other mission modes
#ifndef GAME_CHAPTER_H
#define GAME_CHAPTER_H
#include "map/map.h"

// size of chapter_maps and end marker in chapter_rows
#define CHAPTER_MAP_END 0xb9
// entries at or above this limit connect maps without counting toward chapter
// length or position
#define CHAPTER_MAPS_COUNTED 0x69
#define CHAPTER_ROWS 21
#define CHAPTER_ROW_MAPS 9
// sentinel for SavedGame.chapter and chapter_shown
#define CHAPTER_NONE 0xff
// the last row chapter_row_position searches
#define CHAPTER_ROW_SEARCHED_LAST 9
// indices for MAP_LIVE_STORY_01 in chapter_rows and chapter_maps respectively
#define CHAPTER_ROW_LIVE_STORY 12
#define CHAPTER_MAP_LIVE_STORY_01 50

// play_begin and difficulty_for_loads translate SavedGame.play_mode to
// these local values before choosing a chapter entry or a file row
#define CHAPTER_SOURCE_DEFAULT 0
#define CHAPTER_SOURCE_ROW 1
#define CHAPTER_SOURCE_MISSION 2

#define CHAPTER_LINKS_ROW 0 // link successive maps in a row
#define CHAPTER_LINKS_MAP 1 // link one map
// neither alternate has a caller. both leave the data file's map list intact
#define CHAPTER_LINKS_ROW_ONLY 2
#define CHAPTER_LINKS_MAP_ALT 3 // same result as CHAPTER_LINKS_MAP

// set on the last map of a mission
#define EVENT_FLAG_LAST_MAP 0x94

struct ChapterMap {
    unsigned short map;
    unsigned short key; // exit key on this map
    unsigned short stage; // entry stage on the next map
    unsigned short unk_6;
};

// each row contains indices into chapter_maps
extern unsigned char chapter_rows[CHAPTER_ROWS][CHAPTER_ROW_MAPS];
extern ChapterMap chapter_maps[CHAPTER_MAP_END];
// score and results index, up to 15 during play. CHAPTER_END_QUALIFIED and
// CHAPTER_END both select whole-game scoring
extern unsigned char chapter_current;

// return the number of entries below CHAPTER_MAPS_COUNTED. if out is non-null,
// write the entries in order and pad to CHAPTER_ROW_MAPS bytes with 0xff
int chapter_row_maps(int row, unsigned char *out);
// zero-based position among counted maps. a missing map or a row beyond
// CHAPTER_ROW_SEARCHED_LAST uses the position of entry 0. if entry 0 is absent,
// return the last position
int chapter_row_position(int row, int map);
// build mission links ending in MAP_IDS. mission_link_offsets stores offsets
// from the loaded data file, which must stay in place.
// both map modes take a map ID and set EVENT_FLAG_LAST_MAP. row modes
// take a row index and clear the flag.
// CHAPTER_LINKS_ROW also copies connecting maps into the data file's map list
void chapter_links_build(int mode, unsigned short row);
// skip if player_kept is set or the inventory already contains the item.
// inventory_first_amounts overrides the default of one item, or zero for
// ITEM_EX_SYURI, arrows and smoke bombs
void inventory_give_first(unsigned short item);
// chapter containing map, or CHAPTERS if none
unsigned char map_chapter(unsigned short map);
// look up the scoring chapter in chapter_current_pairs. return 0 if absent
unsigned char chapter_current_of(unsigned char chapter);

// return MAP_NONE for an out-of-range index
inline unsigned short chapter_map_at(unsigned char index)
{
    unsigned short map = MAP_NONE;
    if (index < CHAPTER_MAP_END) {
        map = chapter_maps[index].map;
    }
    return map;
}

#endif
