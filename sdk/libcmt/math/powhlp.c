// infinite operands for pow

#include <float.h>
#include "libcmt/math/trans.h"

#define _D_NOINT 0
#define _D_ODD 1
#define _D_EVEN 2

// return whether y is an integer, and which kind. an infinity is _D_EVEN
int _d_inttype(double y)
{
    double rounded;

    if (_fpclass(y) & (_FPCLASS_PD | _FPCLASS_ND)) {
        return _D_NOINT;
    }

    rounded = _frnd(y);
    if (rounded == y) {
        double half = y / 2.0;

        if (_frnd(half) == half) {
            return _D_EVEN;
        }
        return _D_ODD;
    }

    return _D_NOINT;
}

// if either operand is infinite, store x raised to y in *result. finite
// operands leave *result unchanged. neither operand may be NaN
//
// return 1 and store _d_ind for a domain error (x is 1 or -1 and y is
// infinite). otherwise return 0
int _powhlp(double x, double y, double *result)
{
    int err = 0;
    // @hack spelling: a test of the sign of x produces absx. fabs(x)
    // says the same
    double absx = x < 0.0 ? -x : x;

    if (IS_D_INF(y)) {
        if (absx > 1.0) {
            *result = _d_inf.value;
        } else if (absx < 1.0) {
            *result = 0.0;
        } else {
            *result = _d_ind.value;
            err = 1;
        }
    } else if (IS_D_MINF(y)) {
        if (absx > 1.0) {
            *result = 0.0;
        } else if (absx < 1.0) {
            *result = _d_inf.value;
        } else {
            *result = _d_ind.value;
            err = 1;
        }
    } else if (IS_D_INF(x)) {
        if (y > 0.0) {
            *result = _d_inf.value;
        } else if (y < 0.0) {
            *result = 0.0;
        } else {
            *result = 1.0;
        }
    } else if (IS_D_MINF(x)) {
        int type = _d_inttype(y);

        if (y > 0.0) {
            *result = type == _D_ODD ? -_d_inf.value : _d_inf.value;
        } else if (y < 0.0) {
            *result = type == _D_ODD ? _d_mzero.value : 0.0;
        } else {
            *result = 1.0;
        }
    }

    return err;
}
