// reciprocal square root, vector normalization and transformation

#include <d3d8types.h>
#include "d3d8/math.h"
#include "d3d8/section.h"
#include "math/float.h"
#include "d3d8/math/vector/values.inc"

// these two lie in the program's own sections, not in Direct3D's
#ifndef NGB_ARM64
#pragma code_seg()
#pragma data_seg()
#pragma const_seg()
#pragma bss_seg()
#endif

float reciprocal_sqrt_scale = RECIPROCAL_SQRT_SCALE_INITIAL;
float reciprocal_sqrt_base = RECIPROCAL_SQRT_BASE_INITIAL;
#ifndef NGB_ARM64
#pragma code_seg("D3D")
#pragma data_seg("D3D_RW")
#pragma const_seg("D3D_RD")
#pragma bss_seg("D3D_ZI")
#endif

float __stdcall reciprocal_sqrt(float x)
{
#ifdef NGB_ARM64
    return reciprocal_sqrt_inline(x);
#else
    unsigned int estimate;
    // @asm operand: fxch puts reciprocal_sqrt_base below the product on the x87
    // stack for subtraction. the compiler would read the base from memory
    // clang-format off
    __asm {
        mov eax, RECIPROCAL_SQRT_BIAS
        sub eax, x
        sar eax, 1
        mov estimate, eax
        fld reciprocal_sqrt_scale
        fmul x
        fld estimate
        fld st(0)
        fmul st(0), st(1)
        fld reciprocal_sqrt_base
        fxch st(3)
        fmulp st(1), st(0)
        fsubp st(2), st(0)
        fmulp st(1), st(0)
        fstp estimate
    }
    // clang-format on
    float r = bits_float(estimate & 0x7fffffff);
    return (3.0F - r * r * x) * r * 0.5F;
#endif
}

void d3d_vector_normalize(D3DVECTOR *v)
{
    float scale = reciprocal_sqrt(v->x * v->x + v->y * v->y + v->z * v->z);
    v->x *= scale;
    v->y *= scale;
    v->z *= scale;
}

// @asm operand: load pointers from the stack, fetching the destination after
// the last source read. intrinsics use register arguments and align the stack
void __stdcall d3d_vector_transform(D3DVECTOR *to, const D3DVECTOR *from,
                                    float w, const D3DMATRIX *matrix)
{
#ifdef NGB_ARM64
    float result[3];
    for (int i = 0; i < 3; i++) {
        result[i] = from->x * matrix->m[0][i] + from->y * matrix->m[1][i] +
                    from->z * matrix->m[2][i] + w * matrix->m[3][i];
    }
    to->x = result[0];
    to->y = result[1];
    to->z = result[2];
#else
    // clang-format off
    __asm {
        mov eax, from
        mov ecx, matrix
        movss xmm2, [eax]
        shufps xmm2, xmm2, 0x00
        mulps xmm2, [ecx]
        movss xmm1, [eax + 4]
        shufps xmm1, xmm1, 0x00
        mulps xmm1, [ecx + 0x10]
        addps xmm2, xmm1
        movss xmm1, [eax + 8]
        shufps xmm1, xmm1, 0x00
        mulps xmm1, [ecx + 0x20]
        addps xmm2, xmm1
        mov eax, to
        movss xmm1, w
        shufps xmm1, xmm1, 0x00
        mulps xmm1, [ecx + 0x30]
        addps xmm2, xmm1
        movlps [eax], xmm2
        shufps xmm2, xmm2, 0x02
        movss [eax + 8], xmm2
    }
    // clang-format on
#endif
}
