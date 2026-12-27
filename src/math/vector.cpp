#include <math.h>
#include "math/angle.h"
#include "math/float_quotient.h"
#include "math/geometry.h"
#include "math/vector.h"

// a vector shorter than this has no length
#define SHORTEST_LENGTH 0.00000001

static inline void wrap_radians(float *angle)
{
    if (*angle > HALF_TURN_RADIANS) {
        *angle -= TURN_RADIANS;
    } else if (*angle < -HALF_TURN_RADIANS) {
        *angle += TURN_RADIANS;
    }
}

Vector axis_x = {
#include "math/vector/axis_x.inc"
};

Vector axis_y = {
#include "math/vector/axis_y.inc"
};

Vector axis_z = {
#include "math/vector/axis_z.inc"
};

Vector axis_w = {
#include "math/vector/axis_w.inc"
};

Vector vector_zero = {0};

float vector_distance(const Vector *a, const Vector *b)
{
    // @hack link: duplicating vector_distance_inline keeps vector_distance out
    // of line in callers such as camera_follow_cut_choose
    Vector between;
    vector_subtract(&between, a, b);
    return sqrt(vector_dot_inline(&between, &between));
}

float vector_distance_squared(const Vector *a, const Vector *b)
{
    return vector_distance_squared_inline(a, b);
}

void __fastcall vector_normalize(Vector *to, const Vector *from)
{
    float length = vector_length(from);
    if (length < SHORTEST_LENGTH) {
        vector_copy3(to, from);
        return;
    }
    vector_scale(to, from, 1.0F / length);
}

void vector_set_length(Vector *to, const Vector *from, float wanted)
{
    float length = vector_length(from);
    if (length < SHORTEST_LENGTH) {
        vector_copy3(to, from);
        return;
    }
    vector_scale(to, from, wanted / length);
}

void vector_reject(Vector *to, const Vector *axis, const Vector *from)
{
    Vector along;
    float dot = vector_dot_inline(axis, from);
    float length_squared = vector_dot_inline(axis, axis);
    Vector cross;
    vector_cross_inline(&cross, axis, from);
    if (vector_dot_inline(&cross, &cross) != 0.0F) {
        if (dot != 0.0F && length_squared != 0.0F) {
            vector_scale(&along, axis, dot / length_squared);
            vector_subtract(to, from, &along);
        } else {
            vector_copy3(to, from);
        }
    } else {
        vector_copy(to, &vector_zero);
    }
}

void vector_blend(Vector *to, const Vector *a, const Vector *b, float weight)
{
    Vector other;
    const Vector *second = &other;
    vector_scale(to, a, weight);
    vector_scale(&other, b, 1.0F - weight);
    to->x += second->x;
    to->y += second->y;
    to->z += second->z;
}

int vector_angle_units(const Vector *a, const Vector *b)
{
    Vector from;
    Vector to;
    vector_normalize(&from, a);
    vector_normalize(&to, b);
    double cosine = vector_dot_inline(&from, &to);
    if (cosine >= 1.0) {
        return 0;
    }
    if (cosine <= -1.0) {
        return ANGLE_HALF_TURN;
    }
    double units = acos(cosine) * ANGLE_TURN;
    FLOAT_DIVIDE(units, TURN_RADIANS);
    return (int)units & (ANGLE_TURN - 1);
}

float vector_angle_radians(const Vector *a, const Vector *b)
{
    Vector from;
    Vector to;
    vector_normalize(&from, a);
    vector_normalize(&to, b);
    double cosine = vector_dot_inline(&from, &to);
    if (cosine >= 1.0) {
        return 0.0F;
    }
    if (cosine <= -1.0) {
        return HALF_TURN_RADIANS;
    }
    return acos(cosine);
}

void vector_turn_and_tilt(const Vector *a, const Vector *b, float *tilt_out,
                          float *turn_out)
{
    float turn = atan2(a->z, a->x) - atan2(b->z, b->x);
    float tilt = atan2(a->y, sqrt(a->x * a->x + a->z * a->z)) -
                 atan2(b->y, sqrt(b->x * b->x + b->z * b->z));
    wrap_radians(&turn);
    wrap_radians(&tilt);
    *turn_out = turn;
    *tilt_out = tilt;
}

float vector_distance_to_line(Vector *nearest, const Vector *start,
                              const Vector *end, const Vector *point)
{
    float dx = end->x - start->x;
    float dy = end->y - start->y;
    float dz = end->z - start->z;
    float dot = (start->x - point->x) * dx + (start->y - point->y) * dy +
                (start->z - point->z) * dz;
    if (dot != 0.0F) {
        // the foot lies t along the line, 0 at start and 1 at end. t is -dot
        // over the line's length squared
        float reciprocal = (dx * dx + dy * dy + dz * dz) * (-1.0F / dot);
        if (reciprocal != 0.0F) {
            float t = 1.0F / reciprocal;
            Vector foot;
            foot.x = t * dx + start->x;
            foot.y = t * dy + start->y;
            foot.z = t * dz + start->z;
            if (nearest) {
                vector_copy3(nearest, &foot);
            }
            return vector_distance(point, &foot);
        }
        if (nearest) {
            vector_copy3(nearest, start);
        }
        return vector_distance(start, point);
    }
    if (nearest) {
        vector_copy3(nearest, start);
    }
    return vector_distance(start, point);
}

// squared tolerance. distances below 0.0001 count as zero
#define SAME_POINT_LIMIT_SQUARED 0.00000001

float vector_offset_along(const Vector *a, const Vector *b,
                          const Vector *direction)
{
    Vector between;
    vector_subtract(&between, a, b);
    float length = vector_length(direction);
    if (vector_length_squared(&between) < SAME_POINT_LIMIT_SQUARED) {
        return 0.0F;
    }
    if (length < SHORTEST_LENGTH) {
        return 0.0F;
    }
    return vector_dot_inline(direction, &between) / length;
}
