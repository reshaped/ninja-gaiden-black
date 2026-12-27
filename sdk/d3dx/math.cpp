// matrix transpose, scaling, rotation about Z and multiplication

#include <d3dx8math.h>
#ifndef NGB_ARM64
#include "d3dx/section.h"
#endif

static inline void d3dx_sin_cos(float angle, float *sine, float *cosine)
{
#ifdef NGB_ARM64
    *sine = sin(angle);
    *cosine = cos(angle);
#else
    // @asm opcode: fsincos
    // clang-format off
    __asm {
        mov eax, sine
        mov edx, cosine
        fld angle
        fsincos
        fstp dword ptr [edx]
        fstp dword ptr [eax]
    }
    // clang-format on
#endif
}

Matrix *__stdcall D3DXMatrixTranspose(Matrix *out, const Matrix *m)
{
    float above = m->_12;
    out->_12 = m->_21;
    out->_21 = above;
    above = m->_13;
    out->_13 = m->_31;
    out->_31 = above;
    above = m->_14;
    out->_14 = m->_41;
    out->_41 = above;
    above = m->_23;
    out->_23 = m->_32;
    out->_32 = above;
    above = m->_24;
    out->_24 = m->_42;
    out->_42 = above;
    above = m->_34;
    out->_34 = m->_43;
    out->_43 = above;
    if (out != m) {
        out->_11 = m->_11;
        out->_22 = m->_22;
        out->_33 = m->_33;
        out->_44 = m->_44;
    }
    return out;
}

Matrix *__stdcall D3DXMatrixScaling(Matrix *out, float x, float y, float z)
{
    // @hack spelling: one chained assignment zeros all twelve off-diagonal
    // elements before the diagonal. each element could get its own
    // assignment in order
    out->_12 = out->_13 = out->_14 = out->_21 = out->_23 = out->_24 = out->_31 =
        out->_32 = out->_34 = out->_41 = out->_42 = out->_43 = 0.0F;
    out->_11 = x;
    out->_22 = y;
    out->_33 = z;
    out->_44 = 1.0F;
    return out;
}

Matrix *__stdcall D3DXMatrixRotationZ(Matrix *out, float angle)
{
    float sine, cosine;
    d3dx_sin_cos(angle, &sine, &cosine);
    out->_11 = cosine;
    out->_12 = sine;
    out->_13 = 0.0F;
    out->_14 = 0.0F;
    out->_21 = -sine;
    out->_22 = cosine;
    out->_23 = 0.0F;
    out->_24 = 0.0F;
    out->_31 = 0.0F;
    out->_32 = 0.0F;
    out->_33 = 1.0F;
    out->_34 = 0.0F;
    out->_41 = 0.0F;
    out->_42 = 0.0F;
    out->_43 = 0.0F;
    out->_44 = 1.0F;
    return out;
}

Matrix *__stdcall D3DXMatrixMultiply(Matrix *out, const Matrix *a,
                                     const Matrix *b)
{
#ifdef NGB_ARM64
    // the x87 adds alternate products, then the two sums. matrix_product adds
    // them in line, which can give another last bit
    Matrix product;
    for (int row = 0; row < 16; row += 4) {
        for (int column = 0; column < 4; column++) {
            const float *from = a->m + row;
            const float *to = b->m + column;
            product.m[row + column] = (from[2] * to[8] + from[0] * to[0]) +
                                      (from[1] * to[4] + from[3] * to[12]);
        }
    }
    *out = product;
    return out;
#else
    Matrix copy;

    // if out == b and out != a, read each column of b before overwriting it.
    // otherwise read each row of a before writing that row of out. if all three
    // pointers match, use a copy of b
    if (b == out) {
        if (a != out) {
            // @asm opcode: ffree
            // clang-format off
            __asm {
                mov ebx, out
                mov ecx, a
                mov edx, b
                mov edi, -4
            column:
                mov esi, -16
                fld dword ptr [edx + edi * 4 + 0x10]
                fld dword ptr [edx + edi * 4 + 0x20]
                fld dword ptr [edx + edi * 4 + 0x30]
                fld dword ptr [edx + edi * 4 + 0x40]
            column_row:
                fld st(3)
                fmul dword ptr [ecx + esi * 4 + 0x40]
                fld st(3)
                fmul dword ptr [ecx + esi * 4 + 0x44]
                fld st(3)
                fmul dword ptr [ecx + esi * 4 + 0x48]
                fld st(3)
                fmul dword ptr [ecx + esi * 4 + 0x4c]
                fxch st(3)
                faddp st(1), st
                fxch st(2)
                faddp st(1), st
                faddp st(1), st
                fstp dword ptr [ebx + esi * 4 + 0x40]
                add esi, 4
                jnz column_row
                ffree st(3)
                ffree st(2)
                ffree st(1)
                ffree st(0)
                lea ebx, [ebx + 4]
                inc edi
                jnz column
            }
            // clang-format on
            return out;
        }
        copy = *b;
        b = &copy;
    }
    // @asm opcode: ffree
    // clang-format off
    __asm {
        mov ebx, out
        mov ecx, a
        mov edx, b
        mov edi, -4
    row:
        mov esi, -4
        fld dword ptr [ecx]
        fld dword ptr [ecx + 4]
        fld dword ptr [ecx + 8]
        fld dword ptr [ecx + 0xc]
    row_column:
        fld st(3)
        fmul dword ptr [edx + esi * 4 + 0x10]
        fld st(3)
        fmul dword ptr [edx + esi * 4 + 0x20]
        fld st(3)
        fmul dword ptr [edx + esi * 4 + 0x30]
        fld st(3)
        fmul dword ptr [edx + esi * 4 + 0x40]
        fxch st(3)
        faddp st(1), st
        fxch st(2)
        faddp st(1), st
        faddp st(1), st
        fstp dword ptr [ebx + esi * 4 + 0x10]
        inc esi
        jnz row_column
        ffree st(3)
        ffree st(2)
        ffree st(1)
        ffree st(0)
        lea ecx, [ecx + 0x10]
        lea ebx, [ebx + 0x10]
        inc edi
        jnz row
    }
    // clang-format on
    return out;
#endif
}
