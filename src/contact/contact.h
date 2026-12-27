// each unit keeps its own record of strikes, other units and surfaces touched
// this step
#ifndef CONTACT_CONTACT_H
#define CONTACT_CONTACT_H
#include "math/vector.h"

#define CONTACT_STRIKES 4
#define CONTACT_PAIRS 8
#define CONTACT_POINTS 32
// strikes beyond the fourth overwrite pairs[0..5]. the resulting pairs can
// refer to unrelated units or indices past UNITS
#define CONTACT_STRIKES_SEARCHED 8

// ContactPoint.other for a stage
#define CONTACT_STAGE 0xff

// part IDs are UNIT_WHOLE for marks attached directly to the unit
typedef struct ContactStrike ContactStrike;
struct ContactStrike {
    // unit vector pushing the item away from the target. (0, 0, 0, 1) for zero
    // penetration or hits involving only box tests
    Vector push;
    Vector point; // contact point
    unsigned short carrier_move;
    unsigned short striker_move;
    unsigned char used;
    unsigned char striker; // item index
    unsigned char striker_part; // item part
    unsigned char part; // target part
    unsigned char carrier; // carrier index or the item itself
    char pad_29[7];
};

// both units record a pair for a strike, push or touch
typedef struct ContactPair ContactPair;
struct ContactPair {
    unsigned char used;
    unsigned char other; // other unit's index
    unsigned char other_part; // part index or UNIT_WHOLE
    unsigned char own_part; // part index or UNIT_WHOLE
    char pad_4[12];
    // for a push, the direction other moves. for a touch, the outward normal of
    // other. both have unit length unless the push is zero, which gives (0, 0,
    // 0, 1). strikes leave the previous value intact
    Vector direction;
};

// a point where a unit touched a stage or an object
typedef struct ContactPoint ContactPoint;
struct ContactPoint {
    unsigned char used;
    unsigned char other; // the object's index, or CONTACT_STAGE
    unsigned char part; // the object's part, or UNIT_WHOLE for a stage
    char pad_3;
    unsigned short surface; // a surface word (collision/mesh.h)
    char pad_6[10];
    Vector point;
    Vector normal; // outward normal
};

// used is 1 for active records. non-solid characters keep their points between
// steps
typedef struct UnitContacts UnitContacts;
struct UnitContacts {
    ContactStrike strikes[CONTACT_STRIKES];
    ContactPair pairs[CONTACT_PAIRS];
    ContactPoint points[CONTACT_POINTS];
};

#endif
