// points are row vectors, as in Direct3D. functions ending in _in modify the
// supplied matrix instead of the matrix stack
#ifndef MATH_MATRIX_H
#define MATH_MATRIX_H
#include "math/vector.h"

// rows 1-3 give the transformed x, y and z axes. row 4 is the translation. the
// type has no alignment guarantee. routines that require alignment fault on
// addresses off a 16-byte boundary
struct Matrix {
    union {
        struct {
            float _11, _12, _13, _14;
            float _21, _22, _23, _24;
            float _31, _32, _33, _34;
            float _41, _42, _43, _44;
        };
        float m[16];
    };
};

#ifdef __cplusplus
// scratch for matrix_multiply_rotation and matrix_load_inverse
extern Matrix matrix_work;

// @hack link: replacing static with inline leaves shadow/buffer.cpp with an
// unresolved _CItan call
static inline void matrix_identity(Matrix *matrix)
{
    matrix->m[1] = matrix->m[2] = matrix->m[3] = matrix->m[4] = matrix->m[6] =
        matrix->m[7] = matrix->m[8] = matrix->m[9] = matrix->m[11] =
            matrix->m[12] = matrix->m[13] = matrix->m[14] = 0.0F;
    matrix->m[0] = matrix->m[5] = matrix->m[10] = matrix->m[15] = 1.0F;
}

// both must be aligned
void __fastcall matrix_copy(Matrix *to, const Matrix *from);
// both must be aligned
//
// @hack link: forced inlining keeps moving_turn_toward_touch matching
//
// @asm operand: to and from are each stored to the stack and loaded from it
// into the register the block names
__forceinline void matrix_copy_inline(Matrix *to, const Matrix *from)
{
#ifdef NGB_ARM64
    *to = *from;
#else
    // clang-format off
    __asm {
        mov ecx, to
        mov eax, from
        movaps xmm0, [eax]
        movaps xmm1, [eax + 0x10]
        movaps xmm2, [eax + 0x20]
        movaps xmm3, [eax + 0x30]
        movaps [ecx], xmm0
        movaps [ecx + 0x10], xmm1
        movaps [ecx + 0x20], xmm2
        movaps [ecx + 0x30], xmm3
    }
    // clang-format on
#endif
}
inline void matrix_copy_rotation_inline(float *to, const float *from)
{
    float *t = to;
    const float *f = from;
    *t++ = *f++;
    *t++ = *f++;
    *t++ = *f++;
    t++;
    f++;
    *t++ = *f++;
    *t++ = *f++;
    *t++ = *f++;
    t++;
    f++;
    *t++ = *f++;
    *t++ = *f++;
    *t++ = *f++;
}
inline void matrix_set_axes(Matrix *matrix, const Vector *x, const Vector *y,
                            const Vector *z)
{
    matrix->m[0] = x->x;
    matrix->m[1] = x->y;
    matrix->m[2] = x->z;
    matrix->m[4] = y->x;
    matrix->m[5] = y->y;
    matrix->m[6] = y->z;
    matrix->m[8] = z->x;
    matrix->m[9] = z->y;
    matrix->m[10] = z->z;
}
// from must be aligned. to needn't be, and can be from
//
// @asm operand: from and to are each stored to the stack and loaded from it
// into the register the block names
inline void matrix_transpose(Matrix *to, const Matrix *from)
{
#ifdef NGB_ARM64
    Matrix result;
    for (int i = 0; i < 4; ++i) {
        for (int j = 0; j < 4; ++j) {
            result.m[4 * i + j] = from->m[4 * j + i];
        }
    }
    *to = result;
#else
    // clang-format off
    __asm {
        mov ecx, from
        mov eax, to
        movaps xmm0, [ecx]
        movaps xmm2, [ecx + 0x10]
        movaps xmm3, [ecx + 0x20]
        movaps xmm5, [ecx + 0x30]
        movaps xmm1, xmm0
        movaps xmm4, xmm3
        unpcklps xmm0, xmm2
        unpckhps xmm1, xmm2
        unpcklps xmm3, xmm5
        unpckhps xmm4, xmm5
        movlps [eax], xmm0
        movlps [eax + 8], xmm3
        movhps [eax + 0x10], xmm0
        movhps [eax + 0x18], xmm3
        movlps [eax + 0x20], xmm1
        movlps [eax + 0x28], xmm4
        movhps [eax + 0x30], xmm1
        movhps [eax + 0x38], xmm4
    }
    // clang-format on
#endif
}
// matrix_angle_radians_xyz, but matrix can't be null
//
// @hack spelling: unlike matrix_angle_radians_xyz, take the square root in
// float inside atan2
inline void matrix_angles_float_root(const Matrix *matrix, float *angles)
{
    angles[0] = atan2(matrix->m[6], matrix->m[10]);
    angles[1] = -atan2(matrix->m[2], sqrt(matrix->m[6] * matrix->m[6] +
                                          matrix->m[10] * matrix->m[10]));
    angles[2] = atan2(matrix->m[1], matrix->m[0]);
}
// move matrix by (x, y, z) along its own axes
inline void matrix_translate_xyz_in(float x, float y, float z, Matrix *matrix)
{
    float *m = matrix->m;
    float a, b, c;
    a = m[0] * x;
    b = m[4] * y;
    c = m[8] * z;
    m[12] = a + b + c + m[12];
    m++;
    a = m[0] * x;
    b = m[4] * y;
    c = m[8] * z;
    m[12] = a + b + c + m[12];
    m++;
    a = m[0] * x;
    b = m[4] * y;
    c = m[8] * z;
    m[12] = a + b + c + m[12];
}
// @hack spelling: y_first changes the last two components from x + (y + z) to y
// + (x + z), grouping the x and z products first
inline void matrix_translate_xyz_in_grouped(float x, float y, float z,
                                            Matrix *matrix,
                                            bool y_first = false)
{
    float *m = matrix->m;
    float *axis[] = {&x, &y};
    m[12] = (m[0] * x + (m[4] * y + m[8] * z)) + m[12];
    m++;
    m[12] = (m[4 * y_first] * *axis[y_first] +
             (m[4 * !y_first] * *axis[!y_first] + m[8] * z)) +
            m[12];
    m++;
    m[12] = (m[4 * y_first] * *axis[y_first] +
             (m[4 * !y_first] * *axis[!y_first] + m[8] * z)) +
            m[12];
}
inline void matrix_scale_xz_in(Matrix *matrix, float x, float z)
{
    for (int i = 0; i < 3; i++) {
        matrix->m[i] *= x;
        matrix->m[i + 8] *= z;
    }
}
inline void matrix_scale_xy_in(Matrix *matrix, float x, float y)
{
    for (int i = 0; i < 3; i++) {
        matrix->m[i] *= x;
        matrix->m[i + 4] *= y;
    }
}

