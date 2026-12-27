// effects can reserve point lights for a fixed number of steps
#ifndef LIGHTING_EFFECT_LIGHT_H
#define LIGHTING_EFFECT_LIGHT_H

#include <d3d8types.h>

#include "math/vector.h"

#define EFFECT_LIGHT_PRIORITIES 4

// a point light as an effect gives it
struct PointLight {
    union {
        float color[3]; // red, green and blue
        D3DVECTOR color_vector; // the same three floats, to copy as one
    };
    float position[3]; // in the world
    float attenuation[3]; // constant, linear and quadratic, as D3DLIGHT8's
    float range; // in world units
    int priority; // from 0 to EFFECT_LIGHT_PRIORITIES - 1, unchecked
    int group; // 0 or 1. a node takes at most one light of each group
};

struct EffectLight {
    int taken; // 1 while taken
    int left; // the steps left
    int steps; // the steps it was taken for
    PointLight light;
};

#define EFFECT_LIGHTS 32

extern EffectLight effect_lights[EFFECT_LIGHTS];

// copy *light into a free slot for steps updates. return its index or -1 if
// full. the index can be reused immediately after expiry
int effect_light_take(const PointLight *light, int steps);
// effect_light_release, effect_light_set and effect_light_set_color return 1.
// they return 0 where index is out of range or its light isn't taken
int effect_light_release(int index);
int effect_light_set(int index, const PointLight *light);
int effect_light_set_color(int index, float red, float green, float blue);
// remaining steps, -1 for a free slot or 0 for an invalid index
int effect_light_steps_left(int index);
// release expired lights and decrement the remaining lifetimes
void effect_lights_count_down(void);
// choose the nearest reachable light at the highest priority. point.w is the
// node radius. lights 256 units or more from the centre never qualify. return 0
// without changing *found if none qualifies
int effect_light_find(const Vector *point, int *found, int group);
// copy the effect light into one of two slots starting at NODE_LIGHT_EFFECT,
// selected by group. ignore out-of-range indices. the slot need not be active
void node_light_from_effect_light(int index);

#endif
