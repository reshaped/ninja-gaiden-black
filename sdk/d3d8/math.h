// Direct3D scalar, vector and matrix operations
#ifndef D3D8_MATH_H
#define D3D8_MATH_H
#include <d3d8types.h>

#include "math/float.h"

extern D3DMATRIX identity_transform;

// truncate toward zero. values outside the int range return 0x80000000
int __stdcall float_truncate(float x);
float __stdcall float_cosine(float x); // x is in radians
float __stdcall float_exp(float x);
float __stdcall float_log(float x); // the natural logarithm

// compute lighting coefficients for specular power or spotlight falloff. near
// 2^(31/3), about 1290, interpolation starts reading past both tables
void __stdcall power_curve_fit(float power, float *first, float *second);

// approximate 1 / sqrt(x) for positive normal inputs. zero returns a large
// finite number and infinity returns negative infinity
float __stdcall reciprocal_sqrt(float x);
// normalize v in place. a zero vector stays zero
void d3d_vector_normalize(D3DVECTOR *v);
// transform the source vector with w as its fourth component. the source and
// destination may coincide. matrix requires 16-byte alignment
void __stdcall d3d_vector_transform(D3DVECTOR *to, const D3DVECTOR *from,
                                    float w, const D3DMATRIX *matrix);
// multiply a by b. all three matrices need 16-byte alignment. the destination
// can alias either input
void __stdcall d3d_matrix_multiply(D3DMATRIX *to, const D3DMATRIX *a,
                                   const D3DMATRIX *b);
// out may alias matrix. a zero determinant returns -1 without changing *out.
// otherwise store the result and return zero. full selects the inverse.
// clearing full scales the inverse by abs(det) for normals that are normalized
// later. the full inverse loses accuracy for abs(det) >= 2^64 or abs(det) <
// 2^(-63)
int __stdcall d3d_matrix_invert(D3DMATRIX *out, const D3DMATRIX *matrix,
                                int full);

// reciprocal_sqrt's first refinement turns an estimate r into
// r * (reciprocal_sqrt_base - reciprocal_sqrt_scale * x * r * r)
extern float reciprocal_sqrt_scale;
extern float reciprocal_sqrt_base;

// three times a float's exponent bias, in the exponent's bits
#define RECIPROCAL_SQRT_BIAS 0xbe800000

// estimate the reciprocal square root from (RECIPROCAL_SQRT_BIAS -
// float_bits(x)) >> 1. the sign can be wrong, so clear it after the first
// refinement and apply one more Newton step
// @asm operand: fxch places reciprocal_sqrt_base below the product on the x87
// stack for subtraction. the compiler uses a memory operand for the base
__forceinline float reciprocal_sqrt_inline(float x)
{
    unsigned int estimate;
#ifdef NGB_ARM64
    int bits = (int)(RECIPROCAL_SQRT_BIAS - float_bits(x));
    float seed = bits_float((unsigned int)(bits >> 1));
    // the x87 rounds each step to 24 bits, in this order
    float square = seed * seed;
    float product = reciprocal_sqrt_scale * x * square;
    estimate = float_bits((reciprocal_sqrt_base - product) * seed);
#else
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
#endif
    float r = bits_float(estimate & 0x7fffffff);
    return (3.0F - r * r * x) * r * 0.5F;
}

#endif
