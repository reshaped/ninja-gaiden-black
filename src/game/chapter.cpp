#include <string.h>
#include "file/loaded.h"
#include "game/chapter.h"
#include "game/data_file.h"
#include "game/play.h"
#include "game/world.h"
#include "item/inventory.h"
#include "item/table.h"
#include "map/data.h"
#include "map/ids.h"
#include "map/link.h"
#include "save/saved_game.h"
#include "stage/stage.h"
#include "unit/kinds.h"

// one link per map plus a terminator
#define CHAPTER_LINKS (CHAPTER_ROW_MAPS + 1)

struct BytePair {
    unsigned char key;
    unsigned char value;
};

// map to chapter, terminated by MAP_NONE
WordPair map_chapters[39] = {
#include "game/chapter/map_chapters.inc"
};

// chapter to scoring chapter, terminated by CHAPTERS
BytePair chapter_current_pairs[18] = {
#include "game/chapter/chapter_current_pairs.inc"
};

ChapterMap chapter_maps[CHAPTER_MAP_END] = {
#include "game/chapter/chapter_maps.inc"
};

DataLink chapter_links[CHAPTER_LINKS];

unsigned char chapter_current;

void data_maps_set_row(unsigned short row);

int chapter_row_maps(int row, unsigned char *out)
{
    int count = 0;
    // @hack spelling: advance entries instead of indexing chapter_rows[row][i]
    unsigned char *entries = chapter_rows[row];
    if (out) {
        memset(out, 0xff, CHAPTER_ROW_MAPS);
    }
    for (int i = 0; i < CHAPTER_ROW_MAPS; i++) {
        unsigned char entry = *entries;
        if (entry >= CHAPTER_MAP_END) {
            break;
        }
        if (entry < CHAPTER_MAPS_COUNTED) {
            count++;
            if (out) {
                *out++ = entry;
            }
        }
        entries++;
    }
    return count;
}

// return the chapter_maps index for map. return 0 if the map is missing or row
// exceeds CHAPTER_ROW_SEARCHED_LAST
int chapter_row_find(int row, int map)
{
    int found = 0;
    if (row <= CHAPTER_ROW_SEARCHED_LAST) {
        for (int i = 0; i < CHAPTER_ROW_MAPS; i++) {
            int entry = chapter_rows[row][i];
            if (entry == CHAPTER_MAP_END) {
                break;
            }
            if (map == chapter_maps[entry].map) {
                found = entry;
                break;
            }
        }
    }
    return found;
}

int chapter_row_position(int row, int map)
{
    int before = 0;
    int found = chapter_row_find(row, map);
    // @bug logic: chapter_row_find returns 0 on failure. this test always
    // passes, so missing maps get entry 0's position or the last position if
    // the row lacks entry 0
    if (found >= 0) {
        int i = 0;
        do {
            int entry = chapter_rows[row][i];
            if (found == entry || entry == CHAPTER_MAP_END) {
                break;
            }
            if (entry < CHAPTER_MAPS_COUNTED) {
                before++;
            }
            i++;
        } while (i < CHAPTER_ROW_MAPS);
        int count = chapter_row_maps(row, 0);
        if (count <= before) {
            before = count - 1;
        }
    }
    return before;
}

