// the player's room determines which nearby rooms show geometry and run
// placements
#ifndef MAP_ROOM_H
#define MAP_ROOM_H
#include "collision/box.h"
#include "stage/piece.h"
#include "stage/stage.h"

struct Matrix;
struct Unit;

#define ROOMS 128
// no room, an empty list slot or a terminator
#define ROOM_NONE 0xff

#define ROOM_OUT_OF_REACH 0
#define ROOM_WAITING 1 // waiting for stage data
#define ROOM_PLACED 2 // placements have run

#define ROOM_HELD 0 // stays held after the stage ends
#define ROOM_FREE 0xff

// reach_changes records transitions each step
#define ROOM_LEFT_REACH 1
#define ROOM_REACHED 2 // includes rooms already in reach

#define ROOMS_UPDATE_CAMERA_AND_MUSIC 0
#define ROOMS_HOLD_CAMERA_AND_MUSIC 1

#define ROOM_FRAME_NO_ROOM (-1)
#define ROOM_FRAME_OUT_OF_REACH 0 // or not loaded
#define ROOM_FRAME_IN_REACH 1

struct Room {
    AxisBox bounds; // map coordinates
    unsigned short stage; // the last stage to take it, or STAGE_ID_NONE
    // unterminated and never read
    unsigned short pieces[STAGE_PIECES];
    unsigned char loaded; // 1 once it has its bounds and neighbours
    unsigned char state; // ROOM_OUT_OF_REACH, ROOM_WAITING or ROOM_PLACED
    unsigned char free; // ROOM_HELD or ROOM_FREE
    // room number in the other frame's map, or ROOM_NONE for local rooms
    unsigned char other_room;
    // terminated by UNIT_NONE. a room in reach keeps stale entries after its
    // last object disappears
    unsigned char objects[0x40];
    // free slots marked ROOM_NONE can occur between neighbours. links added by
    // action_room_link can survive a reload
    unsigned char neighbours[ROOMS];
};

extern Room rooms[ROOMS];
// stage IDs from the map file, including unloaded stages
extern unsigned short room_stages[ROOMS];
// a nonempty override replaces the player's room neighbours. ROOM_NONE marks
// unused slots
extern unsigned char reach_override[ROOMS];
extern unsigned char reach_changes[ROOMS];
// last room used to determine reach, or ROOM_NONE
extern unsigned char reach_room;
// loaded rooms in reach, padded with ROOMS
extern unsigned short active_rooms[ROOMS + 1];
// last room containing the camera target, initially ROOM_NONE
extern unsigned char camera_room;
// first volume containing the camera or VOLUME_NONE. unused
extern unsigned char camera_volume;
#ifdef __cplusplus
extern "C" {
#endif
// unused
extern unsigned short camera_room_stage;
#ifdef __cplusplus
}
#endif

// clear rooms, volumes, streaming areas, link boxes, camera area and music
// region before loading another map
void map_space_reset(void);
// load missing rooms for the stage's pieces using MAP_SECTION_ROOMS. an
// inactive stage returns false without changing anything
bool stage_rooms_take(unsigned short stage, const void *lists);
// requires a non-null MAP_SECTION_SPACE
void room_stage_ids_load(const unsigned int *commands);
// assign units and camera to rooms and volumes. run placements in reach and
// hide geometry elsewhere. ROOMS_HOLD_CAMERA_AND_MUSIC skips camera areas and
// music regions
//
// outside every room, keep the previous reach and visibility. skip placements,
// camera areas and music regions
//
// reassign each unit outside the player's reach to the first reachable room
// that contains it and has its files loaded. if no room qualifies, call
// unit_remove_out_of_reach. skip the player, units the player carries and items
// with room_rebind clear
void rooms_update(unsigned char hold_camera_and_music);
// test a world point. empty rooms contain nothing
bool room_contains(const float *point, Room *room);
// test the unit origin and settle points. at 32 points or more any nonempty
// room counts as a match
bool room_contains_unit(Unit *unit, Room *room);
// update the player alone or all other units. units outside all rooms retain
// their assignment. carried units except the player inherit their carrier's
// room
//
// the non-player pass rebuilds object lists. an object without a room can write
// past rooms. changing the player's stage also updates
// texture_factor_fade_color
void units_rooms_assign(unsigned char player_only);
// first loaded room containing point with at least the given state, or -1
char rooms_find_containing(unsigned char state, const float *point);
// requires a placed room with an active stage
bool room_is_ready(unsigned char index);
// return a ROOM_FRAME_ status. loaded rooms supply bounds, but only rooms in
// reach supply matrices. outputs are optional
char room_frame(int index, AxisBox *bounds, Matrix **to_world,
                Matrix **from_world);
// collect loaded rooms in reach and their object and stage collision meshes
void active_rooms_collect(void);

void room_reach_override_add(unsigned char index);
void room_reach_override_remove(unsigned char index);

// find a reachable room containing the unit whose stage retains its files.
// overwrites load_list. on failure the unit and outputs stay unchanged

bool rooms_find_unit_files(Unit *unit, unsigned short *stage,
                           unsigned char *index);
// fall back to room_stages if the room's stage has ended
bool rooms_find_unit_files_any(Unit *unit, unsigned short *stage,
                               unsigned char *index);
// try the current room first. only ROOM_PLACED qualifies
bool unit_room_find(Unit *unit);
// characters exempt from immediate removal can only disappear on the step their
// room leaves reach
void unit_remove_out_of_reach(unsigned char index, Unit *unit);

inline unsigned short room_stage(unsigned char index)
{
    if (index == ROOM_NONE) {
        return STAGE_ID_NONE;
    }
    return room_stages[index];
}

#endif
