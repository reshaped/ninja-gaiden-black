#ifndef MAP_DATA_H
#define MAP_DATA_H
#include "file/address.h"

#define MAP_KEY_NONE 0xffff

// mission links replace DataHeader.links outside live story play. chapter 0
// points to chapter_links. chapter 1 reads from the start of the data file.
// higher chapter numbers read past this table
#ifdef NGB_ARM64
// chapter_links is a global, too far from the file's block for an int
typedef __PTRDIFF_TYPE__ MissionLinkOffset;
#else
typedef int MissionLinkOffset;
#endif
extern MissionLinkOffset mission_link_offsets[2];
extern unsigned char data_ids_sum_on;

// look up saved_game.player_set in player_set_files[0] or [1]. other indices
// return FILE_KEY_NONE
unsigned short data_player_set_file(unsigned char index);
// the inventory count selects a file starting at 1. out-of-range counts
// select the first file. unlisted items return FILE_KEY_NONE
unsigned short data_item_level_file(unsigned short item);
// image key from the data file, or MAP_KEY_NONE
unsigned short data_map_key(unsigned short map);
// player motion file for this item, or FILE_KEY_NONE
unsigned short data_item_motion_file(unsigned short item);
// the key sets of that file in the slot's loaded files, or 0 if absent
FileAddress data_item_motion_block(unsigned char slot, unsigned short item);

// look up (map_current, key) in the chapter link table. the destination can be
// a map ID or a LINK_ code. outputs are optional and unchanged on failure
bool data_link_find(unsigned char chapter, unsigned short *map,
                    unsigned short *stage, unsigned short *exit,
                    unsigned short key);
// words per child record, starting with family and kind
#define CHILD_WORDS 12
// children attached to this unit type, or null for none. UNIT_NO_FAMILY ends
// the list
int *data_children_find(unsigned char family, unsigned short kind);
// index into the map list and its parallel MapMemory array, or MAP_NONE
unsigned short data_map_index(unsigned short map);
// sum map IDs if data_ids_sum_on is set. nothing reads the result
void data_ids_sum(void);

#endif
