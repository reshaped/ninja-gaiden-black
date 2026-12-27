#ifndef MATH_FLOAT_H
#define MATH_FLOAT_H

inline unsigned int float_bits(float value)
{
    return *(unsigned int *)&value;
}

inline float bits_float(unsigned int bits)
{
    return *(float *)&bits;
}

// truncate toward zero. a cast calls _ftol2 instead.
// out-of-range values give 0x80000000
//
// @hack implicit: the assembly leaves the result in the return register
//
// @asm operand: cvttss2si reads value from the stack
inline int float_to_int(float value)
{
#ifdef NGB_ARM64
    if (!(value >= -2147483648.0F && value < 2147483648.0F)) {
        return -2147483647 - 1;
    }
    return (int)value;
#else
    // clang-format off
    __asm {
        cvttss2si eax, value
    }
    // clang-format on
#endif
}

#endif
