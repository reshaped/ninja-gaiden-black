// a float converted to an unsigned type. _ftol2 truncates it to 64 bits and the
// game keeps the low word, so -1.0F gives 0xffffffff and a byte cut from -20.0F
// is 0xec. the arm64 conversions give 0 for both. a cast to a signed short is
// left plain. it gives the same number while the value fits, and wraps on arm64
// only once it is stored
#ifndef MATH_FLOAT_WORD_H
#define MATH_FLOAT_WORD_H
#ifdef NGB_ARM64
inline unsigned int float_low_word(double value)
{
    // the low word of 0x8000000000000000, which fistp stores for a value that
    // does not fit
    if (!(value >= -9223372036854775808.0 && value < 9223372036854775808.0)) {
        return 0;
    }
    return (unsigned int)(long long)value;
}
#define FLOAT_WORD(value) float_low_word(value)
// an unsigned variable multiplied by a float in place
#define FLOAT_WORD_SCALE(variable, factor)                                     \
    variable = float_low_word(variable * (factor))
#else
#define FLOAT_WORD(value) value
#define FLOAT_WORD_SCALE(variable, factor) variable *= factor
#endif
#endif
