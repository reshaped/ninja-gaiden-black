// decals: meshes laid flat on a surface, which age and fade
#ifndef EFFECT_DECAL_H
#define EFFECT_DECAL_H

#include "math/vector.h"

struct Model;
struct Unit;

// while it is 0, the decals neither fade nor end by their age
extern int decals_age;

// free every decal
void decals_reset(void);
// place a decal facing along normal. return 1 on success or 0 if all 50 slots
// are in use. shift position randomly by up to 0.05 along normal. the slope of
// the incoming velocity (toward) sets the rotation around normal.
//
// valid kinds are 0, EFFECT_BLOOD, EFFECT_DEFEAT, 0xcc and 0xcd. other kinds
// leave the mesh and size unset. kind 0xcd also draws later meshes by mistake.
//
// decals_step marks source in unit_used_by_effects until the decal expires. a
// null source causes an out-of-bounds write.
//
// pass unit to attach the decal or null for a fixed position. the position
// follows the unit's movement and rotation, but the normal stays fixed. a unit
// already rotated at placement gets the wrong facing
int decal_add(const Vector *normal, const Vector *toward, Model *model,
              unsigned short kind, Unit *source, Unit *unit, Vector *position);

// each returns 0 when no decal is in use, else 1

// age and fade the decals. one ends after 120 steps, or after 240 while scene
// 0xb plays. it also ends once its model is released. by a shipped bug, a decal
// laid after one has ended for its model or its mesh can end early
int decals_step(void);
// queue the decals' draws. a decal whose model lacks its mesh ends instead
int decals_queue(void);

#endif
