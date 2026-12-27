#ifndef UNIT_LOOK_LIMITS_H
#define UNIT_LOOK_LIMITS_H

#define LOOK_EDGES 8

// rest direction without a target, one unit ahead of the part
#define LOOK_REST_LEVEL 0 // at the height of the part's origin
#define LOOK_REST_AHEAD 1

// angles in 65536ths of a turn
struct LookCorner {
    int tilt;
    int turn;
};

// one entry per look in UNIT_OWN_FILE_LOOK_LIMITS
struct LookLimits {
    // convex boundary enclosing zero tilt and turn. consecutive corners define
    // an edge
    LookCorner corners[LOOK_EDGES + 1];
    // maximum turn from the previous facing toward the target, in 65536ths of a
    // revolution. clamp larger angles to this limit
    int limit;
    char unk_4c[0x14];
    // LOOK_REST_ mode
    unsigned char kind;
    char unk_61[0xf];
};

#endif
