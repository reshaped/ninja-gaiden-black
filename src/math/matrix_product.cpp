#include "math/matrix.h"

Matrix *__stdcall matrix_product(Matrix *to, const Matrix *a, const Matrix *b)
{
#ifdef NGB_ARM64
    Matrix result;
    const float *am = a->m;
    const float *bm = b->m;
    for (int row = 0; row < 4; row++) {
        float a0 = am[row * 4 + 0];
        float a1 = am[row * 4 + 1];
        float a2 = am[row * 4 + 2];
        float a3 = am[row * 4 + 3];
        for (int col = 0; col < 4; col++) {
            result.m[row * 4 + col] = a0 * bm[0 + col] + a1 * bm[4 + col] +
                                      a2 * bm[8 + col] + a3 * bm[12 + col];
        }
    }
    *to = result;
    return to;
#else
    // @asm operand: effect_sohei_magic_item_draw keeps values in xmm6 and xmm7
    // across its call. the block leaves them alone
    // clang-format off
    __asm {
        mov eax, a
        mov ecx, b
        movaps xmm2, [eax]
        shufps xmm2, xmm2, 0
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
        shufps xmm3, xmm3, 0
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
        shufps xmm4, xmm4, 0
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
        shufps xmm5, xmm5, 0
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
    return to;
#endif
}
