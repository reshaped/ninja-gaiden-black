// item_unit_hang_placed and item_unit_hang_at reuse the spawn record to attach
// an item
#ifndef ITEM_PLACEMENT_H
#define ITEM_PLACEMENT_H
#include "math/matrix.h"

// moves at or above this value select a motion and carry key from
// ITEM_FILE_CHOICES. subtract ITEM_MOVE_CHOICE for the index
#define ITEM_MOVE_CHOICE 0x8000

struct ItemPlacement {
    union {
        Vector position;
        float position_floats[4];
    };
    Matrix matrix;
    unsigned short item;
    // Unit.number or UNIT_NUMBER_FREE at spawn. when attaching an existing
    // item, its unit index
    unsigned char unit;
    // carrier index for attachment. character_hand_place uses this field for
    // the existing item unit, or UNITS for none
    unsigned char hang_carrier;
    union {
        unsigned short move;
        unsigned char hang_part; // for a hang, the carrier's part
    };
    unsigned char side;
    unsigned char info_byte; // kept as ItemInfo.info_byte
    unsigned char carrier; // UNIT_NONE for none
    unsigned char owner; // UNIT_NONE for none
    // override the room and stage only when both are present
    unsigned char room;
    char pad_5b;
    unsigned short stage;
};

// start at the origin with the base matrix, move 1 and side 0. clear the item,
// number, carrier, owner, room and stage. leave hang_carrier alone
void item_placement_reset(struct ItemPlacement *placement);
// reuse the numbered item if present, otherwise spawn one without checking
// stock. return its index or UNITS on failure
//
// choice moves require an ITEM_FILE_CHOICES table. character_hand_place starts
// a new unit without copying the owner, carrier or info_byte
unsigned char item_placement_bring(struct ItemPlacement *placement);
// spawn an item and return its index or UNITS. a player-owned ITEM_STOCKED
// item needs at least one in inventory
unsigned char item_placement_make(struct ItemPlacement *placement);
// true for a player-owned ITEM_STOCKED item
bool item_placement_uses_stock(struct ItemPlacement *placement);

#endif
