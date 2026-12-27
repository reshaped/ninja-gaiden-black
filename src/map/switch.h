// player links and scenes can both change maps. call from a task. gameplay
// pauses while files load
#ifndef MAP_SWITCH_H
#define MAP_SWITCH_H
#include "map/map.h"
#include "stage/stage.h"

// map_switch_run's switch, as followed_link (map/link.h) asked for it
struct MapSwitch {
    int reserve; // as in FollowedLink
    unsigned short stage; // the stage to enter on, or STAGE_ID_NONE
    unsigned short map; // the map to switch to, or MAP_NONE
    unsigned short exit; // as in FollowedLink
    unsigned char family_mask; // as in FollowedLink
};

extern MapSwitch map_switch;

// consume followed_link and return true on a map change. an ending sets
// MAP_STATE_OVER or MAP_STATE_CLEARED and returns false
//
// an exit of MAP_NONE preserves the player's position and resumes play.
// otherwise the new start places the player and resets camera and effects
bool map_switch_run(void);
// play_reset removes all units and stages. missing maps load into the other
// frame. an already resident map must be in that frame since the switch
// flips frames unconditionally. clear a family flag to omit those units.
// a zero reserve selects the map default
//
// MAP_NONE builds from the other frame but sets map_current to MAP_NONE
// and loads only unit files for the player's stage
//
// removes the cover, hides the HUD and leaves map_state at MAP_STATE_NONE
void map_switch_for_scene(unsigned short map, unsigned short stage,
                          unsigned char with_characters,
                          unsigned char with_objects, unsigned char with_items,
                          int reserve);
// requires a resident map file. MAP_NONE checks only scene unit files.
// when scene_unit_files_due is set, refresh load_list_kept and clear the flag
bool scene_stages_resident(unsigned short scene, unsigned short map,
                           unsigned short stage, unsigned char with_characters,
                           unsigned char with_objects, unsigned char with_items,
                           int reserve);

inline void map_switch_clear(void)
{
    map_switch.map = MAP_NONE;
    map_switch.stage = STAGE_ID_NONE;
    map_switch.exit = MAP_NONE;
    map_switch.family_mask = 0;
    map_switch.reserve = 0;
}

#endif
