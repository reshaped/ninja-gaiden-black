#pragma once

// Applied to recovered game objects only. The x87 leaves a sine or an arc
// tangent in an extended register, and the next operation rounds it once, to
// the 24 bits the game sets in game_start. The float functions of a Mac round
// first, and an optimized build merges a sine and a cosine of one angle into a
// routine that rounds differently again. Give the game results that hold until
// they are used, from functions the compiler cannot merge.
#ifdef __cplusplus
#include <cmath>
#include <math.h>
#include <stdlib.h>
#include <type_traits>

namespace ngb
{
struct Extended {
    double value;

    operator float() const
    {
        return float(value);
    }
    operator double() const
    {
        return value;
    }
    template <class T, class = std::enable_if_t<std::is_integral<T>::value>>
    explicit operator T() const
    {
        return T(value);
    }
    Extended operator-() const
    {
        return {-value};
    }
};

template <class T>
using Number = std::enable_if_t<std::is_arithmetic<T>::value, int>;

#define NGB_EXTENDED_OPERATOR(result, op)                                      \
    template <class T, Number<T> = 0>                                          \
    inline result operator op(Extended a, T b)                                 \
    {                                                                          \
        return result(a.value op double(b));                                   \
    }                                                                          \
    template <class T, Number<T> = 0>                                          \
    inline result operator op(T a, Extended b)                                 \
    {                                                                          \
        return result(double(a) op b.value);                                   \
    }                                                                          \
    inline result operator op(Extended a, Extended b)                          \
    {                                                                          \
        return result(a.value op b.value);                                     \
    }
NGB_EXTENDED_OPERATOR(float, +)
NGB_EXTENDED_OPERATOR(float, -)
NGB_EXTENDED_OPERATOR(float, *)
NGB_EXTENDED_OPERATOR(float, /)
NGB_EXTENDED_OPERATOR(bool, <)
NGB_EXTENDED_OPERATOR(bool, >)
NGB_EXTENDED_OPERATOR(bool, <=)
NGB_EXTENDED_OPERATOR(bool, >=)
NGB_EXTENDED_OPERATOR(bool, ==)
NGB_EXTENDED_OPERATOR(bool, !=)
#undef NGB_EXTENDED_OPERATOR

Extended sine(double radians);
Extended cosine(double radians);
Extended tangent(double radians);
Extended arc_sine(double sine);
Extended arc_cosine(double cosine);
Extended arc_tangent(double slope);
Extended arc_tangent(double y, double x);
Extended natural_logarithm(double x);
Extended common_logarithm(double x);
Extended power(double x, double y);
} // namespace ngb

#define sin(x) ngb::sine(x)
#define cos(x) ngb::cosine(x)
#define tan(x) ngb::tangent(x)
#define asin(x) ngb::arc_sine(x)
#define acos(x) ngb::arc_cosine(x)
#define atan(x) ngb::arc_tangent(x)
#define atan2(y, x) ngb::arc_tangent(y, x)
#define log(x) ngb::natural_logarithm(x)
#define log10(x) ngb::common_logarithm(x)
#define pow(x, y) ngb::power(x, y)
#define sinf(x) ngb::sine(x)
#define cosf(x) ngb::cosine(x)
#define atan2f(y, x) ngb::arc_tangent(y, x)
#endif
