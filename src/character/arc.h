// speeds are in world units per step
#ifndef CHARACTER_ARC_H
#define CHARACTER_ARC_H

#include "math/vector.h"

struct Unit;

// downward acceleration per step
#define UNIT_GRAVITY 0.006F
// ACTION_ADVANCE_UNLESS_IN_REACH and ACTION_VERTICAL_JUMP
#define UNIT_GRAVITY_STRONG 0.012F
#define UNIT_GRAVITY_STRONGEST 0.03F // in ACTION_DROP

// on descent through height, to[0..2] receives the landing point and *steps the
// flight time. either output may be null. return 0 without writing if the arc
// never reaches height. a unit already falling below height can return 1, with
// negative steps
int unit_arc_landing(Unit *unit, float *to, const float *position,
                     const float *velocity, float *steps, float height);
// gravity for the current action. null or non-character units use UNIT_GRAVITY
float unit_gravity(Unit *unit);
// write the launch velocity for a jump of distance along way, preserving w.
// height measures the peak above the straight line to the landing point
void unit_jump_velocity(Vector *to, Unit *unit, const Vector *way, float height,
                        float distance);

#endif
