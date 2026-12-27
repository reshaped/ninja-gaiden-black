#include <string.h>
#include "libcmt/convert/fltintrn.h"

// a double's exponent: 11 bits, D_MAXEXP for an infinity or a NaN, and
// D_BIAS for a number from 1 to below 2
#define D_MAXEXP 0x7ff
#define D_BIAS 0x3ff
// the bits of a double's mantissa in its high 32 bits
#define D_MANHI_MASK 0xfffff

// enough significant digits to tell any two doubles apart
#define DOUBLE_DIGITS 17

// widen *px into *pld. a -0 becomes a 0
void __dtold(_LDOUBLE *pld, double *px)
{
    unsigned short exp;
    unsigned short sign;
    unsigned long manhi, manlo;
    unsigned long leading_bit = LD_LEADING_BIT;
    // @hack redundant: the 0, which every case below replaces
    unsigned short ld_exp = 0;

    exp = (*((unsigned short *)px + 3) >> 4) & D_MAXEXP;
    sign = *((unsigned short *)px + 3) & LD_SIGN;
    manhi = *((unsigned long *)px + 1) & D_MANHI_MASK;
    manlo = *(unsigned long *)px;

    switch (exp) {
    case D_MAXEXP:
        ld_exp = LD_MAXEXP;
        break;
    case 0:
        if (manhi == 0 && manlo == 0) {
            LD10_MANTISSA_HIGH(pld) = 0;
            LD10_MANTISSA_LOW(pld) = 0;
            LD10_SIGN_EXPONENT(pld) = 0;
            return;
        }
        // a denormal: the least normal double's exponent, and no leading bit
        ld_exp = exp - D_BIAS + LD_BIAS + 1;
        leading_bit = 0;
        break;
    default:
        ld_exp = exp - D_BIAS + LD_BIAS;
        break;
    }

    LD10_MANTISSA_HIGH(pld) = manlo >> 21 | manhi << 11 | leading_bit;
    LD10_MANTISSA_LOW(pld) = manlo << 11;

    while (!(LD10_MANTISSA_HIGH(pld) & LD_LEADING_BIT)) {
        LD10_MANTISSA_HIGH(pld) =
            LD10_MANTISSA_HIGH(pld) << 1 | LD10_MANTISSA_LOW(pld) >> 31;
        LD10_MANTISSA_LOW(pld) <<= 1;
        ld_exp--;
    }

    LD10_SIGN_EXPONENT(pld) = sign | ld_exp;
}

STRFLT _fltout2(_CRT_DOUBLE x, STRFLT flt, char *resultstr)
{
    FOS fos;
    _LDOUBLE ld;

    __dtold(&ld, &x.x);
    flt->flag = I10_OUTPUT(ld, DOUBLE_DIGITS, 0, &fos);
    flt->sign = fos.sign;
    flt->decpt = fos.exp;
    strcpy(resultstr, fos.man);
    flt->mantissa = resultstr;
    return flt;
}
