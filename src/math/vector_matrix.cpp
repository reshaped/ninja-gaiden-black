#include "math/curve.h"
#include "math/matrix.h"
#include "math/transform.h"
#include "math/vector.h"

Vector *__stdcall catmull_rom_point(Vector *out, const Vector *p0,
                                    const Vector *p1, const Vector *p2,
                                    const Vector *p3, float s)
{
    float s2 = s * s;
    float s3 = s * s2;
    float w0 = 2.0F * s2 - s3 - s;
    float w1 = 3.0F * s3 - 5.0F * s2 + 2.0F;
    float w2 = 4.0F * s2 - 3.0F * s3 + s;
    float w3 = s3 - s2;

    out->x = 0.5F * (w0 * p0->x + w1 * p1->x + w2 * p2->x + w3 * p3->x);
    out->y = 0.5F * (w0 * p0->y + w1 * p1->y + w2 * p2->y + w3 * p3->y);
    out->z = 0.5F * (w0 * p0->z + w1 * p1->z + w2 * p2->z + w3 * p3->z);
    return out;
}

Vector *__stdcall vector_transform(Vector *to, const Vector *from,
                                   const Matrix *matrix)
{
#ifdef NGB_ARM64
    vector_transform_inline(to, from, matrix);
    return to;
#else
    // @hack link: duplicating vector_transform_inline keeps vector_transform
    // out of line in callers such as cave_distortion_draw
    // @asm operand: from, matrix and to are each loaded from the stack into
    // eax, one after another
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
    // @hack implicit: the return register still holds the destination pointer
#endif
}
