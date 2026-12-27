// matrix multiplication

#include <d3d8types.h>
#include "d3d8/math.h"
#include "d3d8/section.h"

// @asm operand: load pointers from the stack, fetching the destination only
// after the last read of b. each row of a is read four times. intrinsics use
// register arguments, align the stack and read each row once
void __stdcall d3d_matrix_multiply(D3DMATRIX *to, const D3DMATRIX *a,
                                   const D3DMATRIX *b)
{
#ifdef NGB_ARM64
    // the four row products accumulate in order before any destination write
    D3DMATRIX product;
    for (int i = 0; i < 4; i++) {
        for (int j = 0; j < 4; j++) {
            float value = a->m[i][0] * b->m[0][j];
            for (int k = 1; k < 4; k++) {
                value += a->m[i][k] * b->m[k][j];
            }
            product.m[i][j] = value;
        }
    }
    *to = product;
#else
    // clang-format off
    __asm {
        mov eax, a
        mov ecx, b
        movaps xmm2, [eax]
        shufps xmm2, xmm2, 0x00
        mulps xmm2, [ecx]
        movaps xmm1, [eax]
        shufps xmm1, xmm1, 0x55
        mulps xmm1, [ecx + 0x10]
        movaps xmm0, [eax]
        shufps xmm0, xmm0, 0xaa
        mulps xmm0, [ecx + 0x20]
        addps xmm2, xmm1
        movaps xmm1, [eax]
        shufps xmm1, xmm1, 0xff
        mulps xmm1, [ecx + 0x30]
        addps xmm2, xmm0
        movaps xmm3, [eax + 0x10]
        shufps xmm3, xmm3, 0x00
        addps xmm2, xmm1
        mulps xmm3, [ecx]
        movaps xmm1, [eax + 0x10]
        shufps xmm1, xmm1, 0x55
        mulps xmm1, [ecx + 0x10]
        movaps xmm0, [eax + 0x10]
        shufps xmm0, xmm0, 0xaa
        mulps xmm0, [ecx + 0x20]
        addps xmm3, xmm1
        movaps xmm1, [eax + 0x10]
        shufps xmm1, xmm1, 0xff
        mulps xmm1, [ecx + 0x30]
        addps xmm3, xmm0
        movaps xmm4, [eax + 0x20]
        shufps xmm4, xmm4, 0x00
        addps xmm3, xmm1
        mulps xmm4, [ecx]
        movaps xmm1, [eax + 0x20]
        shufps xmm1, xmm1, 0x55
        mulps xmm1, [ecx + 0x10]
        movaps xmm0, [eax + 0x20]
        shufps xmm0, xmm0, 0xaa
        mulps xmm0, [ecx + 0x20]
        addps xmm4, xmm1
        movaps xmm1, [eax + 0x20]
        shufps xmm1, xmm1, 0xff
        mulps xmm1, [ecx + 0x30]
        addps xmm4, xmm0
        movaps xmm5, [eax + 0x30]
        shufps xmm5, xmm5, 0x00
        addps xmm4, xmm1
        mulps xmm5, [ecx]
        movaps xmm1, [eax + 0x30]
        shufps xmm1, xmm1, 0x55
        mulps xmm1, [ecx + 0x10]
        movaps xmm0, [eax + 0x30]
        shufps xmm0, xmm0, 0xaa
        mulps xmm0, [ecx + 0x20]
        addps xmm5, xmm1
        movaps xmm1, [eax + 0x30]
        shufps xmm1, xmm1, 0xff
        mulps xmm1, [ecx + 0x30]
        mov ecx, to
        addps xmm5, xmm0
        addps xmm5, xmm1
        movaps [ecx], xmm2
        movaps [ecx + 0x10], xmm3
        movaps [ecx + 0x20], xmm4
        movaps [ecx + 0x30], xmm5
    }
    // clang-format on
#endif
}
