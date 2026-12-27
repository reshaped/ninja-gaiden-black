// matrix inversion by cofactors

#include <d3d8types.h>
#include "d3d8/math.h"
#include "d3d8/section.h"
#include "math/float.h"
#include "math/float_step.h"

// x_i, y_i, z_i and w_i are row i of matrix. xy_ij is the determinant of rows i
// and j in columns 0 and 1, and zw_ij in columns 2 and 3. a_ij is row i and
// column j of the adjugate, the inverse times matrix's determinant
int __stdcall d3d_matrix_invert(D3DMATRIX *out, const D3DMATRIX *matrix,
                                int full)
{
    float x0 = matrix->m[0][0];
    float y0 = matrix->m[0][1];
    float x1 = matrix->m[1][0];
    float y1 = matrix->m[1][1];
    float x2 = matrix->m[2][0];
    float y2 = matrix->m[2][1];

    float xy01, xy02, xy03, xy12, xy13, xy23;
    float a20, a21, a22, a23, a30, a31, a32, a33;
    float y3, z0, w0, z1, z2, z3;
    float &a20_ref = a20, &a21_ref = a21, &a22_ref = a22, &a23_ref = a23;
    float &a30_ref = a30, &a31_ref = a31, &a32_ref = a32, &a33_ref = a33;
    float &y3_ref = y3, &w0_ref = w0;
    float &xy01_ref = xy01, &xy02_ref = xy02, &xy03_ref = xy03;
    float &xy12_ref = xy12, &xy13_ref = xy13, &xy23_ref = xy23;
    float &z0_ref = z0, &z1_ref = z1, &z2_ref = z2, &z3_ref = z3;
    float x3 = matrix->m[3][0];
    y3_ref = matrix->m[3][1];
    xy01_ref = x0 * y1 - x1 * y0;
    xy02_ref = x0 * y2 - x2 * y0;
    xy03_ref = x0 * y3 - x3 * y0;
    xy12_ref = x1 * y2 - x2 * y1;
    xy13_ref = x1 * y3 - x3 * y1;
    xy23_ref = x2 * y3 - x3 * y2;

    // y1 to y3 hold column 3's w1 to w3 until column 1 is read again
    z0_ref = matrix->m[0][2];
    w0_ref = matrix->m[0][3];
    z1_ref = matrix->m[1][2];
    y1 = matrix->m[1][3];
    z2_ref = matrix->m[2][2];
    y2 = matrix->m[2][3];
    z3_ref = matrix->m[3][2];
    y3 = matrix->m[3][3];

    a33_ref = xy12 * z0 - xy02 * z1 + xy01 * z2;
    a32_ref = xy03 * z1 - xy01 * z3 - xy13 * z0;
    a31_ref = xy23 * z0 - xy03 * z2 + xy02 * z3;
    a30_ref = xy13 * z2 - xy12 * z3 - xy23 * z1;
    a23_ref = xy02 * y1 - xy01 * y2 - xy12 * w0;
    a22_ref = xy13 * w0 - xy03 * y1 + xy01 * y3;
    a21_ref = xy03 * y2 - xy02 * y3 - xy23 * w0;
    a20_ref = xy23 * y1 - xy13 * y2 + xy12 * y3;
    float zw01 = z0 * y1 - z1 * w0;
    float zw02 = z0 * y2 - z2 * w0;
    float zw03 = z0 * y3 - z3 * w0;
    float zw12 = z1 * y2 - z2 * y1;
    float zw13 = z1 * y3 - z3 * y1;
    float zw23 = z2 * y3 - z3 * y2;

    // @hack redundant: columns 0 and 1 reread, with only y1 to y3 changed
    x0 = matrix->m[0][0];
    y0 = matrix->m[0][1];
    x1 = matrix->m[1][0];
    y1 = matrix->m[1][1];
    x2 = matrix->m[2][0];
    y2 = matrix->m[2][1];
    x3 = matrix->m[3][0];
    y3 = matrix->m[3][1];

    // z0 to z3 take the adjugate's row 0. w0 and y1 to y3 take its row 1.
    // x3 takes the determinant
    z3 = zw02 * y1 - zw01 * y2 - zw12 * y0;
    z2 = zw13 * y0 - zw03 * y1 + zw01 * y3;
    z1 = zw03 * y2 - zw02 * y3 - zw23 * y0;
    z0 = zw23 * y1 - zw13 * y2 + zw12 * y3;
    y3 = zw12 * x0 - zw02 * x1 + zw01 * x2;
    y2 = zw03 * x1 - zw01 * x3 - zw13 * x0;
    y1 = zw23 * x0 - zw03 * x2 + zw02 * x3;
    w0 = zw13 * x2 - zw12 * x3 - zw23 * x1;
    // @hack type: widens z3 to double, in separate parentheses, instead of
    // using the float product
    x3 = FLOAT_STEP(((double)z3) * x3) + z2 * x2 + z1 * x1 + z0 * x0;

    if (x3 == 0.0F) {
        return -1;
    }
    // @hack spelling: each arm stores entry k,k, then j,k and k,j for every j
    // past k, instead of storing row by row
    if (full) {
        // compute 1 / det from the reciprocal square root of det squared and
        // its sign
        // @bug arithmetic: for abs(det) >= 2^64, squaring overflows and the
        // output contains NaNs or infinities. below 2^(-63), the square is
        // subnormal or zero and the inverse can be underscaled
        x3 = bits_float((float_bits(x3) & 0x80000000) |
                        float_bits(reciprocal_sqrt(x3 * x3)));
        out->m[0][0] = x3 * z0;
        out->m[1][0] = x3 * w0;
        out->m[0][1] = x3 * z1;
        out->m[2][0] = x3 * a20;
        out->m[0][2] = x3 * z2;
        out->m[3][0] = x3 * a30;
        out->m[0][3] = x3 * z3;
        out->m[1][1] = x3 * y1;
        out->m[2][1] = x3 * a21;
        out->m[1][2] = x3 * y2;
        out->m[3][1] = x3 * a31;
        out->m[1][3] = x3 * y3;
        out->m[2][2] = x3 * a22;
        out->m[3][2] = x3 * a32;
        out->m[2][3] = x3 * a23;
        out->m[3][3] = x3 * a33;
    } else {
        // @hack type: casts float addresses to read and flip the signs instead
        // of using float_bits and bits_float
        unsigned int sign = *(unsigned int *)&x3 & 0x80000000;
        *(unsigned int *)&z0 ^= sign;
        out->m[0][0] = z0;
        *(unsigned int *)&w0 ^= sign;
        out->m[1][0] = w0;
        *(unsigned int *)&z1 ^= sign;
        out->m[0][1] = z1;
        *(unsigned int *)&a20 ^= sign;
        out->m[2][0] = a20;
        *(unsigned int *)&z2 ^= sign;
        out->m[0][2] = z2;
        *(unsigned int *)&a30 ^= sign;
        out->m[3][0] = a30;
        *(unsigned int *)&z3 ^= sign;
        out->m[0][3] = z3;
        *(unsigned int *)&y1 ^= sign;
        out->m[1][1] = y1;
        *(unsigned int *)&a21 ^= sign;
        out->m[2][1] = a21;
        *(unsigned int *)&y2 ^= sign;
        out->m[1][2] = y2;
        *(unsigned int *)&a31 ^= sign;
        out->m[3][1] = a31;
        *(unsigned int *)&y3 ^= sign;
        out->m[1][3] = y3;
        *(unsigned int *)&a22 ^= sign;
        out->m[2][2] = a22;
        *(unsigned int *)&a32 ^= sign;
        out->m[3][2] = a32;
        *(unsigned int *)&a23 ^= sign;
        out->m[2][3] = a23;
        *(unsigned int *)&a33 ^= sign;
        out->m[3][3] = a33;
    }
    return 0;
}
