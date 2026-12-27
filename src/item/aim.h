// aim an item at a point or adjust its target to land inside a part
#ifndef ITEM_AIM_H
#define ITEM_AIM_H
#include "math/matrix.h"
#include "math/vector.h"

struct Unit;

// values match ModelShapeKind
enum PartReachKind {
    PART_REACH_BOX,
    PART_REACH_ROUNDED_BOX,
    PART_REACH_2,
    PART_REACH_CAPSULE,
    PART_REACH_4,
    PART_REACH_SPHERE
};

// the fields of ModelShape used for aiming, in part coordinates
//
// @hack link: sharing ModelShape and its enum changes code generation in other
// files, including ssato_14_flicker_start
struct PartReach {
    union {
        struct {
            float axis; // the capsule's axis: AXIS_X, AXIS_Y or AXIS_Z
            // the centre on the other two axes, in AxisCapsule's order
            float centre_a;
            float centre_b;
        };
        // a sphere's centre
        struct {
            float x;
            float y;
            float z;
        };
    };
    float radius;
    float low; // a capsule's ends along its axis
    float high;
    unsigned short kind; // a PartReachKind
    char pad_1a[2];
};

// build a rotation from game angles in local z, y, x order (indices 2, 1, 0).
// the output must be 16-byte aligned
void matrix_from_angles(Matrix *to, const int *angles);
// find the yaw in angles[1] and pitch in angles[0] that point the local z axis
// at point. both angles are in radians. (0, 0, 0) targets (0, 0, 1) instead.
// sets position[3] to 1. matrix must be 16-byte aligned
void matrix_point_angles(float *angles, float *position, const float *point,
                         const Matrix *matrix);

// both calls require a model and a part index below UNIT_PARTS

// aim 90% of the way to the surface along the ray from the sphere centre or the
// capsule's low end to point. a zero-length ray gives the world origin. other
// shapes leave point unchanged. return -1 for a missing shape and 0 otherwise
int unit_part_aim_point(Vector *point, struct Unit *unit, int part);
// the node must be visible and have a shape. parts below part_count also need
// part_used set
struct PartReach *unit_part_shape(struct Unit *unit, int part);

#endif
