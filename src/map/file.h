// each map is a pack of word streams. map.c also reads this header
#ifndef MAP_FILE_H
#define MAP_FILE_H
#if defined(NGB_ARM64) && defined(__cplusplus)
#include "file/address.h"
#include "file/pack.h"
#endif

// section slots hold addresses, or null for missing sections. slot zero holds
// the default starting stage ID
#define MAP_SECTION_STAGE 0
#define MAP_SECTION_START 1 // player defaults
// pairs of stage ID and heap size in bytes, terminated by RESERVES_END.
// a heap size of zero reserves exactly enough space for the files
#define MAP_SECTION_RESERVES 2
// rooms, stage pieces, streaming areas and link boxes
#define MAP_SECTION_SPACE 3
#define MAP_SECTION_PLACEMENTS 4 // map/placement.h
#define MAP_SECTION_CAMERA_AREAS 5 // map/camera_area.h
#define MAP_SECTION_EVENTS 6 // event offsets
#define MAP_SECTION_CAMERA_SCRIPT 7 // camera scripts for events
#define MAP_SECTION_VOLUMES 8 // map/volume.h
// one byte per neighbouring room. ROOM_NONE ends each room's list
#define MAP_SECTION_ROOMS 9
// defaults for scenes without their own lighting or fog
#define MAP_SECTION_LIGHTING 10
#define MAP_SECTION_FOG 11
// unit kinds for load_list_add_kinds
#define MAP_SECTION_FAMILIES 12
#define MAP_SECTION_MARK_BOXES 13
#define MAP_SECTION_COLOURS 14
#define MAP_SECTIONS 15

#define RESERVES_END 0xffffffff

// space commands and operands each occupy one word. operands never equal
// opcodes, so a partial parser can skip unknown words. settings apply to the
// most recent piece, area or box of the corresponding type
#define SPACE_COMMAND_PIECE 0x80000001 // stage and mesh for this room
// placeholder until the room's stage loads
#define SPACE_COMMAND_ROOM_STAND_IN_PIECE 0x80000002
// placeholder whose stage stays loaded
#define SPACE_COMMAND_KEPT_PIECE 0x80000003
// select a room before adding any pieces
#define SPACE_COMMAND_ROOM 0x80000004
// link key and room in the other map. copy the linked stage's pieces from that
// room into this one
#define SPACE_COMMAND_LINKED_PIECES 0x80000005
// three floats along the piece's local axes
#define SPACE_COMMAND_PIECE_MOVE 0x80000006
// x, y, z angles in engine units, applied in y, x, z order
#define SPACE_COMMAND_PIECE_TURN 0x80000007
#define SPACE_COMMAND_PIECE_TURN_ZYX 0x80000008 // apply z, y, x
// local direction (three floats) and a byte. unused after loading
#define SPACE_COMMAND_PIECE_DIRECTION 0x80000009
#define SPACE_COMMAND_PIECE_SHOWN 0x8000000a // 0 to leave it undrawn
#define SPACE_COMMAND_PIECE_KIND 0x8000000b // a PIECE_ (stage/piece.h)
#define SPACE_COMMAND_PIECE_DATA 0x8000000c // offset from map_file_base
// all areas and boxes take three triples of floats for the corner, size and
// angles in degrees
#define SPACE_COMMAND_NEIGHBOUR_AREA 0x8000000d
#define SPACE_COMMAND_AREA_STAGE 0x8000000e // local stage
// link key and stage in the destination map
#define SPACE_COMMAND_AREA_LINKED_STAGE 0x8000000f
// same operands, but play waits for this stage to load
#define SPACE_COMMAND_AREA_WAITED_STAGE 0x80000010
#define SPACE_COMMAND_AREA_NEXT_CHAPTER_STAGE 0x80000011
#define SPACE_COMMAND_STAGE_AREA 0x80000012
#define SPACE_COMMAND_STAGE_AREA_STAGE 0x80000013
#define SPACE_COMMAND_PRELOAD_BOX 0x80000014
#define SPACE_COMMAND_PRELOAD_BOX_KEY 0x80000015 // link key
#define SPACE_COMMAND_EXIT_BOX 0x80000016
#define SPACE_COMMAND_EXIT_BOX_KEY 0x80000017 // link key
#define SPACE_COMMAND_END 0x80000018

// starting equipment goes through unit_kind_remap. the default player set
// applies only if the player hasn't chosen one
#define START_COMMAND_PLAYER_SET 0x87000001
// health index below HEALTH_WORDS, maximum and starting value
#define START_COMMAND_HEALTH 0x87000002
#define START_COMMAND_POINTS 0x87000003 // maximum and starting points
#define START_COMMAND_ITEM 0x87000004 // an item and its count
#define START_COMMAND_SLOT_ITEM 0x87000005 // a slot and its item
#define START_COMMAND_END 0x87000006

// colours use one word per RGBA channel, each in the range 0..255
#define COLOUR_COMMAND_ANY_STAGE 0x86000001 // a colour
#define COLOUR_COMMAND_STAGE 0x86000002 // a stage and its colour
#define COLOUR_COMMAND_END 0x86000003

// pack entry zero points to the map data
struct MapFile {
    char pack_head[0x18];
    int offsets; // pack entry table offset
};

// restore this after reading the other frame's map
extern struct MapFile *map_file;
#ifdef __cplusplus
extern "C" {
#endif
extern unsigned int *map_sections[MAP_SECTIONS];
#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
// all section offsets are relative to the first pack entry
#ifdef NGB_ARM64
inline FileAddress map_file_base(void)
{
    return (FileAddress)pack_entry((Pack *)map_file, 0);
}
#else
inline int map_file_base(void)
{
    return *(int *)((char *)map_file + map_file->offsets);
}
#endif
#endif

// call map_file_relocate before resolving the MAP_SECTIONS slots
void map_file_sections_resolve(unsigned int **sections, struct MapFile *file);

// current stage tint, RGBA in the range 0..255
extern float texture_factor_fade_color[4];

// use the first matching colour or white if none matches. a null list leaves
// the tint unchanged
void color_list_read(const unsigned int *commands, unsigned short stage);

// return the reserved bytes or 0. list must be present
int stage_reserve_find(unsigned short stage, const unsigned int *list);
#ifdef __cplusplus
// requires a reserves section
inline int stage_reserve(unsigned short stage)
{
    return stage_reserve_find(stage, map_sections[MAP_SECTION_RESERVES]);
}
#endif

#endif
