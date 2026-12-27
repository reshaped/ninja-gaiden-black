// math result handling after an exception or quiet NaN

#include <errno.h>
#include <math.h>
#include <winbase.h>
#include <winnt.h>
#include "libcmt/internal.h"
#include "libcmt/math/trans.h"
#include "libcmt/math/fpexcept/text.inc"
#include "libcmt/math/fpexcept/values.inc"

// the name that _matherr is given for a math function
struct MathFunctionName {
    unsigned int opcode; // its _FP_OPERATION_CODE of <fpieee.h>
    char *name;
};

#define MATH_FUNCTION_NAMES 29

struct MathFunctionName _names[MATH_FUNCTION_NAMES] = {
    {MATH_FUNCTION_OPCODE_0, MATH_FUNCTION_NAME_0_TEXT},
    {MATH_FUNCTION_OPCODE_1, MATH_FUNCTION_NAME_1_TEXT},
    {MATH_FUNCTION_OPCODE_2, MATH_FUNCTION_NAME_2_TEXT},
    {MATH_FUNCTION_OPCODE_3, MATH_FUNCTION_NAME_3_TEXT},
    {MATH_FUNCTION_OPCODE_4, MATH_FUNCTION_NAME_4_TEXT},
    {MATH_FUNCTION_OPCODE_5, MATH_FUNCTION_NAME_5_TEXT},
    {MATH_FUNCTION_OPCODE_6, MATH_FUNCTION_NAME_6_TEXT},
    {MATH_FUNCTION_OPCODE_7, MATH_FUNCTION_NAME_7_TEXT},
    {MATH_FUNCTION_OPCODE_8, MATH_FUNCTION_NAME_8_TEXT},
    {MATH_FUNCTION_OPCODE_9, MATH_FUNCTION_NAME_9_TEXT},
    {MATH_FUNCTION_OPCODE_10, MATH_FUNCTION_NAME_10_TEXT},
    {MATH_FUNCTION_OPCODE_11, MATH_FUNCTION_NAME_11_TEXT},
    {MATH_FUNCTION_OPCODE_12, MATH_FUNCTION_NAME_12_TEXT},
    {MATH_FUNCTION_OPCODE_13, MATH_FUNCTION_NAME_13_TEXT},
    {MATH_FUNCTION_OPCODE_14, MATH_FUNCTION_NAME_14_TEXT},
    {MATH_FUNCTION_OPCODE_15, MATH_FUNCTION_NAME_15_TEXT},
    {MATH_FUNCTION_OPCODE_16, MATH_FUNCTION_NAME_16_TEXT},
    {MATH_FUNCTION_OPCODE_17, MATH_FUNCTION_NAME_17_TEXT},
    {MATH_FUNCTION_OPCODE_18, MATH_FUNCTION_NAME_18_TEXT},
    {MATH_FUNCTION_OPCODE_19, MATH_FUNCTION_NAME_19_TEXT},
    {MATH_FUNCTION_OPCODE_20, MATH_FUNCTION_NAME_20_TEXT},
    {MATH_FUNCTION_OPCODE_21, MATH_FUNCTION_NAME_21_TEXT},
    {MATH_FUNCTION_OPCODE_22, MATH_FUNCTION_NAME_22_TEXT},
    {MATH_FUNCTION_OPCODE_23, MATH_FUNCTION_NAME_23_TEXT},
    {MATH_FUNCTION_OPCODE_24, MATH_FUNCTION_NAME_24_TEXT},
    {MATH_FUNCTION_OPCODE_25, MATH_FUNCTION_NAME_25_TEXT},
    {MATH_FUNCTION_OPCODE_26, MATH_FUNCTION_NAME_26_TEXT},
    {MATH_FUNCTION_OPCODE_27, MATH_FUNCTION_NAME_27_TEXT},
    {MATH_FUNCTION_OPCODE_28, MATH_FUNCTION_NAME_28_TEXT},
};

// return opcode's name, or null where it has none
static char *_get_fname(unsigned int opcode)
{
    int i;

    for (i = 0; i < MATH_FUNCTION_NAMES; i++) {
        if (_names[i].opcode == opcode) {
            return _names[i].name;
        }
    }
    return 0;
}

