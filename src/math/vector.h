// aligned SSE loads require a 16-byte boundary for Vector. float pointers have
// no such requirement. functions preserve w unless documented otherwise
#ifndef MATH_VECTOR_H
#define MATH_VECTOR_H
#include <math.h>

#ifdef NGB_ARM64
// scalar operations also handle vectors after odd counts of triangles
typedef struct Vector {
#else
typedef __declspec(align(16)) struct Vector {
#endif
    float x;
    float y;
    float z;
    float w; // 1 in a point, 0 in a direction
} Vector;

#define AXIS_X 0
#define AXIS_Y 1
#define AXIS_Z 2

#ifdef __cplusplus
inline void floats4_set(float *to, float x, float y, float z, float w)
{
    to[0] = x;
    to[1] = y;
    to[2] = z;
    to[3] = w;
}
inline void floats4_clear(float *to)
{
    to[0] = 0.0F;
    to[1] = 0.0F;
    to[2] = 0.0F;
    to[3] = 0.0F;
}

inline void floats3_copy(float *to, const float *from)
{
    to[0] = from[0];
    to[1] = from[1];
    to[2] = from[2];
}

// the dot product of x, y and z
//
// @asm operand: read a and b from the stack into ebx and ecx. return the result
// through the local float dot
inline float vector_dot_inline(const Vector *a, const Vector *b)
{
#ifdef NGB_ARM64
    return (a->x * b->x + a->y * b->y) + a->z * b->z;
#else
    float dot;
    // clang-format off
    __asm {
        mov ebx, a
        mov ecx, b
        movaps xmm0, [ebx]
        mulps xmm0, [ecx]
        movaps xmm1, xmm0
        shufps xmm1, xmm1, 0x39
        addss xmm0, xmm1
        shufps xmm1, xmm1, 0x39
        addss xmm0, xmm1
        movss dot, xmm0
    }
    // clang-format on
    return dot;
#endif
}

// @hack link: moving this out of line changes transition_command_run
inline float vector_dot(const Vector *a, const Vector *b)
{
    return vector_dot_inline(a, b);
}

// @hack link: define this after vector_length to preserve the order of their
// out-of-line copies
inline float vector_length_squared(const Vector *vector);

inline float vector_length(const Vector *vector)
{
    return sqrtf(vector_length_squared(vector));
}

inline float vector_length_squared(const Vector *vector)
{
    return vector_dot_inline(vector, vector);
}

// the dot product along the ground
inline float vector_dot_xz(const Vector *a, const Vector *b)
{
    return a->x * b->x + a->z * b->z;
}

inline float length_xz(float x, float z)
{
    return sqrt(x * x + z * z);
}

// set w to 1
inline void point_set(Vector *to, float x, float y, float z)
{
    to->x = x;
    to->y = y;
    to->z = z;
    to->w = 1.0F;
}

inline void vector_set_xyz(Vector *to, float x, float y, float z)
{
    to->x = x;
    to->y = y;
    to->z = z;
}

#ifdef NGB_ARM64
#include "arm_vector.h"
#else
// a + b including w
//
// @asm operand: load both input pointers and the output pointer from the stack
inline void vector_add_all(Vector *to, const Vector *a, const Vector *b)
{
    // clang-format off
    __asm {
        mov eax, a
        mov edx, b
        mov ecx, to
        movaps xmm0, [eax]
        addps xmm0, [edx]
        movaps [ecx], xmm0
    }
    // clang-format on
}

// a - b including w
//
// @asm operand: load both input pointers and the output pointer from the stack
inline void vector_subtract_all(Vector *to, const Vector *a, const Vector *b)
{
    // clang-format off
    __asm {
        mov eax, a
        mov edx, b
        mov ecx, to
        movaps xmm0, [eax]
        subps xmm0, [edx]
        movaps [ecx], xmm0
    }
    // clang-format on
}

// scale xyz. a finite input w becomes zero
//
// @asm operand: load both pointers and the scale from the stack
inline void vector_scale(Vector *to, const Vector *from, float scale)
{
    // clang-format off
    __asm {
        mov eax, from
        mov ecx, to
        movaps xmm0, [eax]
        movss xmm1, scale
        shufps xmm1, xmm1, 0x40
        mulps xmm0, xmm1
        movaps [ecx], xmm0
    }
    // clang-format on
}

// scale all four components
//
// @asm operand: load both pointers and the scale from the stack
inline void vector_scale_all(Vector *to, const Vector *from, float scale)
{
    // clang-format off
    __asm {
        mov eax, from
        mov ecx, to
        movaps xmm0, [eax]
        movss xmm1, scale
        shufps xmm1, xmm1, 0
        mulps xmm0, xmm1
        movaps [ecx], xmm0
    }
    // clang-format on
}

// cross product of a and b. output may alias either input. finite w values give
// w = 0

// @asm operand: load both input pointers and the output pointer from the stack
inline void vector_cross(Vector *to, const Vector *a, const Vector *b)
{
    // clang-format off
    __asm {
        mov eax, a
        mov edx, b
        mov ecx, to
        movaps xmm0, [eax]
        movaps xmm1, [edx]
        movaps xmm2, [eax]
        shufps xmm2, xmm2, 0xc9
        mulps xmm2, xmm1
        shufps xmm1, xmm1, 0xc9
        mulps xmm0, xmm1
        subps xmm0, xmm2
        shufps xmm0, xmm0, 0xc9
        movaps [ecx], xmm0
    }
    // clang-format on
}
// @hack link: keep this inline in effect_hyoga_lower_update
//
// @asm operand: load both input pointers and the output pointer from the stack
__forceinline void vector_cross_inline(Vector *to, const Vector *a,
                                       const Vector *b)
{
    // clang-format off
    __asm {
        mov eax, a
        mov edx, b
        mov ecx, to
        movaps xmm0, [eax]
        movaps xmm1, [edx]
        movaps xmm2, [eax]
        shufps xmm2, xmm2, 0xc9
        mulps xmm2, xmm1
        shufps xmm1, xmm1, 0xc9
        mulps xmm0, xmm1
        subps xmm0, xmm2
        shufps xmm0, xmm0, 0xc9
        movaps [ecx], xmm0
    }
    // clang-format on
}

// copy all four components
//
// @asm operand: load both pointers from the stack
inline void vector_copy(Vector *to, const Vector *from)
{
    // clang-format off
    __asm {
        mov eax, from
        mov ecx, to
        movaps xmm0, [eax]
        movaps [ecx], xmm0
    }
    // clang-format on
}
#endif

inline void vector_copy3(Vector *to, const Vector *from)
{
    to->x = from->x;
    to->y = from->y;
    to->z = from->z;
}

inline void vector_subtract(Vector *to, const Vector *a, const Vector *b)
{
    to->x = a->x - b->x;
    to->y = a->y - b->y;
    to->z = a->z - b->z;
}
inline void vector_add(Vector *to, const Vector *a, const Vector *b)
{
    to->x = a->x + b->x;
    to->y = a->y + b->y;
    to->z = a->z + b->z;
}

inline void vector_set(Vector *to, float x, float y, float z, float w)
{
    to->x = x;
    to->y = y;
    to->z = z;
    to->w = w;
}

// rotation order is z, x, y. set w to 0
inline void turn_set(Vector *to, float about_z, float about_x, float about_y)
{
    to->x = about_x;
    to->y = about_y;
    to->z = about_z;
    to->w = 0.0F;
}

inline void floats3_add(float *to, const float *a, const float *b)
{
    to[0] = a[0] + b[0];
    to[1] = a[1] + b[1];
    to[2] = a[2] + b[2];
}
inline void floats3_subtract(float *to, const float *a, const float *b)
{
    to[0] = a[0] - b[0];
    to[1] = a[1] - b[1];
    to[2] = a[2] - b[2];
}
inline void floats3_multiply(float *to, const float *a, const float *b)
{
    to[0] = a[0] * b[0];
    to[1] = a[1] * b[1];
    to[2] = a[2] * b[2];
}
inline void floats3_copy_stepped(float *to, const float *from)
{
    float *t = to;
    const float *f = from;
    *t++ = *f++;
    *t++ = *f++;
    *t++ = *f++;
}
inline void floats3_add_stepped(float *to, const float *a, const float *b)
{
    float *t = to;
    const float *f = a;
    const float *g = b;
    *t++ = *f++ + *g++;
    *t++ = *f++ + *g++;
    *t++ = *f++ + *g++;
}

float vector_distance(const Vector *a, const Vector *b);
float vector_distance_squared(const Vector *a, const Vector *b);
inline float vector_distance_inline(const Vector *a, const Vector *b)
{
    Vector between;
    vector_subtract(&between, a, b);
    return sqrt(vector_dot_inline(&between, &between));
}
inline float vector_distance_squared_inline(const Vector *a, const Vector *b)
{
    Vector between;
    vector_subtract(&between, a, b);
    return vector_dot_inline(&between, &between);
}

// lengths below 0.00000001 count as zero

// normalize in place or into a separate vector. finite w becomes 0. for zero
// length, copy only x, y and z
void __fastcall vector_normalize(Vector *to, const Vector *from);
// like vector_normalize with a target length of wanted
void vector_set_length(Vector *to, const Vector *from, float wanted);

// project perpendicular to axis. zero or parallel inputs give vector_zero
// including w
void vector_reject(Vector *to, const Vector *axis, const Vector *from);
// a * weight + b * (1 - weight). finite w in a gives w = 0. output may alias a
// but must be distinct from b
void vector_blend(Vector *to, const Vector *a, const Vector *b, float weight);
// angle between a and b, 0 to ANGLE_HALF_TURN. zero vectors count as
// perpendicular
int vector_angle_units(const Vector *a, const Vector *b);
// the same in radians, from 0 to pi
float vector_angle_radians(const Vector *a, const Vector *b);
// signed angles from b to a in radians, -pi to pi. tilt is positive when a
// points higher. turn about y is positive from x toward z
void vector_turn_and_tilt(const Vector *a, const Vector *b, float *tilt_out,
                          float *turn_out);
// signed distance from b to a along direction, which need not be normalized.
// return zero for a zero direction or points within 0.0001 of each other
float vector_offset_along(const Vector *a, const Vector *b,
                          const Vector *direction);
// scale only the component along direction. scale 1 leaves the destination
// untouched, so use the same vector for input and output in that case
void vector_scale_along(Vector *to, const Vector *from, const Vector *direction,
                        float scale);

// unit basis vectors
extern Vector axis_x;
extern Vector axis_y;
extern Vector axis_z;
extern Vector axis_w;
extern Vector vector_zero;
#endif

#endif
