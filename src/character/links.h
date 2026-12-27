// linked units hang from the current character
#ifndef CHARACTER_LINKS_H
#define CHARACTER_LINKS_H

#include "math/matrix.h"

struct Unit;

#define LINKED_UNITS 4
// part numbers use six bits for the part and two for a one-based linked unit
// index. index 4 wraps to zero and aliases the character's own parts
#define LINKED_PART 0x40
#define KIND_ANY 0xffff // wildcard

__declspec(align(16)) struct Hang {
    unsigned char hung;
    // current_link_restore can reattach a released unit
    unsigned char released;
    unsigned char part; // attachment part or UNIT_WHOLE
    char pad_3;
    unsigned short index; // carrier index or UNITS
    char pad_6[0xa];
    Matrix matrix; // transform relative to the part
    Unit *unit;
    char pad_54[0xc];
};

// the units that hang from a character
struct LinkedUnits {
    unsigned char count;
    char pad_1;
    unsigned short indices[LINKED_UNITS]; // UNITS past count
    char pad_a[2];
    Unit *units[LINKED_UNITS];
};

// update carrier and partner and run the camera script at step end. a motion
// requiring a different partner is discarded. a missing partner can leave that
// motion active even if the required kind is absent. for the player, also save
// tallies and charge and advance gameplay timers
void current_links_and_tallies_update(void);

// each search returns 1 on success and writes *unit if requested. failure
// returns 0 without writing

// the character the current unit hangs from
int current_hung_from(Unit **unit, int kind);
// the character the current unit has let go of
int current_released_from(Unit **unit, int kind);
// the first character that hangs from the current unit
int unit_hung_from_current(Unit **unit, int kind);
// the first character that has let go of the current unit
int unit_released_from_current(Unit **unit, int kind);
// first item originally owned by this unit. KIND_ANY matches nothing
int item_unit_owned_by_current(Unit **unit, int kind);
// reattach the current unit to its last carrier and transfer the hold to it
void current_link_restore(void);

// attach CHAR_TAN_K to CHAR_TAN_H and join CHAR_TANK's AI group. returns 1 even
// if both are missing
int tank_attach(Unit *unit);

#endif
