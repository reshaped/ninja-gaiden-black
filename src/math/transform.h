// the matrix needs 16-byte alignment. input and output vectors may be unaligned
// and may share storage
#ifndef MATH_TRANSFORM_H
#define MATH_TRANSFORM_H
#include "math/matrix.h"
#include "math/vector.h"

#ifdef NGB_ARM64
#include "arm_transform.h"
#else
// transform (x, y, z, 1) and write all four components. an affine matrix with
// last column (0, 0, 0, 1) leaves w at 1
//
// @hack link: keep the separate argument orders and assembly blocks. forcing
// the first two variants inline preserves the code in
// unit_hinge_clearance_angle and trail_lines_queue
//
// @asm operand: load the pointers from the stack into eax (from, then to) and
// ecx (matrix)
__forceinline void point_transform_inline(float *to, const float *from,
                                          const Matrix *matrix)
{
    // clang-format off
    __asm {
        mov eax, from
        mov ecx, matrix
        movss xmm2, [eax]
        shufps xmm2, xmm2, 0
        mulps xmm2, [ecx]
        movss xmm1, [eax + 4]
        shufps xmm1, xmm1, 0
        mulps xmm1, [ecx + 0x10]
        movss xmm3, [eax + 8]
        shufps xmm3, xmm3, 0
        mulps xmm3, [ecx + 0x20]
        addps xmm2, [ecx + 0x30]
        mov eax, to
        addps xmm2, xmm1
        addps xmm2, xmm3
        movups [eax], xmm2
    }
    // clang-format on
}
// @asm operand: load the pointers from the stack into eax (from, then to) and
// ecx (matrix)
__forceinline void matrix_transform_point(const Matrix *matrix, float *to,
                                          const float *from)
{
    // clang-format off
    __asm {
        mov eax, from
        mov ecx, matrix
        movss xmm2, [eax]
        shufps xmm2, xmm2, 0
        mulps xmm2, [ecx]
        movss xmm1, [eax + 4]
        shufps xmm1, xmm1, 0
        mulps xmm1, [ecx + 0x10]
        movss xmm3, [eax + 8]
        shufps xmm3, xmm3, 0
        mulps xmm3, [ecx + 0x20]
        addps xmm2, [ecx + 0x30]
        mov eax, to
        addps xmm2, xmm1
        addps xmm2, xmm3
        movups [eax], xmm2
    }
    // clang-format on
}
// @asm operand: load the pointers from the stack into eax (from, then to) and
// ecx (matrix)
inline void point_transform_by(float *to, const Matrix *matrix,
                               const float *from)
{
    // clang-format off
    __asm {
        mov eax, from
        mov ecx, matrix
        movss xmm2, [eax]
        shufps xmm2, xmm2, 0
        mulps xmm2, [ecx]
        movss xmm1, [eax + 4]
        shufps xmm1, xmm1, 0
        mulps xmm1, [ecx + 0x10]
        movss xmm3, [eax + 8]
        shufps xmm3, xmm3, 0
        mulps xmm3, [ecx + 0x20]
        addps xmm2, [ecx + 0x30]
        mov eax, to
        addps xmm2, xmm1
        addps xmm2, xmm3
        movups [eax], xmm2
    }
    // clang-format on
}
#endif

inline void matrix_transform_point_from_to(const Matrix *matrix,
                                           const float *from, float *to)
{
    point_transform_inline(to, from, matrix);
}
// @hack link: moving this out of line changes decision_command_run
inline void point_transform(float *to, const float *from, const Matrix *matrix)
{
    point_transform_inline(to, from, matrix);
}

// transform (x, y, z, 0) to ignore translation. write three floats
//
// @asm operand: load the pointers from the stack into eax (from, then to) and
// ecx (matrix)
#ifndef NGB_ARM64
inline void matrix_transform_direction(const Matrix *matrix, float *to,
                                       const float *from)
{
    // clang-format off
    __asm {
        mov eax, from
        movss xmm2, [eax]
        mov ecx, matrix
        shufps xmm2, xmm2, 0
        mulps xmm2, [ecx]
        movss xmm1, [eax + 4]
        shufps xmm1, xmm1, 0
        mulps xmm1, [ecx + 0x10]
        movss xmm3, [eax + 8]
        shufps xmm3, xmm3, 0
        mulps xmm3, [ecx + 0x20]
        addps xmm2, xmm1
        mov eax, to
        addps xmm2, xmm3
        movlps [eax], xmm2
        movhlps xmm2, xmm2
        movss [eax + 8], xmm2
    }
    // clang-format on
}
#endif

inline void direction_transform(float *to, const float *from,
                                const Matrix *matrix)
{
    matrix_transform_direction(matrix, to, from);
}
inline void matrix_transform_direction_from_to(const Matrix *matrix,
                                               const float *from, float *to)
{
    matrix_transform_direction(matrix, to, from);
}

// multiply a row of four floats by the matrix and write four floats
void floats4_transform(float *to, const float *from, const Matrix *matrix);
// same operation on unaligned vectors. return the destination
extern "C" Vector *__stdcall vector_transform(Vector *to, const Vector *from,
                                              const Matrix *matrix);
// @asm operand: load from, matrix and to from the stack into eax in turn
#ifndef NGB_ARM64
inline void vector_transform_inline(Vector *to, const Vector *from,
                                    const Matrix *matrix)
{
    // clang-format off
    __asm {
        mov eax, from
        movups xmm2, [eax]
        mov eax, matrix
        movaps xmm1, xmm2
        shufps xmm2, xmm2, 0
        mulps xmm2, [eax]
        movaps xmm3, xmm1
        shufps xmm1, xmm1, 0x55
        mulps xmm1, [eax + 0x10]
        movaps xmm4, xmm3
        shufps xmm3, xmm3, 0xaa
        mulps xmm3, [eax + 0x20]
        shufps xmm4, xmm4, 0xff
        mulps xmm4, [eax + 0x30]
        mov eax, to
        addps xmm2, xmm1
        addps xmm2, xmm3
        addps xmm2, xmm4
        movups [eax], xmm2
    }
    // clang-format on
}
#endif

#endif
