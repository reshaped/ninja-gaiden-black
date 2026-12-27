// each group defines the lights inside a box on the map
#ifndef LIGHTING_LIGHT_GROUP_H
#define LIGHTING_LIGHT_GROUP_H

#include "lighting/lighting.h"
#include "math/angle.h"

// bounds in map space. rotate about the centre, first around y and then around
// local x
struct TurnedBounds {
    float low[3];
    float high[3];
    // in 65536ths of a turn
    int angle_x;
    int angle_y;
};

struct OrientedBox {
    float size[3];
    float angles[3]; // in degrees, about x, then about its own y and z
    float position[3]; // the centre, in the map's coordinates
};

// D3DLIGHT8 divides colour by constant + linear*d + quadratic*d*d at distance d
struct LightAttenuation {
    float constant;
    float linear;
    float quadratic;
};

// blinking lights switch off every other span. pulsing lights dim and brighten
// as the constant attenuation rises by depth and falls back
//
// only top-level lights flicker. children keep their initial values
struct LightFlicker {
    // minimum blink duration in steps, or the midpoint of the pulse depth range
    float level;
    unsigned short blinks; // 1 for a light that blinks, 0 for one that waves
    unsigned short span; // the span's length. a handler faults on 0
    unsigned short left; // the steps left of the span
    unsigned short off; // 1 while a blinking light is off
    float depth; // how far a waving light dims, chosen anew each span
};

enum LightKind {
    LIGHT_POINT, // LightPoint
    LIGHT_CONE, // LightCone
    LIGHT_BOX, // LightingBox
    LIGHT_BOX_OPEN, // LightingBox, reaching out only from its faces
    LIGHT_ATTENUATED_POINT, // LightPoint, attenuated once for a whole node
    LIGHT_AIMED_POINT, // LightPoint, lighting a node from one direction
    LIGHT_FADED_CONE, // LightFadedCone
    LIGHT_PULSING_POINT, // LightPoint with its flicker
    LIGHT_FLICKERING_CONE, // LightFlickeringCone
    LIGHT_END = -1 // ends a list
};

struct LightPoint {
    float color[3];
    float position[3]; // in the map's coordinates
    LightAttenuation attenuation;
    LightFlicker flicker; // LIGHT_PULSING_POINT only
};

// tilt and turn follow DirectionalLight. theta and phi give the full inner and
// outer cone angles in radians
struct LightCone {
    float color[3];
    int tilt;
    int turn;
    float position[3]; // in the map's coordinates
    LightAttenuation attenuation;
    float theta;
    float phi;
};

// colour fades with distance from the cone axis
struct LightFadedCone {
    float color[3];
    int tilt;
    int turn;
    float position[3];
    float theta;
    float phi;
};

struct LightFlickeringCone : LightCone {
    LightFlicker flicker;
};

// inside the box, use the set's ambient colour and enabled lights. outside,
// blend back to the node's own lighting over the source's reach
struct LightingBox {
    LightingSet set;
    OrientedBox box;
    // fades interpolate these angles but never use them to aim the lights
    int tilt;
    int turn;
    char unk_80[4];
    // CLIP_ mask of open faces. a LIGHT_BOX_OPEN with no open faces lights
    // nothing
    unsigned char faces;
    char pad_85[3];
};

struct LightSource {
    union {
        LightPoint *point;
        LightCone *cone;
        LightFadedCone *faded_cone;
        LightFlickeringCone *flickering_cone;
        LightingBox *box;
        float *values; // untyped access for all light kinds
    };
    signed char kind; // a LightKind
    unsigned char on;
    bool relocated; // children offset converted to a pointer
    char pad_07;
    float reach; // in world units
};

// LIGHT_END terminates each list
struct GroupLight : LightSource {
    // optional child lights, active only while their parent is on
    GroupLight *children;
};

// a null lights pointer terminates the group array
struct LightGroup {
    TurnedBounds bounds;
    GroupLight *lights;
    // only units use these lists. -1 terminates each list
    signed char *linked; // groups that also light its units, or null
    signed char *rooms; // the rooms whose units it lights, or null for all
};

// test a world point against the box in the current map frame
int turned_bounds_contain(TurnedBounds *box, const float *point);

#endif
