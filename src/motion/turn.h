#ifndef MOTION_TURN_H
#define MOTION_TURN_H

#include "math/vector.h"

#define LOOK_NOTHING 0
#define LOOK_UNIT 1
#define LOOK_POINT 2 // nothing asks for it

// set by unit_look_target_choose
struct LookTarget {
    float position[4]; // for LOOK_POINT
    unsigned char kind; // a LOOK_ value
    unsigned char unit; // for LOOK_UNIT, its index
    char pad_12[2];
};

#define MOTION_TURNS 5

// on the first step, zero the angles and rate and switch to MOTION_TURN_TOWARD
#define MOTION_TURN_START 0
#define MOTION_TURN_AHEAD 1 // straight ahead
#define MOTION_TURN_TOWARD 2 // its TurnLimit's target
#define MOTION_TURN_HOLD 3 // the last target it had, MotionTurn.held

// each step rotates a part toward its target within a TurnLimit. characters
// start with the first turn assigned to the part in the first limit. all other
// turns start unassigned. MOTION_COMMAND_TURN_SET binds a turn to a part
struct MotionTurn {
    Vector held; // last target in world space
    int tilt; // deviation from straight ahead about x
    int turn; // deviation about y
    int unk_18; // nothing reads it
    // angular error before the last step in TURN_WAY_FLAT
    int swing;
    int rate; // sixteenths of an angle unit per step
    char part; // MOTION_PART_NONE for none
    unsigned char state; // a MOTION_TURN_ value
    unsigned char limit; // the index of its TurnLimit
    char pad_27[9];
};

// while struck_ahead is set, aim at struck_from in place of a unit
#define TURN_TARGET_PLAYER 0
// use LookTarget. LOOK_NOTHING leaves the target unset
#define TURN_TARGET_LOOK 1

#define TURN_WAY_FLAT 0 // about the vertical, from the part's heading
#define TURN_WAY_PART_SPACE 1 // about y and x, from the part's own z
#define TURN_WAY_UNIT_SPACE 2 // about y and x, from the unit's z

// angular limits in the unit's UNIT_OWN_FILE_TURN_LIMITS table
struct TurnLimit {
    int tilt_min; // TURN_WAY_FLAT has no tilt
    int tilt_max;
    int turn_min;
    int turn_max;
    // maximum turn per step. must stay below a quarter turn except in
    // TURN_WAY_FLAT
    int rate_max;
    int rate_step; // rate increase per step in sixteenths
    unsigned char target; // a TURN_TARGET_ value
    unsigned char way; // a TURN_WAY_ value
    // the first limit assigns the first turn. negative part indices leave that
    // turn unassigned
    //
    // when applied, a negative part changes pose angles. other limits change
    // only the part matrix
    char part;
    char pad_1b;
};

#endif
