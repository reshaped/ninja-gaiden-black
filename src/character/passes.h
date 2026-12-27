#ifndef CHARACTER_PASSES_H
#define CHARACTER_PASSES_H

#include "math/vector.h"

// ACTION_DROP records one position shared by all characters. decision programs
// substitute it for the target unless struck_ahead is set. a later unit_sense
// in any other action clears it before the programs run
struct HeldPoint {
    unsigned short on;
    unsigned short left; // remaining unit_sense calls
    char pad_4[0xc];
    Vector point;
};
#define HELD_POINT_COUNT 5

extern HeldPoint held_point;

// play_task runs each pass on all units before starting the next pass, in
// declaration order. each call sets current_unit or clears it and returns for
// an invalid character

// snapshot the character, set input_on and update the hit_cooldown and
// struck_ahead timers. advance the move and resolve links, hits, contact and
// chains. CONTACT_SELF can heal or damage the character here
void unit_sense(unsigned short index);
// if Ryu and a non-Ryu opponent hit each other with carried items in the same
// step, discard the incoming hit on Ryu
void unit_item_clash_settle(unsigned short index);
// probe the stage and choose the move, facing, aim and hold. a character with
// no move only runs current_step_reset. a non-solid character resets and runs
// its program
void unit_act(unsigned short index);
// at motion start the former carrier's RULE_KIND_RELEASED_MOVE can start a move
// on the released character or reattach it to follow the carrier's motion. both
// paths copy the former carrier's held items
void unit_released_rule_apply(unsigned short index);
// a newly held character starts held_move, mirrors the hold as HOLD_MIRROR and
// discards its pending hit
void unit_fresh_hold_mirror(unsigned short index);
// when the carrier starts a motion, apply its RULE_KIND_HUNG_MOVE to the
// hanging character. start the specified move or inherit the carrier's motion.
// copy the carrier's held items in either case
void unit_hung_rule_apply(unsigned short index);
// update holds, links, counters and defeat state. RULE_KIND_DROP_STEP schedules
// unit_drop
void unit_counts_step(unsigned short index);

#endif