// copy only the upper-left 3x3 rotation
void __stdcall matrix_copy_rotation(float *to, const float *from);
// invert a rigid transform. both matrices must be aligned and may alias
void __stdcall matrix_inverse_rigid(Matrix *to, const Matrix *from);
// compose rotations, b first and then a. preserve the other fields.
// the destination may alias either input if neither input is matrix_work.m
void matrix_multiply_rotation(float *to, const float *a, const float *b);
// write a * b and return the destination. apply a first and then b.
// all matrices must be aligned. the destination may alias either input
extern "C" Matrix *__stdcall matrix_product(Matrix *to, const Matrix *a,
                                            const Matrix *b);

// extract x, y and z angles within half a turn of zero. apply them to the
// identity about local z, y, then x to reconstruct the rotation. null selects
// the current matrix
void matrix_angle_units_xyz(int *angles, const Matrix *matrix);
// matrix_angle_units_xyz in radians, from -pi to pi
void matrix_angle_radians_xyz(float *angles, const Matrix *matrix);
// return angles in x, y, z order for a rotation about local z, then x, then y
void matrix_angle_units_yxz(int *angles, const Matrix *matrix);

// interpolate between rigid transforms at t. rotate about one axis and move
// in a straight line. align all three matrices and keep them distinct from the
// current matrix. requires a free stack slot and preserves the current matrix.
//
// rotations half a turn apart give the wrong orientation even at t = 1
void matrix_blend(Matrix *out, const Matrix *from, const Matrix *to, float t);
// undo the matrix rotation on both vectors, reapply yaw and find the angles
// vector_turn_and_tilt gives. requires a 16-byte aligned rigid transform
void matrix_turn_and_tilt(float *tilt_out, float *turn_out, const Vector *a,
                          const Vector *b, const Matrix *matrix);
// orthonormalize the first two rows in their plane, preserving the first row's
// direction. replace the third with their cross product. clear w on all three.
// the matrix must be aligned and the first two rows must be nonparallel
void matrix_orthonormalize(Matrix *matrix);
// any unequal element returns 1. NaN always compares unequal
int matrices_differ(const Matrix *a, const Matrix *b);
#endif

#endif
