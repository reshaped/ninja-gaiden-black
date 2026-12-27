#include <math.h>
#include <stdlib.h>
#include "math/angle.h"
#include "math/box.h"
#include "math/float_word.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/rotate.h"
#include "math/transform.h"
#include "math/vector.h"

#define BOX_FACES 6

// vector_random_extents_face for a box given by its low corner and its size
void vector_random_box_face(Vector *to, const Vector *corner,
                            const Vector *size)
{
    float x;
    float y;
    float z;
    switch (rand() % BOX_FACES) {
    case 0:
        x = 0.0F;
        y = size->y * RANDOM_FRACTION();
        z = size->z * RANDOM_FRACTION();
        break;
    case 1:
        x = size->x;
        y = size->y * RANDOM_FRACTION();
        z = size->z * RANDOM_FRACTION();
        break;
    case 2:
        x = size->x * RANDOM_FRACTION();
        y = 0.0F;
        z = size->z * RANDOM_FRACTION();
        break;
    case 3:
        x = size->x * RANDOM_FRACTION();
        y = size->y;
        z = size->z * RANDOM_FRACTION();
        break;
    case 4:
        x = size->x * RANDOM_FRACTION();
        y = size->y * RANDOM_FRACTION();
        z = 0.0F;
        break;
    case 5:
        x = size->x * RANDOM_FRACTION();
        y = size->y * RANDOM_FRACTION();
        z = size->z;
        break;
    }
    to->x = corner->x + x;
    to->y = corner->y + y;
    to->z = corner->z + z;
    to->w = 1.0F;
}

void vector_random_extents_face(Vector *to, const Extent *extents)
{
    Vector corner;
    Vector size;
    Vector far_corner;
    vector_set(&corner, extents[0].low, extents[1].low, extents[2].low, 0.0F);
    far_corner.x = extents[0].high;
    far_corner.y = extents[1].high;
    far_corner.z = extents[2].high;
    size.w = 0.0F;
    vector_subtract(&size, &far_corner, &corner);
    vector_random_box_face(to, &corner, &size);
}

void vector_random_sphere(Vector *to, float radius)
{
    float turn = RANDOM_FRACTION() * TURN_RADIANS;
    float climb = RANDOM_FRACTION() * TURN_RADIANS;
    float turn_sine = sin(turn);
    float turn_cosine = cos(turn);
    float climb_cosine = cos(climb);
    // @hack link: keep parentheses around each product for
    // effect_sumau_burst_update
    point_set(to, (turn_cosine * climb_cosine * radius), (sin(climb) * radius),
              (turn_sine * climb_cosine * radius));
}

// @hack link: substituting sin_cos_sine_first changes effect_daina_hit_update
static inline void sin_cos_sine_first_widened(float radians, float *sine,
                                              float *cosine)
{
    float s = (float)sin((double)radians);
    float c = (float)cos((double)radians);
    *sine = s;
    *cosine = c;
}

