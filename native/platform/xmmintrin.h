#pragma once

// The matrix inverse uses four lanes, the stage push checks lane zero.
using __m128 = float __attribute__((ext_vector_type(4)));
using __m64 = float __attribute__((ext_vector_type(2), aligned(4)));

#define _MM_SHUFFLE(w, z, y, x) x, y, 4 + (z), 4 + (w)
#define _mm_shuffle_ps(a, b, lanes) __builtin_shufflevector(a, b, lanes)

inline __m128 _mm_loadl_pi(__m128 a, const __m64 *p)
{
    __builtin_memcpy(&a, p, sizeof(*p));
    return a;
}

inline __m128 _mm_loadh_pi(__m128 a, const __m64 *p)
{
    __builtin_memcpy(reinterpret_cast<char *>(&a) + sizeof(*p), p, sizeof(*p));
    return a;
}

inline void _mm_storel_pi(__m64 *p, __m128 a)
{
    __builtin_memcpy(p, &a, sizeof(*p));
}

inline void _mm_storeh_pi(__m64 *p, __m128 a)
{
    __builtin_memcpy(p, reinterpret_cast<char *>(&a) + sizeof(*p), sizeof(*p));
}

inline __m128 _mm_mul_ps(__m128 a, __m128 b)
{
    return a * b;
}
inline __m128 _mm_add_ps(__m128 a, __m128 b)
{
    return a + b;
}
inline __m128 _mm_sub_ps(__m128 a, __m128 b)
{
    return a - b;
}

inline __m128 _mm_set_ss(float x)
{
    return {x, 0, 0, 0};
}

inline __m128 _mm_mul_ss(__m128 a, __m128 b)
{
    a[0] *= b[0];
    return a;
}

inline __m128 _mm_add_ss(__m128 a, __m128 b)
{
    a[0] += b[0];
    return a;
}

inline __m128 _mm_sub_ss(__m128 a, __m128 b)
{
    a[0] -= b[0];
    return a;
}

inline __m128 _mm_rcp_ss(__m128 a)
{
    a[0] = 1.0F / a[0];
    return a;
}

inline int _mm_comige_ss(__m128 a, __m128 b)
{
    return a[0] >= b[0];
}
