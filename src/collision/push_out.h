#ifndef COLLISION_PUSH_OUT_H
#define COLLISION_PUSH_OUT_H
#include "math/vector.h"

// resolve overlaps found by probe_sphere_sight_all. pass xyz and radius. return
// whether the sphere touched anything initially and write total displacement
// with w set to 1
//
// round n applies only 1/n of the correction, so some overlap can remain. stop
// early once clear. overwrites the shared touch arrays in contact/settle.h
bool sphere_push_out_rounds(const float *sphere, Vector *total,
                            unsigned char rounds);
// use probe_sphere_facing to restrict hits by direction
bool sphere_push_out_rounds_facing(const float *sphere, Vector *total,
                                   const float *direction,
                                   unsigned char rounds);

#endif