// a point on the capsule about centre whose segment runs half_length either way
// along axis, an AXIS_. to's w stays
//
// @hack link: dropping the unused kind argument changes
// effect_weapon_overlay_emit
void vector_random_capsule(Vector *to, const Vector *centre, float radius,
                           float half_length, int axis, int kind)
{
    float turn_sine, turn_cosine;
    float climb_sine, climb_cosine;
    float turn = random_fraction() * TURN_RADIANS;
    sin_cos_sine_first_widened(turn, &turn_sine, &turn_cosine);
    // past half_length either way, the point lies on that end's half sphere
    float height = (RANDOM_FRACTION() - 0.5F) * (radius + half_length) * 2.0F;
    if (height > half_length) {
        float climb = random_fraction() * HALF_TURN_RADIANS;
        sin_cos_sine_first_widened(climb, &climb_sine, &climb_cosine);
    } else if (height < -half_length) {
        float climb = random_fraction() * HALF_TURN_RADIANS;
        sin_cos_sine_first_widened(-climb, &climb_sine, &climb_cosine);
    }
    Vector above;
    Vector below;
    switch (axis) {
    case AXIS_Z:
        if (height > half_length) {
            above.x = climb_cosine * turn_sine * radius;
            above.y = climb_cosine * turn_cosine * radius;
            above.z = climb_sine * radius;
            to->x = centre->x + above.x;
            to->y = centre->y + above.y;
            to->z = centre->z + above.z + half_length;
        } else if (height < -half_length) {
            below.x = climb_cosine * turn_sine * radius;
            below.y = climb_cosine * turn_cosine * radius;
            below.z = climb_sine * radius;
            to->x = centre->x + below.x;
            to->y = centre->y + below.y;
            to->z = centre->z - half_length + below.z;
        } else {
            to->x = centre->x + turn_sine * radius;
            to->y = centre->y + turn_cosine * radius;
            to->z = centre->z + height;
        }
        break;
    case AXIS_Y:
        if (height > half_length) {
            above.x = climb_cosine * turn_cosine * radius;
            above.y = climb_sine * radius;
            above.z = climb_cosine * turn_sine * radius;
            to->x = centre->x + above.x;
            to->y = centre->y + above.y + half_length;
            to->z = centre->z + above.z;
        } else if (height < -half_length) {
            below.x = climb_cosine * turn_cosine * radius;
            below.y = climb_sine * radius;
            below.z = climb_cosine * turn_sine * radius;
            to->x = centre->x + below.x;
            to->y = centre->y - half_length + below.y;
            to->z = centre->z + below.z;
        } else {
            to->x = centre->x + turn_cosine * radius;
            to->y = centre->y + height;
            to->z = centre->z + turn_sine * radius;
        }
        break;
    case AXIS_X:
        if (height > half_length) {
            above.x = climb_sine * radius;
            above.y = climb_cosine * turn_sine * radius;
            above.z = climb_cosine * turn_cosine * radius;
            to->x = centre->x + above.x + half_length;
            to->y = centre->y + above.y;
            to->z = centre->z + above.z;
        } else if (height < -half_length) {
            below.x = climb_sine * radius;
            below.y = climb_cosine * turn_sine * radius;
            below.z = climb_cosine * turn_cosine * radius;
            to->x = centre->x - half_length + below.x;
            to->y = centre->y + below.y;
            to->z = centre->z + below.z;
        } else {
            to->x = centre->x + height;
            to->y = centre->y + turn_sine * radius;
            to->z = centre->z + turn_cosine * radius;
        }
        break;
    }
}

void vector_random_cylinder(Vector *to, Vector *rim, const Vector *centre,
                            const Vector *direction, float radius)
{
    Vector pivot;
    Vector offset;
    float turn = RANDOM_FRACTION() * TURN_RADIANS;
    float along = RANDOM_FRACTION();
    vector_cross_inline(&pivot, &axis_y, direction);
    vector_normalize(&pivot, &pivot);
    matrix_load_base();
    matrix_move(&centre->x);
    float angle = vector_angle_radians(&axis_y, direction);
    matrix_rotate_axis_in(&matrix_current, &pivot.x, sin(angle), cos(angle));
    vector_scale(&offset, &axis_x, radius);
    matrix_rotate_y_radians(turn);
    matrix_transform_point(&matrix_current, &rim->x, &offset.x);
    vector_scale(&offset, direction, along);
    vector_add(to, rim, &offset);
}

void vector_random_axis_capsule(Vector *to, const AxisCapsule *capsule,
                                int kind)
{
    Vector centre;
    vector_set(&centre, 0.0F, 0.0F, 0.0F, 0.0F);
    unsigned int axis = (unsigned int)FLOAT_WORD(capsule->axis);
    float half_length = (capsule->high - capsule->low) * 0.5F;
    float middle = (capsule->high + capsule->low) * 0.5F;
    switch (axis) {
    case AXIS_X:
        centre.x = middle;
        centre.y = capsule->centre_b;
        centre.z = capsule->centre_a;
        break;
    case AXIS_Y:
        centre.x = capsule->centre_a;
        centre.y = middle;
        centre.z = capsule->centre_b;
        break;
    case AXIS_Z:
        centre.x = capsule->centre_a;
        centre.y = capsule->centre_b;
        centre.z = middle;
        break;
    }
    vector_random_capsule(to, &centre, capsule->radius, half_length, axis,
                          kind);
}
