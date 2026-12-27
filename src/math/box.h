// axis-aligned boxes and capsules, and boxes rotated about a corner
#ifndef MATH_BOX_H
#define MATH_BOX_H
#include "math/vector.h"

struct AxisBox {
    Vector corner; // its lowest x, y and z
    Vector size; // 0 or more along each axis
};

// write the centre as three floats
inline void axis_box_centre(const AxisBox *box, float *to)
{
    to[0] = box->corner.x + box->size.x * 0.5F;
    to[1] = box->corner.y + box->size.y * 0.5F;
    to[2] = box->corner.z + box->size.z * 0.5F;
}

// a box's reach along one axis
struct Extent {
    float low;
    float high;
};

// low and high are the centres of the hemispherical caps
struct AxisCapsule {
    float axis; // AXIS_X, AXIS_Y or AXIS_Z
    // coordinates perpendicular to the axis, in zy, xz or xy order for
    // x, y or z respectively
    float centre_a;
    float centre_b;
    float radius;
    float low;
    float high;
};

// a box turned about its corner
struct TurnedBox {
    float corner[3];
    float size[3]; // along its own axes
    // store degrees in xyz order. apply local rotations about y, x, then z
    float angles[3];
};

#endif
