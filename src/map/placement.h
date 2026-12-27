// rooms run placement commands when they come within reach. the first placement
// sets the player's starting position. music areas also use this format
#ifndef MAP_PLACEMENT_H
#define MAP_PLACEMENT_H
#include <stdlib.h>
#include "map/map.h"
#include "map/placement_codes.h"

// chapter tests add a word after stage. load_list_add_placements expects
// that word after commands, and the map memory code and player_start_place
// never skip it. all three misread placements with chapter tests
struct MapPlacement {
    unsigned int test;
    // placements on kept stages apply to every room. for music areas,
    // match the player's stage or use STAGE_ID_NONE for any stage
    unsigned int stage;
    // a box of the map, which must meet the room's bounds, or hold the player
    // for a music area
    float corner[3];
    float size[3];
    int commands; // their offset from map_file_base, or 0 for none
};

struct MapPlacementPoint {
    float x;
    float y;
    float z;
    float w; // read only for PLACEMENT_POINTS_END, after the last point
};
#define PLACEMENT_POINTS_END (-1.0F)

struct MapPlacementAngles {
    int x;
    int y;
    int z;
    int end; // read only for PLACEMENT_ANGLES_END, after the last entry
};
#define PLACEMENT_ANGLES_END (-1)

// the exit the player came in by: 0 at a fresh start, or MAP_NONE for a link
// that names none
extern unsigned short map_entrance;

// run placements for a loaded room in reach. show its stage pieces and hide
// those from other stages in the same room. return true while waiting for
// the stage and retry after loading
//
// while waiting, show the stand-in pieces and run their stage's placements.
// ROOM_WAITING and ROOM_PLACED prevent repeats until the stage changes
bool room_placements_run(unsigned char index);
// hide the pieces of room index, and empty its list of objects
void room_pieces_hide(unsigned char index);
// set up the group of every PLACEMENT_GROUP_DATA in the current map but the
// start's, whatever its placement's test or stage
void placements_group_data_load(void);
// start points to MAP_SECTION_PLACEMENTS and words to MAP_SECTION_START or
// null. skip if a player exists or start has no commands. restore the saved
// player, including position, orientation and start move only if place is set
void player_start_place(bool place, MapPlacement *start, unsigned int *words);

// apply setup index from the frame's FILE_GROUPS file. if the map has no
// such file, use the built-in setups
void group_setup_take_from_frame(unsigned char frame, int group, int index);

// the index, below count, of the entry a list command takes. PLACEMENT_FIXED
// follows map_entrance and gives 0 for MAP_NONE. count must not be 0
//
// @hack link: inline without __forceinline changes the code of
// player_start_place
__forceinline int placement_choose(int fixed, int count)
{
    if (fixed == PLACEMENT_FIXED) {
        if (map_entrance == MAP_NONE) {
            return 0;
        }
        return map_entrance % count;
    }
    return rand() % count;
}

#endif
