// a carry key selects the starting move for the item in a hand slot.
// ITEM_KEY_AWAY puts the item away
#ifndef ITEM_HAND_H
#define ITEM_HAND_H
#include "character/info.h"
#include "item/table.h"
#include "unit/unit.h"

struct ItemPlacement;

#define HAND_PLACES 8
#define HAND_PLACES_RESET 4 // number of slots cleared on reset
// subtract HAND_LISTED to index the item list for this character kind. indices
// from HAND_PLACES through HAND_LISTED - 1 are invalid
#define HAND_LISTED 12
// use the move in the character's item list
#define HAND_KEY_LISTED_MOVE 1
#define HAND_NUMBER_ANY 0xff // wildcard for Unit.number

// indexed by character record. ITEM_NONE marks an empty slot
struct CharacterHand {
    // count calls to character_hand_bring since a slot was set.
    // ITEM_COMMAND_COUNT_FOR_OWNER also increments this count. a new unit with
    // an owner gets count - 1 as ItemState.serial
    unsigned char brought;
    unsigned char effects; // nothing reads it
    char pad_2[2];
    unsigned char units[HAND_PLACES]; // UNITS or UNIT_NONE for none
    unsigned short items[HAND_PLACES];
};

extern struct CharacterHand character_hands[CHARACTERS];

// reset counts and empty the first HAND_PLACES_RESET slots
inline void character_hand_empty(CharacterHand *hand)
{
    hand->brought = 0;
    hand->effects = 0;
    for (int i = 0; i < HAND_PLACES_RESET; i++) {
        hand->units[i] = UNITS;
        hand->items[i] = ITEM_NONE;
    }
}

// empty the character's hand. ignore non-characters
void character_hand_reset(struct Unit *unit);
// assign item to the owner's slot and reset the hand counts. prefer an item
// unit attached to the owner. otherwise look for one of the owner's units in an
// owner move
void character_hand_set(unsigned short item, unsigned char owner,
                        unsigned short place);
// character_hand_set with the unit of item whose Unit.number is number.
// HAND_NUMBER_ANY looks only for one in an owner move
void character_hand_set_numbered(unsigned short item, unsigned char number,
                                 unsigned char owner, unsigned short place);

// the next six calls select a move by carry key. request that move if the item
// is already out. calls returning int give the unit number, or -1 if no move
// matches or no unit comes out

// bring out the item in the selected slot. the character owns and carries any
// newly created unit. the slot keeps attached units and moves marked
// hand_keeps. ITEM_KEY_AWAY empties the slot. it returns -1 for an empty slot
// and for an item without a unit, which stays in the slot
//
// listed slots accept only ITEM_KEY_AWAY or HAND_KEY_LISTED_MOVE. a move marked
// hand_keeps also writes the unit to the regular slot at place - HAND_LISTED
// regardless of the item there
int character_hand_bring(unsigned char unit, unsigned short place,
                         unsigned char key);
// character_hand_set_numbered for HAND_NUMBER_ANY, then character_hand_bring
int character_hand_set_and_bring(unsigned char owner, unsigned short item,
                                 unsigned short place, unsigned char key);
// bring out the selected item at the owner's position and restart its move with
// the given motion. hand_keeps retains the unit in its slot. an existing unit
// becomes the current item. return -1 for listed slots
//
// owner UNITS bypasses the hand and uses placement for the item and position.
// placement->hang_carrier identifies a unit already out, or UNITS for none. the
// move must leave hand_keeps clear. other owners ignore placement
int character_hand_place(unsigned char owner, unsigned char key,
                         unsigned short place, unsigned short motion,
                         struct ItemPlacement *placement);
// use the first matching item regardless of owner. an unattached unit takes
// unit as owner. a newly created item attaches to unit without an owner. its
// side comes from character_infos[unit], possibly a different character
int character_item_bring(unsigned char unit, unsigned short item,
                         unsigned char key);
// character_hand_place with no hand, for item's first unit, whoever owns it
int character_item_place(unsigned char owner, unsigned char key,
                         unsigned short item, unsigned short motion,
                         struct ItemPlacement *placement);
// match item and Unit.number. a new unit gets the requested side and no carrier
// or owner. creation truncates item to a byte
void item_unit_bring_numbered(unsigned char key, unsigned char number,
                              unsigned char side, unsigned short item);

// start an effect on the held item and save its parameters in that item's
// ItemState. an empty slot does nothing unless ITEM_KEY_AWAY cleared it,
// leaving an invalid unit index
void character_hand_start_effect(unsigned char unit, unsigned short place,
                                 unsigned short effect, int value,
                                 unsigned short word);

#endif
