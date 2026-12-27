// x87 status and control words for CRT math functions

#include "libcmt/math/trans.h"

// 2 to the 1041st, too large for a double or an int
_FP80 tbyte_big = {0, 0, 0, 0x8000, 0x4410};
// near 2 to the -4095th, too small for a double
_FP80 tbyte_small = {1, 0, 0, 0x8000, 0x3000};

unsigned int _statfp(void)
{
    short status;

    // @asm opcode: fstsw
    // clang-format off
    __asm {
        fstsw status
    }
    // clang-format on
    return status;
}

unsigned int _clrfp(void)
{
    short status;

    // @asm opcode: fnclex
    // clang-format off
    __asm {
        fnstsw status
        fnclex
    }
    // clang-format on
    return status;
}

unsigned int _ctrlfp(unsigned int newctrl, unsigned int mask)
{
    short old_cw;
    short new_cw;

    // @asm opcode: fstcw
    // clang-format off
    __asm {
        fstcw old_cw
    }
    // clang-format on
    new_cw = (newctrl & mask) | (old_cw & ~mask);
    // @asm opcode: fldcw
    // clang-format off
    __asm {
        fldcw new_cw
    }
    // clang-format on
    return old_cw;
}

// set each flag by an operation that raises its exception. the fwait has an
// unmasked one raised at once
void _set_statfp(unsigned int sw)
{
    int as_int;
    double as_double;

    if (sw & ISW_INVALID) {
        // @asm opcode: fwait
        // clang-format off
        __asm {
            fld tbyte ptr tbyte_big
            fistp as_int
            fwait
        }
        // clang-format on
    }
    if (sw & ISW_OVERFLOW) {
        // @asm opcode: fwait. nothing reads the status in ax
        // clang-format off
        __asm {
            fstsw ax
            fld tbyte ptr tbyte_big
            fstp as_double
            fwait
            fstsw ax
        }
        // clang-format on
    }
    if (sw & ISW_UNDERFLOW) {
        // @asm opcode: fwait
        // clang-format off
        __asm {
            fld tbyte ptr tbyte_small
            fstp as_double
            fwait
        }
        // clang-format on
    }
    if (sw & ISW_ZERODIVIDE) {
        // @asm opcode: fwait
        // clang-format off
        __asm {
            fldz
            fld1
            fdivr
            fstp st(0)
            fwait
        }
        // clang-format on
    }
    if (sw & ISW_INEXACT) {
        // no double holds pi
        // @asm opcode: fldpi
        // clang-format off
        __asm {
            fldpi
            fstp as_double
            fwait
        }
        // clang-format on
    }
}
