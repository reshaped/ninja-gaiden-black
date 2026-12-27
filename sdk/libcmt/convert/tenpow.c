// long double multiplication and scaling by powers of ten

#include "libcmt/convert/fltintrn.h"

// half of the last bit kept, in the 16 bits below it
#define ROUND_HALF 0x8000

// 10^(d * 8^g) for each place g from 0 to 3 and each digit d from 1 to 7, and
// then 10^4096. each is rounded to 80 bits. where the low 16 of them are
// ROUND_HALF or more, the top 64 are 1 too high. _pow10neg has the same powers
// of a tenth
_LDBL12 _pow10pos[29] = {
#include "libcmt/convert/tenpow/_pow10pos.inc"
};

_LDBL12 _pow10neg[29] = {
#include "libcmt/convert/tenpow/_pow10neg.inc"
};

// LD12_HIGH's sign, and its bits for an infinity
#define HIGH_SIGN ((unsigned long)LD_SIGN << 16)
#define HIGH_INFINITY ((unsigned long)LD_MAXEXP << 16 | LD_LEADING_BIT >> 16)

#define ISZERO_12(p)                                                           \
    ((LD12_HIGH(p) & ~HIGH_SIGN) == 0 && LD12_MIDDLE(p) == 0 &&                \
     LD12_LOW(p) == 0)

static void put_inf_12(_LDBL12 *p, int sign)
{
    LD12_HIGH(p) = sign ? HIGH_SIGN | HIGH_INFINITY : HIGH_INFINITY;
    LD12_MIDDLE(p) = 0;
    LD12_LOW(p) = 0;
}

static void put_zero_12(_LDBL12 *p)
{
    LD12_HIGH(p) = 0;
    LD12_MIDDLE(p) = 0;
    LD12_LOW(p) = 0;
}

#define MANTISSA_BITS 64

// the 16-bit words of a factor: its mantissa's four, and the one below them
#define FACTOR_WORDS 5

// in tempman's low 32 bits: the last bit kept, and those that round it
#define LAST_BIT 0x10000
#define ROUND_WORD 0xffff

