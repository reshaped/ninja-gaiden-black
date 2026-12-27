#include <limits.h>
#include <string.h>
#include "libcmt/convert/fltintrn.h"
#include "libcmt/convert/x10fout/text.inc"

// the bit below the leading one, which a quiet NaN has set
#define QUIET_BIT 0x40000000

// log10(2), cut to 16 bits after the point and to 8
#define LOG10_2 0x4d10
#define LOG10_2_8 0x4d
// in 16.16. with it, the estimate for 1.0 comes out 17/65536 short of 1
#define ESTIMATE_OFFSET 0x134312f4

static void put_zero_fos(FOS *fos)
{
    fos->exp = 0;
    fos->sign = ' ';
    fos->ManLen = 1;
    fos->man[0] = '0';
    fos->man[1] = '\0';
}

int I10_OUTPUT(_LDOUBLE ld, int ndigits, unsigned int output_flags, FOS *fos)
{
    // a tenth, cut and not rounded
    _LDBL12 one_tenth = {{0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc,
                          0xcc, 0xfb, 0x3f}};
    unsigned short exponent;
    unsigned long manhi, manlo;
    unsigned short sign;
    int retval = 1;
    _LDBL12 addend;
    _LDBL12 ld12;
    short nexp;
    int binary_exp;
    int i;
    char *p;
    char c;

    exponent = LD10_SIGN_EXPONENT(&ld);
    manhi = LD10_MANTISSA_HIGH(&ld);
    manlo = LD10_MANTISSA_LOW(&ld);
    sign = exponent & LD_SIGN;
    exponent &= LD_MAXEXP;

    if (sign) {
        fos->sign = '-';
    } else {
        fos->sign = ' ';
    }

    if (exponent == 0 && manhi == 0 && manlo == 0) {
        put_zero_fos(fos);
        return 1;
    }

    if (exponent == LD_MAXEXP) {
        fos->exp = 1;
        if (!(manhi == LD_LEADING_BIT && manlo == 0) && !(manhi & QUIET_BIT)) {
            strcpy(fos->man, SIGNALLING_NAN_TEXT);
            fos->ManLen = sizeof(SIGNALLING_NAN_TEXT) - 1;
            retval = 0;
        } else if (sign && manhi == (LD_LEADING_BIT | QUIET_BIT) &&
                   manlo == 0) {
            strcpy(fos->man, INDEFINITE_TEXT);
            fos->ManLen = sizeof(INDEFINITE_TEXT) - 1;
            retval = 0;
        } else if (manhi == LD_LEADING_BIT && manlo == 0) {
            strcpy(fos->man, INFINITY_TEXT);
            fos->ManLen = sizeof(INFINITY_TEXT) - 1;
            retval = 0;
        } else {
            strcpy(fos->man, QUIET_NAN_TEXT);
            fos->ManLen = sizeof(QUIET_NAN_TEXT) - 1;
            retval = 0;
        }
    } else {
        // estimate the decimal exponent in 16.16, from the binary one and the
        // top byte of the mantissa. for a double it is exact or one too small.
        // the term in exponent >> 8 makes up for what LOG10_2 cuts off
        // @bug arithmetic: outside a double's range the estimate can be too
        // high: by 1 just below a few powers of ten, and by up to 18 for a
        // denormal. the digits then open with that many zeros
        nexp = (int)(exponent * LOG10_2 +
                     ((manhi >> 24) * 2 + (exponent >> 8)) * LOG10_2_8 -
                     ESTIMATE_OFFSET) >>
               16;

        LD12_EXTRA(&ld12) = 0;
        LD12_MANTISSA_LOW(&ld12) = manlo;
        LD12_SIGN_EXPONENT(&ld12) = exponent;
        LD12_MANTISSA_HIGH(&ld12) = manhi;

        // scale ld12 to below 1. if it isn't, the estimate was one too small
        __multtenpow12(&ld12, -nexp, 1);
        if (LD12_SIGN_EXPONENT(&ld12) >= LD_BIAS) {
            nexp++;
            __ld12mul(&ld12, &one_tenth);
        }

        fos->exp = nexp;
        if (output_flags & SO_FFORMAT) {
            ndigits += nexp;
            // @bug arithmetic: a number below the digits asked for is given as
            // 0 without rounding. with one digit after the point, 0.06 gives
            // 0, not 0.1
            if (ndigits <= 0) {
                put_zero_fos(fos);
                return 1;
            }
        }
        if (ndigits > MAX_MAN_DIGITS) {
            ndigits = MAX_MAN_DIGITS;
        }

        // make ld12 a fraction with its point below the top byte: move the
        // mantissa up a byte, and down by the binary exponent, 0 or less
        binary_exp = LD12_SIGN_EXPONENT(&ld12) - (LD_BIAS - 1);
        LD12_SIGN_EXPONENT(&ld12) = 0;
        for (i = 0; i < CHAR_BIT; i++) {
            __shl_12(&ld12);
        }
        if (binary_exp < 0) {
            // @hack redundant: & 0xff, which the count never passes
            for (i = -binary_exp & 0xff; i > 0; i--) {
                __shr_12(&ld12);
            }
        }

        // the digits, and one more to round them by. each is the top byte of
        // ten times the fraction left
        p = fos->man;
        for (i = ndigits + 1; i > 0; i--) {
            addend = ld12;
            __shl_12(&ld12);
            __shl_12(&ld12);
            __add_12(&ld12, &addend);
            __shl_12(&ld12);
            *p++ = ld12.ld12[sizeof(ld12.ld12) - 1] + '0';
            ld12.ld12[sizeof(ld12.ld12) - 1] = 0;
        }

        p--;
        c = *p;
        p--;
        if (c >= '5') {
            while (p >= fos->man && *p == '9') {
                *p = '0';
                p--;
            }
            if (p < fos->man) {
                p++;
                fos->exp++;
            }
            (*p)++;
        } else {
            while (p >= fos->man && *p == '0') {
                p--;
            }
            if (p < fos->man) {
                put_zero_fos(fos);
                return 1;
            }
        }
        fos->ManLen = p - fos->man + 1;
        fos->man[fos->ManLen] = '\0';
    }
    return retval;
}
