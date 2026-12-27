// random values and points on spheres, circles, boxes, cylinders and capsules
#ifndef MATH_RANDOM_H
#define MATH_RANDOM_H
#include <stdlib.h>

#include "math/box.h"
#include "math/vector.h"

// uniform in [0, 1)
inline float random_fraction(void)
{
    float value = (float)rand();
    value *= 1.0F / (RAND_MAX + 1);
    return value;
}
#define RANDOM_FRACTION() (rand() * (1.0F / (RAND_MAX + 1)))
// offset by up to half the range in either direction
inline float random_around(float base, float range)
{
    float value = (random_fraction() - 0.5F) * range;
    return value + base;
}
// [low, high). evaluates low twice
#define RANDOM_RANGE(low, high) (((high) - (low)) * random_fraction() + (low))

// [0, limit), or 0 for a zero limit. values above 65538 overflow
int random_below(int limit);

// these functions set w to 1 unless noted. direction must be nonzero

// centred at the origin, biased toward both poles on y
void vector_random_sphere(Vector *to, float radius);
// sample the hemisphere facing direction, biased toward its pole
void vector_random_hemisphere(Vector *to, const Vector *direction,
                              float radius);
// restrict the hemisphere to a cone of half-angle pi/2 - climb_least radians
void vector_random_cone(Vector *to, const Vector *direction, float radius,
                        float climb_least);
// unit vector within spread radians of +y. preserves w
void vector_random_about_y(Vector *to, float spread);
// sample a circle in the plane perpendicular to direction at the origin.
// return the angle in radians from 0 to 2 pi
float vector_random_circle(Vector *to, const Vector *direction, float radius);
// each face is equally likely regardless of area
void vector_random_extents_face(Vector *to, const Extent *extents);
// sample the curved side between centre and centre + direction. rim gets the
// corresponding point on the base circle with w set to 1. preserves to->w and
// overwrites the current matrix
void vector_random_cylinder(Vector *to, Vector *rim, const Vector *centre,
                            const Vector *direction, float radius);
// sample the capsule surface. preserves w and ignores kind
void vector_random_axis_capsule(Vector *to, const AxisCapsule *capsule,
                                int kind);

#endif
