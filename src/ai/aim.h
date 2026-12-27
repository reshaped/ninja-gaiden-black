#ifndef AI_AIM_H
#define AI_AIM_H

#include "math/vector.h"

#define AIM_NONE 0
#define AIM_POINT 1
#define AIM_TOUCH 2 // aim at a TOUCH_UNANSWERED contact, without a pattern

// each item can aim at a different point around the same target. reach changes
// the distance, turn and tilt change the direction, and lift offsets the result
//
// for periods of at least two, spread order scales reach, turn and tilt from +1
// to -1 and rotates lift by a fraction of a turn per position. lift_shift and
// lift_stride set the order used to decide which points get lift
//
// shorter periods skip the spread and use the point index as the lift order
struct Aim {
    unsigned char state; // an AIM_ state
    // point count, or 0 for unlimited. out-of-range indices use point 0
    unsigned char period;
    unsigned char spread_shift; // spread position of point 0
    // advance this many positions modulo period. when the cycle repeats, start
    // one place later. 0 counts as 1
    unsigned char spread_step;
    unsigned char lift_from; // first rank eligible for lift
    unsigned char lift_shift; // first point in lift order
    // take every lift_stride-th point starting at lift_shift, then repeat from
    // the next point. positions can overlap if lift_stride doesn't divide
    // period. 0 counts as 1
    unsigned char lift_stride;
    char pad_7;
    // angles use the low 16 bits, with ANGLE_TURN per revolution
    int turn; // subtract from the heading toward the target
    int tilt; // added to the elevation
    float reach;
    float lift;
    char pad_18[8];
    Vector point;
};

// return 1 and write three floats, or 0 without writing if the character has no
// state or the requested point is unavailable

// base target, unavailable in AIM_NONE
int aim_point_of(unsigned short index, float *out);
// face_point, valid only when face_point_set is set
int face_point_of(unsigned short index, float *out);
// use the root carrier's aim for an attached character. the root must be a
// character. AIM_NONE and AIM_TOUCH have no pattern
int aim_pattern_point(float *to, unsigned short index, unsigned char n);

#endif
