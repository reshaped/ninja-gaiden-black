// 96-bit integer arithmetic for converting decimal digits to long double

#include "libcmt/convert/fltintrn.h"

int __addl(unsigned long x, unsigned long y, unsigned long *sum)
{
    unsigned long total;
    int carry = 0;

    total = x + y;
    // @hack redundant: the second test, which holds only if the first does
    if (total < x || total < y) {
        carry = 1;
    }
    *sum = total;
    return carry;
}

void __add_12(_LDBL12 *x, _LDBL12 *y)
{
    if (__addl(LD12_LOW(x), LD12_LOW(y), &LD12_LOW(x))) {
        if (__addl(LD12_MIDDLE(x), 1, &LD12_MIDDLE(x))) {
            LD12_HIGH(x)++;
        }
    }
    if (__addl(LD12_MIDDLE(x), LD12_MIDDLE(y), &LD12_MIDDLE(x))) {
        LD12_HIGH(x)++;
    }
    __addl(LD12_HIGH(x), LD12_HIGH(y), &LD12_HIGH(x));
}

void __shl_12(_LDBL12 *p)
{
    unsigned long low_carry, middle_carry;

    low_carry = LD12_LOW(p) & 0x80000000 ? 1 : 0;
    middle_carry = LD12_MIDDLE(p) & 0x80000000 ? 1 : 0;
    LD12_LOW(p) <<= 1;
    LD12_MIDDLE(p) = LD12_MIDDLE(p) << 1 | low_carry;
    LD12_HIGH(p) = LD12_HIGH(p) << 1 | middle_carry;
}

void __shr_12(_LDBL12 *p)
{
    unsigned long high_carry, middle_carry;

    high_carry = LD12_HIGH(p) & 1 ? 0x80000000 : 0;
    middle_carry = LD12_MIDDLE(p) & 1 ? 0x80000000 : 0;
    LD12_HIGH(p) >>= 1;
    LD12_MIDDLE(p) = LD12_MIDDLE(p) >> 1 | high_carry;
    LD12_LOW(p) = LD12_LOW(p) >> 1 | middle_carry;
}

void __mtold12(char *digits, unsigned int length, _LDBL12 *ld)
{
    _LDBL12 addend;
    // exponent for an integer with its leading bit at bit 79
    unsigned short exponent = LD_BIAS + 79;

    LD12_LOW(ld) = 0;
    LD12_MIDDLE(ld) = 0;
    LD12_HIGH(ld) = 0;

    // value = (4 * value + value) * 2 + digit
    for (; length > 0; length--, digits++) {
        addend = *ld;
        __shl_12(ld);
        __shl_12(ld);
        __add_12(ld, &addend);
        __shl_12(ld);
        LD12_LOW(&addend) = *digits;
        LD12_MIDDLE(&addend) = 0;
        LD12_HIGH(&addend) = 0;
        __add_12(ld, &addend);
    }

    // move the leading bit up to bit 79, which is bit 15 of LD12_HIGH
    while (LD12_HIGH(ld) == 0) {
        LD12_HIGH(ld) = LD12_MIDDLE(ld) >> 16;
        LD12_MIDDLE(ld) = LD12_MIDDLE(ld) << 16 | LD12_LOW(ld) >> 16;
        LD12_LOW(ld) <<= 16;
        exponent -= 16;
    }
    while ((LD12_HIGH(ld) & LD_LEADING_BIT >> 16) == 0) {
        __shl_12(ld);
        exponent--;
    }

    LD12_SIGN_EXPONENT(ld) = exponent;
}
