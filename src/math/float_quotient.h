// a division by a constant. the xbox compiler multiplies by the reciprocal
// instead, after rounding it to the division's type, and the last bit can
// differ. a power of two has an exact reciprocal and needs no help
#ifndef MATH_FLOAT_QUOTIENT_H
#define MATH_FLOAT_QUOTIENT_H
#ifdef NGB_ARM64
template <class Value, class Divisor>
inline float float_quotient(Value value, Divisor divisor)
{
    typedef __typeof__(value / divisor) Quotient;
    static_assert(__is_floating_point(Quotient),
                  "the reciprocal of an integer would be 0");
    return (float)(value * ((Quotient)1 / divisor));
}
#define FLOAT_QUOTIENT(value, divisor) float_quotient(value, divisor)
#define FLOAT_DIVIDE(variable, divisor)                                        \
    variable = float_quotient(variable, divisor)
#else
#define FLOAT_QUOTIENT(value, divisor) value / divisor
#define FLOAT_DIVIDE(variable, divisor) variable /= divisor
#endif
#endif
