// MODEL_SECTION_SHAPES stores at most one box, capsule or sphere per mesh in
// mesh coordinates
#ifndef MODEL_SHAPE_H
#define MODEL_SHAPE_H

#include "math/box.h"

// ModelShape.kind. kinds 2, 4 and 6 have no name. cloth passes through them
enum ModelShapeKind {
    MODEL_SHAPE_BOX = 0,
    MODEL_SHAPE_ROUNDED_BOX = 1, // radius is half the z depth
    MODEL_SHAPE_CAPSULE = 3,
    MODEL_SHAPE_SPHERE = 5
};

enum ModelShapeClass {
    MODEL_SHAPE_CLASS_BOX = 0, // kinds 0 to 2
    MODEL_SHAPE_CLASS_CAPSULE = 1, // kinds 3 and 4
    MODEL_SHAPE_CLASS_SPHERE = 2 // kinds 5 and 6
};

// ModelShape.flags: the shape keeps cloth out
#define MODEL_SHAPE_BLOCKS_CLOTH 0x1

// fallback divisor for zero-length cloth and swing segments
#define ZERO_DISTANCE_DIVISOR 1e-8F
// segments along a and b count as parallel when (a.a)(b.b) - (a.b)(a.b) is
// below this value. the dots mean dot products
//
// @hack type: the constant is a double. a float is enough here
#define PARALLEL_LIMIT 1e-8

struct ModelBox {
    Extent x;
    Extent y;
    Extent z;
};

struct ModelSphere {
    float centre[3];
    float radius;
};

// entry i of the section is the shape of mesh i, or null
struct ModelShape {
    union {
        ModelBox box; // for a rounded box too
        AxisCapsule capsule;
        ModelSphere sphere;
    };
    unsigned short kind; // a ModelShapeKind
    unsigned char flags;
    char unk_1b;
    char unk_1c[4];
};

// return the ModelShapeClass of a kind from 0 to 6
int model_shape_class(int kind);

#endif
