// scalar truncation, cosine, exponential and logarithm

#include "d3d8/math.h"
#include "d3d8/section.h"

// @hack implicit: omits return instead of setting a local in the block and
// returning it
// @asm operand: cvttss2si reads x from its place on the stack. the code for
// _mm_cvtt_ss2si loads x into a register first
int __stdcall float_truncate(float x)
{
#ifdef NGB_ARM64
    return x >= -2147483648.0F && x < 2147483648.0F ? (int)x
                                                    : (-2147483647 - 1);
#else
    // clang-format off
    __asm cvttss2si eax, x
    // clang-format on
#endif
}

// @hack implicit: no return, instead of returning a local that the block sets
// @asm operand: D3DDevice_SetLight stores its first cosine across the call for
// the second. if this function used cos, D3DDevice_SetLight would keep that
// cosine on the x87 stack
float __stdcall float_cosine(float x)
{
#ifdef NGB_ARM64
    return cos(x);
#else
    // clang-format off
    __asm {
        fld x
        fcos
    }
    // clang-format on
#endif
}

// what ftst sets in the high byte of the x87's status word
#define STATUS_HIGH_C0 0x01 // the value is negative
#define STATUS_HIGH_C3 0x40 // the value is 0

// split x * log2(e) into an integer n and a fraction f. f2xm1 followed by
// adding one gives 2^abs(f). take its reciprocal for negative f, then scale by
// 2^n. ch stays zero, so fchs never runs
// @hack implicit: no return, instead of returning a local that the block sets
// @asm opcode: f2xm1 and fscale
float __stdcall float_exp(float x)
{
#ifdef NGB_ARM64
    // each ordinary step rounds to 24 bits. so does the 1 added to f2xm1's
    // result, which leaves 2^abs(f) rounded once
    float exponent = (float)(x * 1.4426950408889634);
    float whole = __builtin_rintf(exponent);
    float rest = exponent - whole;
    float grown = pow(2.0, __builtin_fabsf(rest));
    if (rest < 0.0F) {
        grown = 1.0F / grown;
    }
    return __builtin_ldexpf(grown, (int)whole);
#else
    unsigned short whole_status, rest_status;
    // clang-format off
    __asm {
        fld x
        xor ch, ch
        fldl2e
        fmul
        fld st(0)
        frndint
        ftst
        fstsw whole_status
        fwait
        fxch st(1)
        fsub st, st(1)
        ftst
        fstsw rest_status
        fabs
        f2xm1
        fld1
        fadd
        test word ptr rest_status+1, STATUS_HIGH_C0
        je positive
        fld1
        fdivr
    positive:
        test word ptr whole_status+1, STATUS_HIGH_C3
        jne scaled
        fscale
    scaled:
        or ch, ch
        je done
        fchs
    done:
        fxch st(1)
        fstp st(0)
    }
    // clang-format on
#endif
}

// @hack implicit: no return, instead of returning a local that the block sets
// @asm operand: fyl2x takes x above ln 2, so the block loads ln 2 before x. the
// code for log loads x first and exchanges the two
float __stdcall float_log(float x)
{
#ifdef NGB_ARM64
    return log(x);
#else
    // clang-format off
    __asm {
        fldln2
        fld x
        fyl2x
    }
    // clang-format on
#endif
}
