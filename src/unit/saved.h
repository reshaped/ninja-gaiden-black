// event changes persist across unit creation through the saved game
#ifndef UNIT_SAVED_H
#define UNIT_SAVED_H

#include "math/vector.h"

struct Unit;

// each list holds one family and kind. place lists also store positions
#define SAVED_UNIT_LISTS 48
#define SAVED_UNIT_PLACE_LISTS 8
#define SAVED_UNITS 64
#define SAVED_UNIT_PLACES 32
// skip this unit when restoring the map
#define UNIT_NOT_PLACED 0xffff

struct SavedUnit {
    unsigned short start_move; // a character's slot, without UNIT_START_SLOT
    unsigned char used; // 0 for a free entry
    unsigned char number;
};

struct SavedUnitList {
    SavedUnit units[SAVED_UNITS];
    unsigned short kind;
    unsigned char family; // UNIT_NO_FAMILY for a free list
    char pad_103;
};

struct SavedUnitPlace {
    // relative to the room, or to the current map frame if the room is out of
    // reach
    Vector position;
    unsigned short start_move; // as in SavedUnit
    unsigned char used;
    unsigned char number;
    char pad_14[12];
};

struct SavedUnitPlaceList {
    SavedUnitPlace units[SAVED_UNIT_PLACES];
    unsigned short kind;
    unsigned char family; // UNIT_NO_FAMILY for a free list
    char pad_403[13];
};

// save the start move. characters use a slot without UNIT_START_SLOT. silently
// skip the write when the tables are full
void saved_unit_set(unsigned char family, unsigned short kind,
                    unsigned char number, unsigned short move);
// also save position if the unit is in play and has a room. otherwise leave the
// position untouched, even if the entry still holds another unit's position
void saved_unit_place_set(unsigned char family, unsigned short kind,
                          unsigned char number, unsigned short move);
// delete the saved move
void saved_unit_forget(unsigned char family, unsigned short kind,
                       unsigned char number);
// delete both move and position
void saved_unit_place_forget(unsigned char family, unsigned short kind,
                             unsigned char number);

// restore the saved move. if the saved value is UNIT_NOT_PLACED, return false
// and leave the unit alone
bool unit_saved_move_take(Unit *unit);
// restore the move and position from the place lists. set the room first so the
// position uses the correct coordinate frame
bool unit_saved_place_take(Unit *unit);
// update the position only if an entry already exists
void unit_saved_place_keep(Unit *unit);

#endif
