#include "libcmt/convert/fltintrn.h"
#include "libcmt/internal.h"
#include "libcmt/math/trans.h"
#include "libcmt/math/fpinit/values.inc"

void fp_thread_hook_empty(void);
void _fpmath(int set_precision);

// the compiler refers to it from each object that uses floating point. nothing
// reads its value
int _fltused = FLTUSED_INITIAL;

// long double counterpart of _fltused. no object refers to it
int _ldused = LDUSED_INITIAL;

_PVFI _FPinit = _fpmath;

_PVFV _FPmtinit = fp_thread_hook_empty;

_PVFV _FPmtterm = fp_thread_hook_empty;

// nonzero to have assembly math skip its error handling. nothing sets it
int __fastflag = 0;

void fp_thread_hook_empty(void)
{
}

void _cfltcvt_init(void)
{
    _cfltcvt_tab[CVT_CFLTCVT] = (_PVFV)_cfltcvt;
    _cfltcvt_tab[CVT_CROPZEROS] = (_PVFV)_cropzeros;
    _cfltcvt_tab[CVT_FASSIGN] = (_PVFV)_fassign;
    _cfltcvt_tab[CVT_FORCDECPT] = (_PVFV)_forcdecpt;
    _cfltcvt_tab[CVT_POSITIVE] = (_PVFV)_positive;
    _cfltcvt_tab[CVT_CFLTCVT_LONG] = (_PVFV)_cfltcvt;
}

void _fpmath(int set_precision)
{
    _cfltcvt_init();

    if (set_precision) {
        _setdefaultprecision();
    }

    // @asm opcode: fnclex
    // clang-format off
    __asm {
        fnclex
    }
    // clang-format on
}
