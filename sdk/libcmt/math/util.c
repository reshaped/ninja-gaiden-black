// the special doubles, and a double's parts

#include "libcmt/math/trans.h"

// the biased exponent of a double from 0.5 to below 1
#define D_BIASM1 0x3fe
// the exponent's place in *D_EXP(x)
#define D_EXP_SHIFT 4

DoubleWords _d_inf = {
#include "libcmt/math/util/_d_inf.inc"
};

DoubleWords _d_ind = {
#include "libcmt/math/util/_d_ind.inc"
};

DoubleWords _d_max = {
#include "libcmt/math/util/_d_max.inc"
};

// DBL_MIN. nothing reads it
DoubleWords _d_min = {
#include "libcmt/math/util/_d_min.inc"
};

DoubleWords _d_mzero = {
#include "libcmt/math/util/_d_mzero.inc"
};

// return x's sign and mantissa, read as a number from 0.5 to below 1, times 2
// to the exp. x's own exponent is ignored
double _set_exp(double x, int exp)
{
    double result = x;

    *D_EXP(result) = (*D_EXP(x) & (D_SIGN | D_EXP_MANTISSA)) |
                     ((exp + D_BIASM1) << D_EXP_SHIFT);
    return result;
}

// the mantissa's top bit, in *D_EXP(x), which a quiet NaN sets
#define D_QUIET 0x0008
// the mantissa's bits below D_QUIET, in *D_HI(x)
#define D_HI_PAYLOAD 0x0007ffff

#define IS_D_QNAN(x)                                                           \
    ((*D_EXP(x) & (D_EXPONENT | D_QUIET)) == (D_EXPONENT | D_QUIET))
#define IS_D_SNAN(x)                                                           \
    ((*D_EXP(x) & (D_EXPONENT | D_QUIET)) == D_EXPONENT &&                     \
     ((*D_HI(x) & D_HI_PAYLOAD) || *D_LO(x)))

int _sptype(double x)
{
    if (IS_D_INF(x)) {
        return T_PINF;
    }
    if (IS_D_MINF(x)) {
        return T_NINF;
    }
    if (IS_D_QNAN(x)) {
        return T_QNAN;
    }
    if (IS_D_SNAN(x)) {
        return T_SNAN;
    }
    return 0;
}

double _decomp(double x, int *pexp)
{
    int exp;
    double mantissa;

    if (x == 0.0) {
        mantissa = 0.0;
        exp = 0;
    } else if (IS_D_DENORM(x)) {
        int negative;

        // shift the mantissa up to where a normal double's implicit 1 stands.
        // the first shift loses the sign, which is put back after
        exp = 1 - D_BIASM1;
        negative = x < 0.0;
        while ((*D_EXP(x) & D_IMPLICIT) == 0) {
            *D_HI(x) <<= 1;
            if (*D_LO(x) & D_LO_TOP) {
                *D_HI(x) |= 1;
            }
            *D_LO(x) <<= 1;
            exp--;
        }
        // @hack redundant: clearing the implicit 1, which _set_exp drops
        *D_EXP(x) &= ~D_IMPLICIT;
        if (negative) {
            *D_EXP(x) |= D_SIGN;
        }
        mantissa = _set_exp(x, 0);
    } else {
        mantissa = _set_exp(x, 0);
        exp = ((*D_EXP(x) & D_EXPONENT) >> D_EXP_SHIFT) - D_BIASM1;
    }

    *pexp = exp;
    return mantissa;
}