void __ld12mul(_LDBL12 *px, _LDBL12 *py)
{
    unsigned short sign;
    // the product's top 96 bits: the 80 kept, and the 16 that round them
    _LDBL12 tempman;
    int i;
    // @hack type: expsum is unsigned and cast to short, rather than
    // declared int
    unsigned short expx, expy, expsum;
    int roffs, poffs, qoffs;
    int sticky = 0;

    LD12_LOW(&tempman) = 0;
    LD12_MIDDLE(&tempman) = 0;
    LD12_HIGH(&tempman) = 0;

    expx = LD12_SIGN_EXPONENT(px);
    expy = LD12_SIGN_EXPONENT(py);

    sign = (expx ^ expy) & LD_SIGN;
    expx &= LD_MAXEXP;
    expy &= LD_MAXEXP;
    expsum = expx + expy;
    if (expx >= LD_MAXEXP || expy >= LD_MAXEXP ||
        expsum > LD_MAXEXP + LD_BIAS - 1) {
        put_inf_12(px, sign);
        return;
    }
    // too small for even a denormal
    if (expsum <= LD_BIAS - 1 - (MANTISSA_BITS - 1)) {
        put_zero_12(px);
        return;
    }
    // a denormal's exponent is 1, though written 0
    if (expx == 0) {
        expsum++;
        if (ISZERO_12(px)) {
            LD12_SIGN_EXPONENT(px) = 0;
            return;
        }
    }
    if (expy == 0) {
        expsum++;
        if (ISZERO_12(py)) {
            put_zero_12(px);
            return;
        }
    }

    // long multiplication by columns of 16-bit words, less the columns below
    // tempman. poffs, qoffs and roffs are offsets in bytes
    roffs = 0;
    for (i = 0; i < FACTOR_WORDS; i++) {
        int j;
        poffs = i << 1;
        qoffs = (FACTOR_WORDS - 1) << 1;
        for (j = FACTOR_WORDS - i; j > 0; j--) {
            unsigned short *p = &LD12_U16(px, poffs);
            unsigned short *q = &LD12_U16(py, qoffs);
            unsigned long *r = &LD12_U32(&tempman, roffs);
            unsigned long prod = (unsigned long)*p * *q;

            if (__addl(*r, prod, r)) {
                LD12_U16(&tempman, roffs + 4)++;
            }
            poffs += 2;
            qoffs -= 2;
        }
        roffs += 2;
    }

    // the exponent of a tempman whose top bit is set
    expsum -= LD_BIAS - 1;

    while ((short)expsum > 0 && (LD12_HIGH(&tempman) & LD_LEADING_BIT) == 0) {
        __shl_12(&tempman);
        expsum--;
    }

    // shift a product too small for a normal number to a denormal's exponent. a
    // 1 that is lost stays as the lowest bit, for the rounding
    if ((short)expsum <= 0) {
        expsum--;
        while ((short)expsum < 0) {
            if (LD12_U16(&tempman, 0) & 1) {
                sticky++;
            }
            __shr_12(&tempman);
            expsum++;
        }
        if (sticky) {
            LD12_U16(&tempman, 0) |= 1;
        }
    }

    // round to the nearest, a tie to even
    if (LD12_U16(&tempman, 0) > ROUND_HALF ||
        (LD12_LOW(&tempman) & (LAST_BIT | ROUND_WORD)) ==
            (LAST_BIT | ROUND_HALF)) {
        if (LD12_U32(&tempman, 2) == 0xffffffff) {
            LD12_U32(&tempman, 2) = 0;
            if (LD12_U32(&tempman, 6) == 0xffffffff) {
                LD12_U32(&tempman, 6) = 0;
                if (LD12_U16(&tempman, 10) == 0xffff) {
                    LD12_U16(&tempman, 10) = LD_LEADING_BIT >> 16;
                    expsum++;
                } else {
                    LD12_U16(&tempman, 10)++;
                }
            } else {
                LD12_U32(&tempman, 6)++;
            }
        } else {
            LD12_U32(&tempman, 2)++;
        }
    }

    if (expsum >= LD_MAXEXP) {
        put_inf_12(px, sign);
        return;
    }
    LD12_EXTRA(px) = LD12_U16(&tempman, 2);
    LD12_MANTISSA_LOW(px) = LD12_MIDDLE(&tempman);
    LD12_MANTISSA_HIGH(px) = LD12_HIGH(&tempman);
    LD12_SIGN_EXPONENT(px) = expsum | sign;
}

// a table's entries for each octal digit of the power, from 1 to 7
#define PLACE_ENTRIES 7

void __multtenpow12(_LDBL12 *ld, int power, unsigned int keep_extra)
{
    _LDBL12 unrounded;
    _LDBL12 *table = _pow10pos - PLACE_ENTRIES - 1;
    _LDBL12 *factor;
    int digit;

    if (power == 0) {
        return;
    }
    if (power < 0) {
        power = -power;
        table = _pow10neg - PLACE_ENTRIES - 1;
    }
    if (!keep_extra) {
        LD12_EXTRA(ld) = 0;
    }

    // each octal place has entries for digits 1 through 7. point table one
    // entry before the group to use the digit as the index
    while (power) {
        table += PLACE_ENTRIES;
        digit = power & 7;
        power >>= 3;
        if (digit == 0) {
            continue;
        }
        factor = table + digit;
        // take back the 1 that the table added
        if (LD12_EXTRA(factor) >= ROUND_HALF) {
            unrounded = *factor;
            LD12_MANTISSA_LOW(&unrounded)--;
            factor = &unrounded;
        }
        __ld12mul(ld, factor);
    }
}
