#include "libcmt/math/trans.h"

double _frnd(double x)
{
    double result;

    // @asm opcode: frndint
    // clang-format off
    __asm {
        fld x
        frndint
        fstp result
    }
    // clang-format on
    return result;
}
