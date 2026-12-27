// a model can turn individual parts toward a target within angular limits
#ifndef CHARACTER_LOOK_H
#define CHARACTER_LOOK_H

#include "character/info.h"
#include "math/vector.h"

struct LookLimits;
struct Unit;

#define PART_LOOKS 16 // maximum tracked parts per character

#define LOOK_FOLLOW 0 // track the character's LookTarget
// interpolate from slide_from to slide_to over slide_time
#define LOOK_SLIDE 1
#define LOOK_SLIDE_2 2 // same as LOOK_SLIDE, never set

// rotations use math/angle.h units
struct PartLook {
    float slide_to[4];
    float slide_from[4];
    // target in world space
    union {
        Vector target;
        float target_floats[4];
    };
    // node position in world space
    union {
        Vector origin;
        float origin_floats[3];
    };
    char pad_40[16];
    int tilt_last; // previous node rotation
    int turn_last;
    // rotation from the node's facing to the target
    int tilt;
    int turn;
    LookLimits *limits; // limits from the unit file, or null
    float slide_time; // duration in steps
    float slide_left;
    unsigned short part;
    short parent; // parent part to keep clear of the target
    unsigned short index; // index in part_looks
    unsigned char mode; // a LOOK_ mode
    char pad_73[13];
};

extern PartLook part_looks[CHARACTERS][PART_LOOKS]; // by Unit.record

// clear all rotations and set every part of this character to LOOK_FOLLOW
void part_looks_reset(unsigned char record);
// call with the part's node matrix current. advance the look by one frame
// unless paused and rotate the matrix accordingly
void part_look_step(Unit *unit, int part, int index);

#endif
