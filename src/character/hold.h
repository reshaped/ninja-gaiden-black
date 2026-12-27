// either character's file can supply a hold rule. each partner keeps its own
// copy of the hold
#ifndef CHARACTER_HOLD_H
#define CHARACTER_HOLD_H

#include "math/matrix.h"
#include "math/vector.h"

struct Unit;

enum HoldState {
    HOLD_NONE,
    HOLD_TAKEN, // this character initiated
    HOLD_MIRROR // partner initiated
};

// follow the partner's facing rules without copying its root offset or
// snapping to its position (current_face_by_action and unit_place_held)
#define HOLD_FOLLOW_FACING 1
// these holds prevent ground actions in unit_can_act
#define HOLD_BLOCK_GROUND_7 7
#define HOLD_BLOCK_GROUND_8 8

// CHAR_MIST and CHAR_MIMIC can attach to a point on another character
#define HOLD_AT_PLACE 10 // attached character
#define HOLD_PLACE_HOST 11 // host character

// holds outside this set make the partner a carrier. HOLD_FOLLOW_FACING
// still skips placement on that carrier
//
// @hack spelling: macro instead of an inline function
#define HOLD_KIND_MAKES_NO_CARRIER(kind)                                       \
    ((kind) == 0 || (kind) == 2 || (kind) == 5 || (kind) == 6 ||               \
     (kind) == 9 || (kind) == HOLD_PLACE_HOST)

// Hold.fresh, in the step the hold begins
#define HOLD_FRESH_TAKEN 1
#define HOLD_FRESH_MIRRORED 2

__declspec(align(16)) struct Hold {
    unsigned char state; // a HoldState
    unsigned char fresh; // a HOLD_FRESH_, or 0 after the first step
    // reset to HOLD_KINDS. rules can supply values up to 15. a mirrored hold
    // uses hold_kind_partners to translate the original kind
    unsigned char kind;
    // start hold actions at the partner's matrix. applies only to
    // holds without carriers
    unsigned char takes_matrix;
    // expire after one step if neither partner carries the other
    unsigned char lapses;
    // attachment part on the carrier, encoded with LINKED_PART or UNIT_WHOLE
    unsigned char part;
    unsigned short held_move; // move for the held character or MOVE_NONE
    unsigned short partner; // partner index
    char pad_a[6];
    Matrix matrix; // transform relative to part
    Unit *unit; // partner
};

// the HoldTarget.kind of an edge of the stage
#define HOLD_TARGET_EDGE 2
// direction relative to body x, within 45 degrees of either sign
#define HOLD_EDGE_ALONG_X 0
#define HOLD_EDGE_AGAINST_X 1

struct HoldTarget {
    unsigned char found;
    unsigned char kept; // retained from last step
    unsigned char first; // edge found on the first search
    unsigned char unit; // UNIT_NONE for an edge
    unsigned char part; // the unit's part nearest point, or UNIT_WHOLE
    // OBJECT_CLASS_POLE, OBJECT_CLASS_WIRE or HOLD_TARGET_EDGE
    unsigned char kind;
    unsigned char mode; // a HOLD_EDGE_, or 0 for an object
    char pad_7[9];
    Vector point;
    Vector way; // edge direction or object x axis
};

// partner selected by a transition this step, or UNITS.
// TRANSITION_COMMAND_CAN_HOLD_PARTNER mistakenly negates the index, so
// hold_partner_mirror can find only unit 0
extern int hold_partner_index;

// set part and matrix for a hold between CHAR_MIST or CHAR_MIMIC and its host.
// a new hold takes the free place nearest the attached character, or place 0 if
// all are taken. once that character has a hold, copy both from current_state.
// return 1 if set, or 0 without changing hold
int hold_place_set(Hold *hold);

// at move start try the partner, hit_by, last target or hit owner.
// ACTION_HOLD_HIT_OWNER tries the owner first. hit reactions grab the
// owner. other actions release the hold except HOLD_MIRROR with no held_move
void current_hold_renew(void);
// try to hold the character at index. attachment points always come from the
// current unit. on failure return 0. an invalid character leaves *to untouched,
// while a missing rule resets it
int hold_take(Hold *to, Unit *unit, unsigned short index);
// try hold_take with a temporary move on the current unit
void hold_take_in_move(unsigned short move, Hold *hold, int index);
// mirror the hold at index even if that hold is inactive. invalid characters
// reset *hold. a kind at or above HOLD_KINDS reads past hold_kind_partners
void hold_mirror(unsigned short index, Hold *hold);
// mirror the hold on the selected partner, if any
void hold_partner_mirror(void);
// with lapses set, release holds without carriers. otherwise release any hold
// whose partner has left it
void current_hold_lapse(void);

// for CHAR_RYU and CHAR_E_RYU, prefer a nearby pole, then a wire, then a ledge.
// ignore other characters
void current_hold_target_choose(void);

// check both files for a rule allowing unit to hold other. if supplied, hold
// receives kind, takes_matrix, lapses, part, held_move and matrix
int hold_find(Hold *hold, Unit *unit, Unit *other);

#endif
