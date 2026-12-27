// axis-aligned box tests. spheres store radius in w
#ifndef COLLISION_BOX_H
#define COLLISION_BOX_H
#include "math/box.h"
#include "math/vector.h"

// hit is optional. a crossing can report the exit face. if both endpoints lie
// inside, copy the starting point into hit
bool segment_box_hit(const AxisBox *box, const Vector *from, const Vector *to,
                     Vector *hit);
// from->w sets the radius. hit optionally receives a point within that distance
// of the box. edge-only contact can be missed
bool capsule_box_hit(const AxisBox *box, const Vector *from, const Vector *to,
                     Vector *hit);
bool box_touches_sphere(const AxisBox *box, const Vector *sphere);
// expand each axis by the radius and MESH_BOX_MARGIN. corners and edges can
// give false positives
bool box_near_sphere(const AxisBox *box, const Vector *sphere);
// return the distance and write the nearest point to out. inside the box, copy
// the input including w and return 0. out can alias point. a NaN can leave both
// results undefined
float box_nearest(const AxisBox *box, const Vector *point, Vector *out);

#endif
