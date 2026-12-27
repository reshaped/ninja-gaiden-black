// preload and exit boxes refer to the same chapter links by key
#ifndef MAP_LINK_H
#define MAP_LINK_H
#include "collision/box.h"
#include "map/map.h"
#include "math/matrix.h"
#include "math/vector.h"
#include "stage/stage.h"

// the chapters. the data file keeps a list of links for each
#define CHAPTERS 0x11

// special link destinations that take the place of a map ID
#define LINK_PLAY_OVER 0x1fd // play ends, with the map not cleared
#define LINK_PLAY_CLEARED 0x1fe // play ends, with the map cleared
// look the link's key up again in the next chapter's list
#define LINK_NEXT_CHAPTER 0x1ff

#define LINK_BOXES 16

// test a world point by subtracting the corner and applying inverse before
// comparing against the box dimensions
struct LinkBox {
    Matrix rotation; // about y, x and z by angles, in the current frame
    Matrix inverse; // rotation's inverse
    AxisBox extent;
    Vector angles; // in degrees, in the map
    unsigned short key; // its link's key. MAP_NONE ends the table
};

// the link exit_link_find found, until map_switch_run takes it
struct FollowedLink {
    // always zero, so the stage uses the map's default reserve
    int reserve;
    unsigned short stage; // the stage to enter on, or STAGE_ID_NONE
    bool active;
    // destination map or LINK_ code. LINK_NEXT_CHAPTER remains only beyond the
    // final chapter
    unsigned short map;
    // with MAP_NONE the player stays put and map_frame_place_between aligns the
    // destination with the old map
    unsigned short exit;
    // chapter containing the link, or CHAPTERS after an unsuccessful search
    unsigned char chapter;
    // the families of unit to leave out, a bit 1 << family each. only ever 0
    unsigned char family_mask;
};

extern LinkBox exit_boxes[LINK_BOXES]; // these lead out of the map
extern LinkBox preload_boxes[LINK_BOXES]; // these preload where they lead
extern FollowedLink followed_link;
#ifdef __cplusplus
extern "C" {
#endif
// links and placements use chapter. scoring uses chapter_current
extern unsigned char chapter;
#ifdef __cplusplus
}
#endif

// follow the key across chapter boundaries. a missing link or a link to the
// current map clears followed_link and returns false. MAP_NONE succeeds without
// a destination. going past the last chapter clears the game
bool exit_link_find(unsigned short key);

inline void followed_link_clear(void)
{
    followed_link.active = 0;
    followed_link.chapter = 0;
    followed_link.map = MAP_NONE;
    followed_link.stage = STAGE_ID_NONE;
    followed_link.exit = MAP_NONE;
    followed_link.family_mask = 0;
    followed_link.reserve = 0;
}

#endif