void chapter_links_build(int mode, unsigned short row)
{
    int i;
    // @hack redundant: no branch reads the initial value of entries
    unsigned char *entries = chapter_rows[0];
    saved_game.event_flags[EVENT_FLAG_LAST_MAP] = 0;
    // @hack spelling: use four cases instead of setting the flag for map modes
    // and assigning entries in the row branch below
    switch (mode) {
    case CHAPTER_LINKS_ROW:
        entries = chapter_rows[row];
        break;
    case CHAPTER_LINKS_MAP:
        saved_game.event_flags[EVENT_FLAG_LAST_MAP] = 1;
        break;
    case CHAPTER_LINKS_ROW_ONLY:
        entries = chapter_rows[row];
        break;
    case CHAPTER_LINKS_MAP_ALT:
        saved_game.event_flags[EVENT_FLAG_LAST_MAP] = 1;
        break;
    }
    if (mode == CHAPTER_LINKS_ROW || mode == CHAPTER_LINKS_ROW_ONLY) {
        // @hack spelling: maps aliases chapter_maps for the loop
        ChapterMap *maps = chapter_maps;
        for (i = 0; i + 1 < CHAPTER_LINKS; i++) {
            unsigned char entry = entries[0];
            // @bug memory: on the last map, CHAPTER_MAP_END indexes past
            // chapter_maps. a full row reads entries[1] past its end. the
            // loop's final destination is overwritten with MAP_IDS
            unsigned char next = entries[1];
            entries++;
            if (entry == CHAPTER_MAP_END) {
                break;
            }
            chapter_links[i].map = maps[entry].map;
            chapter_links[i].key = maps[entry].key;
            chapter_links[i].to = maps[next].map;
            chapter_links[i].stage = maps[entry].stage;
            chapter_links[i].exit = 0;
        }
    } else {
        chapter_links[0].map = row;
        chapter_links[0].key = 0;
        // @hack redundant: MAP_IDS replaces this destination below
        chapter_links[0].to = LINK_PLAY_CLEARED;
        chapter_links[0].stage = STAGE_ID_NONE;
        chapter_links[0].exit = 0;
        i = 1;
    }
    if (i > 0) {
        chapter_links[i - 1].to = MAP_IDS;
    }
    chapter_links[i].map = MAP_NONE;
    chapter_links[i].key = 0;
    chapter_links[i].to = MAP_NONE;
    chapter_links[i].stage = STAGE_ID_NONE;
    chapter_links[i].exit = 0;
    mission_link_offsets[0] = (char *)chapter_links - (char *)DATA_FILE;
    mission_link_offsets[1] = 0;
    if (mode == CHAPTER_LINKS_ROW) {
        data_maps_set_row(row);
    }
}

// first map list entry reserved for connecting maps
#define DATA_MAPS_ROW_START 4

// copy connecting maps to the data file's map list
void data_maps_set_row(unsigned short row)
{
    // @hack spelling: index aliases row by reference
    const unsigned short &index = row;
    // @hack spelling: advance entries instead of indexing chapter_rows[row][i]
    unsigned char *entries = chapter_rows[index];
    DataFile *data = DATA_FILE;
    // @hack spelling: inline the offset calculation from data_header
    DataHeader *header = (DataHeader *)((char *)data + data->header);
    unsigned short *maps = (unsigned short *)((char *)data + header->maps);
    for (int j = DATA_MAPS_ROW_START;
         j < DATA_MAPS_ROW_START + CHAPTER_ROW_MAPS; j++) {
        maps[j] = MAP_NONE;
    }
    unsigned short next = DATA_MAPS_ROW_START;
    int i = 0;
    do {
        unsigned char entry = *entries;
        if (entry == CHAPTER_MAP_END) {
            break;
        }
        if (entry >= CHAPTER_MAPS_COUNTED && entry < CHAPTER_MAP_END) {
            maps[next] = chapter_maps[entry].map;
            next++;
        }
        entries++;
        i++;
    } while (i < CHAPTER_ROW_MAPS);
}

void inventory_give_first(unsigned short item)
{
    if (saved_game.player_kept != 0) {
        return;
    }
    if (inventory_count(item) != 0) {
        return;
    }
    int i = 0;
    unsigned char amount = 1;
    if (item == ITEM_EX_SYURI || item == ITEM_ARW02 || item == ITEM_ARW01 ||
        item == ITEM_ARW03 || item == ITEM_SMOKEBOM) {
        amount = 0;
    }
    while (inventory_first_amounts[i].item != ITEM_NONE) {
        if (item == inventory_first_amounts[i].item) {
            amount = inventory_first_amounts[i].count;
            break;
        }
        i++;
    }
    inventory_add(item, amount);
}

unsigned char map_chapter(unsigned short map)
{
    // @hack spelling: load the value with each key, even on a miss
    unsigned char chapter = CHAPTERS;
    int i = 0;
    unsigned short key = map_chapters[i].key;
    unsigned short value = map_chapters[i].value;
    while (key < MAP_NONE) {
        if (map == key) {
            chapter = (unsigned char)value;
            break;
        }
        i++;
        key = map_chapters[i].key;
        value = map_chapters[i].value;
    }
    return chapter;
}

unsigned char chapter_current_of(unsigned char chapter)
{
    // @hack spelling: load the value with each key, even on a miss
    unsigned char value = 0;
    int i = 0;
    unsigned char pair_key = chapter_current_pairs[i].key;
    unsigned char pair_value = chapter_current_pairs[i].value;
    while (pair_key < CHAPTERS) {
        if (chapter == pair_key) {
            value = pair_value;
            break;
        }
        i++;
        pair_key = chapter_current_pairs[i].key;
        pair_value = chapter_current_pairs[i].value;
    }
    return value;
}
