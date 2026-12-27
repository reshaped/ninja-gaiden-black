#include <math.h>
#include "libcmt/math/trans.h"

// the errors that the assembly gives beyond <math.h>'s
#define ERROR_QUIET_NAN 7 // an argument is a quiet NaN
#define ERROR_INEXACT 8

// report exc->type for an assembly math function and leave its result in
// exc->retval. opcode is its _FP_OPERATION_CODE from <fpieee.h>. raise any
// exception unmasked in the caller's control word *pcw. a quiet NaN gives a
// domain error without raising an exception. _matherr_flag stays set, so errors
// go straight to _set_errno
//
// scale underflows up by 2^1536 and overflows down by 2^1536 before calling
void _87except(int opcode, struct _exception *exc, unsigned short *pcw)
{
    int flags = 0;
    unsigned int cw = *pcw;
    _FPIEEE_RECORD record;

    switch (exc->type) {
    case _DOMAIN:
    case _TLOSS:
        flags = FP_I;
        break;
    case _SING:
        flags = FP_Z;
        break;
    case _OVERFLOW:
        flags = FP_O | FP_P;
        break;
    case _UNDERFLOW:
        flags = FP_U | FP_P;
        break;
    case ERROR_QUIET_NAN:
        exc->type = _DOMAIN;
        break;
    case ERROR_INEXACT:
        flags = FP_P;
        break;
    }

    if (flags && !_handle_exc(flags, &exc->retval, cw)) {
        if (opcode == _FpCodeAtan2 || opcode == _FpCodeFmod ||
            opcode == _FpCodePow) {
            record.Operand2.Value.Fp64Value = exc->arg2;
            record.Operand2.OperandValid = 1;
            record.Operand2.Format = _FpFormatFp64;
        } else {
            record.Operand2.OperandValid = 0;
        }
        _raise_exc(&record, &cw, flags, opcode, &exc->arg1, &exc->retval);
    }

    // @bug logic: cw is never stored back to *pcw, which the assembly loads
    // again after the call. what a handler changed in cw is lost
    _ctrlfp(cw, IMCW);

    if (exc->type == ERROR_INEXACT || _matherr_flag || !_matherr(exc)) {
        _set_errno(exc->type);
    }
}