void _raise_exc(_FPIEEE_RECORD *record, unsigned int *pcw, int flags,
                int opcode, double *parg1, double *presult)
{
    unsigned long exc_code;
    unsigned int status;

    // @hack type: each set of flags is cleared through a cast to int, rather
    // than by clearing its five flags
    *(int *)&record->Cause = 0;
    *(int *)&record->Enable = 0;
    *(int *)&record->Status = 0;

    // the last matching test sets exc_code. Cause records every exception
    if (flags & FP_P) {
        exc_code = STATUS_FLOAT_INEXACT_RESULT;
        record->Cause.Inexact = 1;
    }
    if (flags & FP_U) {
        exc_code = STATUS_FLOAT_UNDERFLOW;
        record->Cause.Underflow = 1;
    }
    if (flags & FP_O) {
        exc_code = STATUS_FLOAT_OVERFLOW;
        record->Cause.Overflow = 1;
    }
    if (flags & FP_Z) {
        exc_code = STATUS_FLOAT_DIVIDE_BY_ZERO;
        record->Cause.ZeroDivide = 1;
    }
    if (flags & FP_I) {
        exc_code = STATUS_FLOAT_INVALID_OPERATION;
        record->Cause.InvalidOperation = 1;
    }

    record->Enable.InvalidOperation = !(*pcw & IEM_INVALID);
    record->Enable.ZeroDivide = !(*pcw & IEM_ZERODIVIDE);
    record->Enable.Overflow = !(*pcw & IEM_OVERFLOW);
    record->Enable.Underflow = !(*pcw & IEM_UNDERFLOW);
    record->Enable.Inexact = !(*pcw & IEM_INEXACT);

    status = _statfp();

    if (status & ISW_INVALID) {
        record->Status.InvalidOperation = 1;
    }
    if (status & ISW_ZERODIVIDE) {
        record->Status.ZeroDivide = 1;
    }
    if (status & ISW_OVERFLOW) {
        record->Status.Overflow = 1;
    }
    if (status & ISW_UNDERFLOW) {
        record->Status.Underflow = 1;
    }
    if (status & ISW_INEXACT) {
        record->Status.Inexact = 1;
    }

    switch (*pcw & IMCW_RC) {
    case IRC_NEAR:
        record->RoundingMode = _FpRoundNearest;
        break;
    case IRC_UP:
        record->RoundingMode = _FpRoundPlusInfinity;
        break;
    case IRC_DOWN:
        record->RoundingMode = _FpRoundMinusInfinity;
        break;
    case IRC_CHOP:
        record->RoundingMode = _FpRoundChopped;
        break;
    }

    switch (*pcw & IMCW_PC) {
    case IPC_24:
        record->Precision = _FpPrecision24;
        break;
    case IPC_53:
        record->Precision = _FpPrecision53;
        break;
    case IPC_64:
        record->Precision = _FpPrecisionFull;
        break;
    }

    record->Operation = opcode;

    record->Operand1.OperandValid = 1;
    record->Operand1.Format = _FpFormatFp64;
    record->Operand1.Value.Fp64Value = *parg1;

    record->Result.OperandValid = 1;
    record->Result.Format = _FpFormatFp64;
    record->Result.Value.Fp64Value = *presult;

    _clrfp();

    RaiseException(exc_code, 0, 1, (unsigned long *)&record);

    // a handler that lets execution go on may have changed the record
    if (record->Enable.InvalidOperation) {
        *pcw &= ~IEM_INVALID;
    }
    if (record->Enable.ZeroDivide) {
        *pcw &= ~IEM_ZERODIVIDE;
    }
    if (record->Enable.Overflow) {
        *pcw &= ~IEM_OVERFLOW;
    }
    if (record->Enable.Underflow) {
        *pcw &= ~IEM_UNDERFLOW;
    }
    if (record->Enable.Inexact) {
        *pcw &= ~IEM_INEXACT;
    }

    switch (record->RoundingMode) {
    case _FpRoundNearest:
        *pcw = (*pcw & ~IMCW_RC) | IRC_NEAR;
        break;
    case _FpRoundPlusInfinity:
        *pcw = (*pcw & ~IMCW_RC) | IRC_UP;
        break;
    case _FpRoundMinusInfinity:
        *pcw = (*pcw & ~IMCW_RC) | IRC_DOWN;
        break;
    case _FpRoundChopped:
        *pcw = (*pcw & ~IMCW_RC) | IRC_CHOP;
        break;
    }

    // @bug logic: each case clears IMCW_RC, where IMCW_PC is meant. *pcw then
    // rounds to nearest, whatever was set above, and its precision becomes the
    // higher of its own and the record's
    switch (record->Precision) {
    case _FpPrecisionFull:
        *pcw = (*pcw & ~IMCW_RC) | IPC_64;
        break;
    case _FpPrecision53:
        *pcw = (*pcw & ~IMCW_RC) | IPC_53;
        break;
    case _FpPrecision24:
        *pcw = (*pcw & ~IMCW_RC) | IPC_24;
        break;
    }

    *presult = record->Result.Value.Fp64Value;
}

// the five IEEE exceptions, which FP_TLOSS isn't
#define FP_IEEE (FP_O | FP_U | FP_Z | FP_I | FP_P)

// the power of 2 that an underflowed result comes scaled up by
#define IEEE_ADJUST 1536
// the exponents that _decomp gives for the least normal double, and for half
// the least denormal
#define MINEXP -1021
#define MINEXP_DENORM -1074

