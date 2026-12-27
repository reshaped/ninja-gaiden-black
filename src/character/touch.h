// a strike can target a mark on another unit or test the aim point directly.
// the first successful test selects the next move (character/strike.h)
#ifndef CHARACTER_TOUCH_H
#define CHARACTER_TOUCH_H

#include "math/vector.h"
#include "unit/unit.h"

enum TouchState {
    TOUCH_NONE,
    TOUCH_IN_REACH,
    // beyond reach. a previous strike's failed range check can also set this
    TOUCH_PAST_REACH,
    TOUCH_UNANSWERED // selected without testing the strike
};

// Strike.touch selects a targeting mode. a successful test may change it.
// near stops half a unit short. extended allows targets beyond reach.
// limited modes count the turn penalty against reach
#define TOUCH_KIND_NONE 0x00
#define TOUCH_KIND_PAST_REACH 0x02 // fallback when a pull falls short
#define TOUCH_KIND_BULLT_09 0x03
#define TOUCH_KIND_TURNS_ANYWHERE 0x04 // full turn rate even near the y axis

#define TOUCH_KIND_LAND 0x05
#define TOUCH_KIND_LAND_NEAR 0x06
#define TOUCH_KIND_LAND_AHEAD 0x07
#define TOUCH_KIND_LAND_EXTENDED 0x08
#define TOUCH_KIND_LAND_EXTENDED_NEAR 0x09

#define TOUCH_KIND_LEVEL 0x0a
#define TOUCH_KIND_LEVEL_NEAR 0x0b
#define TOUCH_KIND_LEVEL_AHEAD 0x0c
#define TOUCH_KIND_LEVEL_EXTENDED 0x0d
#define TOUCH_KIND_LEVEL_EXTENDED_NEAR 0x0e

#define TOUCH_KIND_LIMITED 0x0f
#define TOUCH_KIND_LIMITED_NEAR 0x10
#define TOUCH_KIND_LIMITED_AHEAD 0x11
#define TOUCH_KIND_LIMITED_EXTENDED 0x12
#define TOUCH_KIND_LIMITED_EXTENDED_NEAR 0x13

#define TOUCH_KIND_TURN 0x14
#define TOUCH_KIND_TURN_EXTENDED 0x15
#define TOUCH_KIND_CIRCLE_POSITIVE 0x16
#define TOUCH_KIND_CIRCLE_NEGATIVE 0x17
#define TOUCH_KIND_TURN_EXTENDED_FIRST 0x18

#define TOUCH_KIND_FACE 0x19
#define TOUCH_KIND_FACE_EXTENDED 0x1a
#define TOUCH_KIND_FACE_CIRCLE_POSITIVE 0x1b
#define TOUCH_KIND_FACE_CIRCLE_NEGATIVE 0x1c
#define TOUCH_KIND_FACE_CONTINUOUS 0x1d
#define TOUCH_KIND_FACE_HEADING 0x1e
#define TOUCH_KIND_FACE_DOWN 0x1f // turn again after a hit
#define TOUCH_KIND_FACE_BULLT_09 0x20

#define TOUCH_KIND_NO_TURN_SYURI 0x21
#define TOUCH_KIND_NO_TURN 0x22
#define TOUCH_KIND_NO_TURN_SKIP_REST 0x23
#define TOUCH_KIND_KEEP_POINT 0x24
#define TOUCH_KIND_KEEP_POINT_PITCH 0x25
#define TOUCH_KIND_AIM 0x26 // test the aim point without keeping a target
#define TOUCH_KIND_SNAP_TURN 0x27
#define TOUCH_KIND_SNAP_TURN_EXTENDED 0x28
#define TOUCH_KIND_PULLS_ONCE 0x29 // set pull along body z only once
#define TOUCH_KIND_ENDING 0x2a // end targeting on success

// landing modes measure from the predicted landing point. level modes use
// horizontal distance. both pull the attacker toward the target
#define TOUCH_KIND_IS_LANDING(kind)                                            \
    ((kind) == TOUCH_KIND_LAND || (kind) == TOUCH_KIND_LAND_NEAR ||            \
     (kind) == TOUCH_KIND_LAND_AHEAD || (kind) == TOUCH_KIND_LAND_EXTENDED ||  \
     (kind) == TOUCH_KIND_LAND_EXTENDED_NEAR)
#define TOUCH_KIND_IS_LEVEL(kind)                                              \
    ((kind) == TOUCH_KIND_LEVEL || (kind) == TOUCH_KIND_LEVEL_NEAR ||          \
     (kind) == TOUCH_KIND_LEVEL_AHEAD ||                                       \
     (kind) == TOUCH_KIND_LEVEL_EXTENDED ||                                    \
     (kind) == TOUCH_KIND_LEVEL_EXTENDED_NEAR ||                               \
     (kind) == TOUCH_KIND_LIMITED || (kind) == TOUCH_KIND_LIMITED_NEAR ||      \
     (kind) == TOUCH_KIND_LIMITED_AHEAD ||                                     \
     (kind) == TOUCH_KIND_LIMITED_EXTENDED ||                                  \
     (kind) == TOUCH_KIND_LIMITED_EXTENDED_NEAR ||                             \
     (kind) == TOUCH_KIND_PULLS_ONCE)
#define TOUCH_KIND_IS_LANDING_OR_LEVEL(kind)                                   \
    (TOUCH_KIND_IS_LANDING(kind) || TOUCH_KIND_IS_LEVEL(kind))
// keep the original point instead of following the target
#define TOUCH_KIND_KEEPS_POINT(kind)                                           \
    ((kind) == TOUCH_KIND_KEEP_POINT || (kind) == TOUCH_KIND_KEEP_POINT_PITCH)
// suppress rotation toward the target
#define TOUCH_KIND_PASSED_OVER(kind)                                           \
    (!(kind) || (kind) == TOUCH_KIND_NO_TURN_SYURI ||                          \
     (kind) == TOUCH_KIND_NO_TURN || (kind) == TOUCH_KIND_NO_TURN_SKIP_REST)

struct Touch {
    unsigned char state; // a TouchState
    unsigned char kind;
    unsigned char unit; // target index or UNITS
    unsigned char mark; // index into unit_mark_points
    char pad_4[0xc];
    Vector point; // with its mark's radius in w
    float distance; // distance from attacker to target
};

// select a target when the strike starts and on each new chain. a test or
// STRIKE_CHAIN can start a different move. track the selected mark between
// searches and clear the touch if the mark disappears.
//
// non-strike moves clear the touch. strikes preserve it while struck_ahead is
// set. leave SIDE_NEUTRAL units unchanged
void current_touch_update(void);
// look for a wall at a distance between low and high along the horizontal
// projection of direction. its normal must lean more than 60 and at most 120
// degrees from vertical and point back within spread. optionally write the
// distance
int wall_probe(const Vector *point, const Vector *direction, float *distance,
               float low, float high, int spread);

// target unit index or UNITS
unsigned short unit_touched(unsigned short index);
// true for a target character in MOVE_SUBCLASS_STRUCK
int unit_touched_is_struck(unsigned short index);

inline void touch_clear(Touch *touch)
{
    touch->state = TOUCH_NONE;
    touch->kind = TOUCH_KIND_NONE;
    touch->unit = UNITS;
    touch->mark = 0;
    vector_set(&touch->point, 0.0F, 0.0F, 0.0F, 0.0F);
    touch->distance = 0.0F;
}

#endif
