#include <math.h>
#include "libcmt/math/trans.h"

// all exceptions are masked. only _except1 raises what the caller unmasks
static unsigned int round_up_cw = IMCW_EM | IPC_64 | IRC_UP | IIC_AFFINE;

double ceil(double x)
{
    unsigned int cw;
    double result;

    cw = _ctrlfp(round_up_cw, IMCW);

    if ((*D_EXP(x) & D_EXPONENT) == D_EXPONENT) {
        switch (_sptype(x)) {
        case T_PINF:
        case T_NINF:
            _ctrlfp(cw, IMCW);
            return x;
        case T_QNAN:
            return _handle_qnan1(_FpCodeCeil, x, cw);
        default:
            // a signalling NaN, which the addition makes quiet
            return _except1(FP_I, _FpCodeCeil, x, x + 1.0, cw);
        }
    }

    result = _frnd(x);
    if (result == x) {
        _ctrlfp(cw, IMCW);
        return result;
    }
    if (cw & IEM_INEXACT) {
        _ctrlfp(cw, IMCW);
        return result;
    } else {
        return _except1(FP_P, _FpCodeCeil, x, result, cw);
    }
}
