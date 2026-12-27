// a fade transfers light between two entries in the same group. the source
// switches off and the destination stays on
#ifndef LIGHTING_LIGHT_FADE_H
#define LIGHTING_LIGHT_FADE_H

#include "lighting/light_group.h"
#include "lighting/lighting.h"

// index into the group, then into each light's children until LIGHT_PATH_END
#define LIGHT_PATH_LENGTH 16
#define LIGHT_PATH_END (-1)

struct LightFade {
    // the path of the light, without its last index
    signed char path[LIGHT_PATH_LENGTH];
    LightSource blend; // stands in for the light while it fades
    // what blend.values points at, with room for any kind's
    float blended[sizeof(LightingBox) / sizeof(float)];
    union {
        struct {
            LightSource *light;
            LightSource *sibling;
        };
        LightSource *pair[2];
    };
    // the sibling's index in the light's list, or -1 while the fade is free
    short sibling_index;
    short index; // the light's index in its list, the last of its path
    short steps; // the fade's length
    short left; // the steps left of the fade
};

#define LIGHT_FADES 32

extern LightFade light_fades[LIGHT_FADES];

// start the fade in both groups and unit_groups. both arrays must contain the
// same path and sibling index. the lights must match in kind, with the source
// on and idle and the sibling off
//
// a full pool drops the request. the blend replaces the light at that path in
// every group
void light_fades_start(int group, const int *path, int other, int steps);
// source weight is left / steps. zero steps selects the sibling immediately
//
// theta, phi and all flicker fields except level retain old slot values. zero
// theta lights nothing and zero flicker span faults unless paused. the blend
// never sets faces, so LIGHT_BOX_OPEN goes dark during a fade
void light_fade_apply(LightFade *fade);

#endif
