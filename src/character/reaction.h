// reaction tables select the defender's response to a hit, including rotation
// and launch velocity
#ifndef CHARACTER_REACTION_H
#define CHARACTER_REACTION_H

#include "math/vector.h"

struct Blow;
struct Unit;

// special values of Reaction.move
#define REACTION_NONE 0xffff // ignore the hit
#define REACTION_STAY 0xfffe // take the hit with ACTION_NONE
#define REACTION_PARRY_IN_PLACE 0xfffd // parry without starting a move

// compare the incoming strike against Reaction.strike
#define REACTION_STRIKE_ANY 0
#define REACTION_STRIKE_KIND 1 // exact kind
#define REACTION_STRIKE_CLASS 2 // same class
#define REACTION_STRIKE_OTHER_CLASS 3 // different class

// final_test packs the test into five low bits and the health word for
// REACTION_FINAL_WORD_EMPTY into three high bits
#define REACTION_FINAL_TEST_MASK 0x1f
#define REACTION_FINAL_WORD_SHIFT 5

// test 0 always passes
#define REACTION_FINAL_PART_Z_DOWN 1 // negative y on rule_part's z axis
#define REACTION_FINAL_PART_Y_DOWN 2
// the heading space's y leans 135 degrees or more from straight up
#define REACTION_FINAL_UPENDED 3
#define REACTION_FINAL_WALL_NEAR 4
#define REACTION_FINAL_WALL 5 // near or far
#define REACTION_FINAL_NEAR 6
#define REACTION_FINAL_OWN 7
#define REACTION_FINAL_NO_HEALTH 8
#define REACTION_FINAL_WORD_EMPTY 9
// a successful press test requests a restart of the attacker's input queue.
// FREE also requires health and no hold. JUMP_FREE rejects slot_0_recent
#define REACTION_FINAL_JUMP 10
#define REACTION_FINAL_SPECIAL_ATTACK 11
#define REACTION_FINAL_SLOT_0 12
#define REACTION_FINAL_JUMP_FREE 13
#define REACTION_FINAL_SPECIAL_ATTACK_FREE 14
#define REACTION_FINAL_SLOT_0_FREE 15
// compare the requested BLOW_SIDE_ against side or, for FACE tests, face
#define REACTION_FINAL_AHEAD 16
#define REACTION_FINAL_BEHIND 17
#define REACTION_FINAL_SIDE_PLUS_X 18
#define REACTION_FINAL_SIDE_MINUS_X 19
#define REACTION_FINAL_FACE_PLUS_X 20
#define REACTION_FINAL_FACE_MINUS_X 21
// requires jump_recent, slot_0_recent and ITEM_USE_TECHNIQUES_2 on the owner
#define REACTION_FINAL_JUMP_SLOT_0_TECHNIQUES 22
#define REACTION_FINAL_LEVEL_2 23 // requires HIT_LEVEL_REACTION_2
#define REACTION_FINAL_LEVEL_4 24 // requires HIT_LEVEL_REACTION_4
// attacker lies 65 to 115 degrees from vertical
#define REACTION_FINAL_ATTACKER_LEVEL 25

#define REACTION_LEVELS 10 // launch directions

// align the unit's local x or z axis with the projected hit direction or its
// reverse for AWAY. HALVED skips turns up to 60 degrees and halves larger ones.
// turn code zero leaves the orientation unchanged
#define REACTION_TURN_Z_AWAY 1
#define REACTION_TURN_Z 2
#define REACTION_TURN_X_AWAY 3
#define REACTION_TURN_X 4
#define REACTION_TURN_Z_AWAY_HALVED 5
#define REACTION_TURN_Z_HALVED 6
#define REACTION_TURN_X_AWAY_HALVED 7
#define REACTION_TURN_X_HALVED 8

// select the first reaction that passes every test. lists have no sentinel, so
// the last record must accept any hit
struct Reaction {
    // UNIT_TEST_MASK selects an additional check on step counts, part, item or
    // owner. item class_id and component use test_a here
    unsigned short condition;
    unsigned short value;
    unsigned short test_a;
    unsigned short test_b;
    unsigned char strike_test; // a REACTION_STRIKE_
    unsigned char final_test; // a REACTION_FINAL_ and a health word
    unsigned char strike;
    char pad_b;
    unsigned short move; // reaction move
    unsigned char turn; // a REACTION_TURN_, or 0
    unsigned char level; // launch direction below REACTION_LEVELS
};

// pass the hit stored on unit. write the local rotation axis and angle in
// radians. a zero angle skips the turn. leave both outputs untouched for a
// non-character
void reaction_turn(Vector *axis, float *angle, Blow *blow, Unit *unit);
// write the launch direction. return 0 without writing if the reaction or level
// is missing
int blow_level_direction(Vector *direction, Blow *blow);
// launch speed or 0 if blow_level_direction fails
float blow_level_rate(Blow *blow);
// return the matching reaction or null. unit must be a character. a recent
// press test sets queue_restart on marked if supplied. the rumble lookup
// marks a temporary copy
Reaction *unit_reaction_for_blow(Blow *marked, Unit *unit, Blow *blow);

#endif