int _handle_exc(unsigned int flags, double *presult, unsigned int cw)
{
    unsigned int unhandled = flags & FP_IEEE;

    if (flags & FP_I && cw & IEM_INVALID) {
        _set_statfp(ISW_INVALID);
        unhandled &= ~FP_I;
    } else if (flags & FP_Z && cw & IEM_ZERODIVIDE) {
        _set_statfp(ISW_ZERODIVIDE);
        unhandled &= ~FP_Z;
    } else if (flags & FP_O && cw & IEM_OVERFLOW) {
        _set_statfp(ISW_OVERFLOW);
        switch (cw & IMCW_RC) {
        case IRC_NEAR:
            *presult = *presult > 0.0 ? _d_inf.value : -_d_inf.value;
            break;
        case IRC_UP:
            *presult = *presult > 0.0 ? _d_inf.value : -_d_max.value;
            break;
        case IRC_DOWN:
            *presult = *presult > 0.0 ? _d_max.value : -_d_inf.value;
            break;
        case IRC_CHOP:
            *presult = *presult > 0.0 ? _d_max.value : -_d_max.value;
            break;
        }
        unhandled &= ~FP_O;
    } else if (flags & FP_U && cw & IEM_UNDERFLOW) {
        int inexact = 0;

        if (flags & FP_P) {
            inexact = 1;
        }

        if (*presult != 0.0) {
            double mantissa;
            int scaled_exponent;
            int exponent;
            int negative;

            mantissa = _decomp(*presult, &scaled_exponent);
            exponent = scaled_exponent - IEEE_ADJUST;

            // @bug arithmetic: the denormal is cut toward 0, where the x87
            // rounds it as the control word says
            if (exponent < MINEXP_DENORM) {
                mantissa = mantissa * 0.0;
                inexact = 1;
            } else {
                // write out the implicit 1 in place of the sign and the
                // exponent, and shift down to the least exponent
                negative = mantissa < 0.0;
                *D_EXP(mantissa) =
                    (*D_EXP(mantissa) & D_EXP_MANTISSA) | D_IMPLICIT;
                while (exponent < MINEXP) {
                    // @hack redundant: !inexact only avoids setting 1 twice
                    if (*D_LO(mantissa) & 1 && !inexact) {
                        inexact = 1;
                    }
                    *D_LO(mantissa) >>= 1;
                    if (*D_HI(mantissa) & 1) {
                        *D_LO(mantissa) |= D_LO_TOP;
                    }
                    *D_HI(mantissa) >>= 1;
                    exponent++;
                }
                if (negative) {
                    mantissa = -mantissa;
                }
            }
            *presult = mantissa;
        } else {
            inexact = 1;
        }

        // as the x87 does for a masked underflow
        if (inexact) {
            _set_statfp(ISW_UNDERFLOW);
        }
        unhandled &= ~FP_U;
    }

    if (flags & FP_P && cw & IEM_INEXACT) {
        _set_statfp(ISW_INEXACT);
        unhandled &= ~FP_P;
    }

    return unhandled == 0;
}

void _set_errno(int matherrtype)
{
    switch (matherrtype) {
    case _DOMAIN:
        errno = EDOM;
        break;
    case _SING:
    case _OVERFLOW:
        errno = ERANGE;
        break;
    }
}

// return <math.h>'s error type for flags, or 0 where FP_P is all they name
int _errcode(unsigned int flags)
{
    int type;

    if (flags & FP_TLOSS) {
        type = _TLOSS;
    } else if (flags & FP_I) {
        type = _DOMAIN;
    } else if (flags & FP_Z) {
        type = _SING;
    } else if (flags & FP_O) {
        type = _OVERFLOW;
    } else if (flags & FP_U) {
        type = _UNDERFLOW;
    } else {
        type = 0;
    }

    return type;
}

// restore cw. a named opcode lets _matherr change retval. set errno unless
// _matherr returns nonzero. return the final value of retval
double _umatherr(int type, unsigned int opcode, double arg1, double arg2,
                 double retval, unsigned int cw)
{
    struct _exception exc;

    exc.name = _get_fname(opcode);
    if (exc.name != 0) {
        exc.type = type;
        // copied as integers. an x87 load would make a signalling NaN quiet
        *(__int64 *)&exc.arg1 = *(__int64 *)&arg1;
        *(__int64 *)&exc.arg2 = *(__int64 *)&arg2;
        *(__int64 *)&exc.retval = *(__int64 *)&retval;
        _ctrlfp(cw, IMCW);
        if (!_matherr(&exc)) {
            _set_errno(type);
        }
        return exc.retval;
    }
    _ctrlfp(cw, IMCW);
    _set_errno(type);
    return retval;
}

double _handle_qnan1(unsigned int opcode, double x, unsigned int cw)
{
    if (!_matherr_flag) {
        return _umatherr(_DOMAIN, opcode, x, 0.0, x, cw);
    }

    errno = EDOM;
    _ctrlfp(cw, IMCW);
    return x;
}

double _except1(int flags, int opcode, double arg, double res, unsigned int cw)
{
    _FPIEEE_RECORD record;
    int type;

    if (_handle_exc(flags, &res, cw) == 0) {
        record.Operand2.OperandValid = 0;
        _raise_exc(&record, &cw, flags, opcode, &arg, &res);
    }

    type = _errcode(flags);

    if (!_matherr_flag && type) {
        return _umatherr(type, opcode, arg, 0.0, res, cw);
    }

    _set_errno(type);
    _ctrlfp(cw, IMCW);
    return res;
}
