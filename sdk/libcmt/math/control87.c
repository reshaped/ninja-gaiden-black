// convert between the <float.h> flags and the x87 control word

#include <float.h>
#include "libcmt/math/trans.h"

// return cw, a control word of the x87's, in <float.h>'s form
static unsigned int _abstract_cw(unsigned short cw)
{
    unsigned int control = 0;

    if (cw & IEM_INVALID) {
        control |= _EM_INVALID;
    }
    if (cw & IEM_ZERODIVIDE) {
        control |= _EM_ZERODIVIDE;
    }
    if (cw & IEM_OVERFLOW) {
        control |= _EM_OVERFLOW;
    }
    if (cw & IEM_UNDERFLOW) {
        control |= _EM_UNDERFLOW;
    }
    if (cw & IEM_INEXACT) {
        control |= _EM_INEXACT;
    }
    if (cw & IEM_DENORMAL) {
        control |= _EM_DENORMAL;
    }

    switch (cw & IMCW_RC) {
    case IRC_NEAR:
        control |= _RC_NEAR;
        break;
    case IRC_DOWN:
        control |= _RC_DOWN;
        break;
    case IRC_UP:
        control |= _RC_UP;
        break;
    case IRC_CHOP:
        control |= _RC_CHOP;
        break;
    }

    switch (cw & IMCW_PC) {
    case IPC_24:
        control |= _PC_24;
        break;
    case IPC_53:
        control |= _PC_53;
        break;
    case IPC_64:
        control |= _PC_64;
        break;
    }

    if (cw & IIC_AFFINE) {
        control |= _IC_AFFINE;
    }

    return control;
}

// return the x87's control word for control, one in <float.h>'s form
static unsigned int _hw_cw(unsigned int control)
{
    unsigned int cw = 0;

    if (control & _EM_INVALID) {
        cw |= IEM_INVALID;
    }
    if (control & _EM_ZERODIVIDE) {
        cw |= IEM_ZERODIVIDE;
    }
    if (control & _EM_OVERFLOW) {
        cw |= IEM_OVERFLOW;
    }
    if (control & _EM_UNDERFLOW) {
        cw |= IEM_UNDERFLOW;
    }
    if (control & _EM_INEXACT) {
        cw |= IEM_INEXACT;
    }
    if (control & _EM_DENORMAL) {
        cw |= IEM_DENORMAL;
    }

    switch (control & _MCW_RC) {
    case _RC_NEAR:
        cw |= IRC_NEAR;
        break;
    case _RC_DOWN:
        cw |= IRC_DOWN;
        break;
    case _RC_UP:
        cw |= IRC_UP;
        break;
    case _RC_CHOP:
        cw |= IRC_CHOP;
        break;
    }

    switch (control & _MCW_PC) {
    case _PC_64:
        cw |= IPC_64;
        break;
    case _PC_53:
        cw |= IPC_53;
        break;
    case _PC_24:
        cw |= IPC_24;
        break;
    }

    if (control & _IC_AFFINE) {
        cw |= IIC_AFFINE;
    }

    return cw;
}

unsigned int _control87(unsigned int control, unsigned int mask)
{
    unsigned short old_cw;
    unsigned int new_control;
    unsigned short new_cw;

    // @asm opcode: fstcw
    // clang-format off
    __asm {
        fstcw old_cw
    }
    // clang-format on

    new_control = (_abstract_cw(old_cw) & ~mask) | (control & mask);
    new_cw = _hw_cw(new_control);

    // @asm opcode: fldcw
    // clang-format off
    __asm {
        fldcw new_cw
    }
    // clang-format on

    return new_control;
}

// _control87, but it leaves the denormal operand's exception mask alone
unsigned int _controlfp(unsigned int control, unsigned int mask)
{
    return _control87(control, mask & ~_EM_DENORMAL);
}
