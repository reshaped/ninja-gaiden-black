#ifndef UNIT_LOOKUP_H
#define UNIT_LOOKUP_H

struct Unit;

enum UnitCarry {
    UNIT_CARRY_NONE,
    // attached by unit_children_make or unit_hang_in_place
    UNIT_CARRY_HUNG,
    // equipped by the carrier or originally owned by it
    UNIT_CARRY_ITEM,
    UNIT_CARRY_OTHER
};

// HoldTarget.kind accepts an object class or HOLD_TARGET_EDGE
#define OBJECT_CLASS_NONE 0
#define OBJECT_CLASS_POLE 1 // SOBJ_POLE and SOBJ_POLE_HIT
#define OBJECT_CLASS_WIRE 3 // SOBJ_GL_WIRE_HIT_P, _1 and _4

// index in units, or UNITS for a pointer outside the array
int unit_index(Unit *unit);

// return the replacement kind for saved_game.player_set. keep the original kind
// if no replacement exists or the set is PLAYER_SET_0_SCENE
unsigned short unit_kind_remap(unsigned char family, unsigned short kind);

// first character index for this kind, or UNITS on failure
unsigned short unit_index_of_kind(int kind);
// first index for this kind and number, or UNITS. a negative number accepts any
// number of this kind
unsigned short unit_index_of_kind_number(int kind, int number);
// same search, returning a pointer or null
Unit *unit_of_kind_number(int kind, int number);

// follow the character's attachments while the move subclass is
// MOVE_SUBCLASS_HUNG. return the last unit's index, or index if unattached. a
// bug can continue the search through an unrelated character when an item or
// object has that subclass and the same record index
int unit_hang_root_index(int index);
// same traversal, returning null if index isn't a character
Unit *unit_hang_root(int index);

// first attached item with the kind in this slot, or null
Unit *unit_carried_item(Unit *unit, unsigned char slot);
// return a UnitCarry, or UNIT_CARRY_NONE for invalid indices
char unit_carry_kind(unsigned char carrier, unsigned char unit);
// carrier index two steps ago, or UNIT_NONE
unsigned char unit_carrier_before_last(unsigned short index);

// character or item side. objects are always SIDE_NEUTRAL
unsigned char unit_side(unsigned short index);
// object class at index
int unit_object_class(unsigned short index);

#endif
