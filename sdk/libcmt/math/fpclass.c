#include <float.h>
#include "libcmt/math/trans.h"

int _fpclass(double x)
{
    int sign;

    if ((*D_EXP(x) & D_EXPONENT) == D_EXPONENT) {
        switch (_sptype(x)) {
        case T_PINF:
            return _FPCLASS_PINF;
        case T_NINF:
            return _FPCLASS_NINF;
        case T_QNAN:
            return _FPCLASS_QNAN;
        default:
            return _FPCLASS_SNAN;
        }
    }

    sign = *D_EXP(x) & D_SIGN;

    if (IS_D_DENORM(x)) {
        return sign ? _FPCLASS_ND : _FPCLASS_PD;
    }

    if (x == 0.0) {
        return sign ? _FPCLASS_NZ : _FPCLASS_PZ;
    }

    return sign ? _FPCLASS_NN : _FPCLASS_PN;
}
