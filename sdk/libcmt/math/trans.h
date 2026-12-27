// CRT math exceptions, x87 status and control words and double representation
#ifndef LIBCMT_MATH_TRANS_H
#define LIBCMT_MATH_TRANS_H
#include <fpieee.h>

// the exceptions a result raised, as the functions below take them in flags. a
// result raises at most one of the first four. the bits are not the x87's
#define FP_O 0x01 // overflow
#define FP_U 0x02 // underflow
#define FP_Z 0x04 // division by zero
#define FP_I 0x08 // invalid operation
#define FP_P 0x10 // inexact result
#define FP_TLOSS 0x20 // a total loss of significance, no IEEE exception

// the exception flags of the x87's status word
#define ISW_INVALID 0x0001
#define ISW_ZERODIVIDE 0x0004
#define ISW_OVERFLOW 0x0008
#define ISW_UNDERFLOW 0x0010
#define ISW_INEXACT 0x0020

// the x87's control word. an IEM_ bit masks its exception while it is set
#define IEM_INVALID 0x0001
#define IEM_DENORMAL 0x0002
#define IEM_ZERODIVIDE 0x0004
#define IEM_OVERFLOW 0x0008
#define IEM_UNDERFLOW 0x0010
#define IEM_INEXACT 0x0020
#define IMCW_EM 0x003f // the six IEM_ bits
#define IMCW_PC 0x0300 // the precision, one of IPC_
#define IPC_24 0x0000
#define IPC_53 0x0200
#define IPC_64 0x0300
#define IMCW_RC 0x0c00 // the rounding, one of IRC_
#define IRC_NEAR 0x0000
#define IRC_DOWN 0x0400
#define IRC_UP 0x0800
#define IRC_CHOP 0x0c00 // toward 0
// set for infinities that keep their signs. the x87 since the 387 keeps them
// even where it is clear
#define IIC_AFFINE 0x1000
#define IMCW 0xffff // the whole word

// pointers into a double lvalue x: its top 16 bits, and its high and low 32
#define D_EXP(x) ((unsigned short *)&(x) + 3)
#define D_HI(x) ((unsigned long *)&(x) + 1)
#define D_LO(x) ((unsigned long *)&(x))
// the bits of *D_EXP(x). the exponent's are all set in an infinity or a NaN,
// and all clear in a denormal or a zero
#define D_SIGN 0x8000
#define D_EXPONENT 0x7ff0
// the exponent's lowest bit, where a normal double's implicit 1 stands
#define D_IMPLICIT 0x0010
#define D_EXP_MANTISSA 0x000f // the mantissa's top 4 bits
#define D_HI_MANTISSA 0x000fffff // the mantissa's top 20 bits, in *D_HI(x)
// the top bit of *D_LO(x), which a mantissa shift moves to or from *D_HI(x)
#define D_LO_TOP 0x80000000
// whether x is a denormal, which a zero isn't
#define IS_D_DENORM(x)                                                         \
    ((*D_EXP(x) & D_EXPONENT) == 0 && ((*D_HI(x) & D_HI_MANTISSA) || *D_LO(x)))
// the high word of +infinity and of -infinity. the low word is 0
#define D_HI_PINF 0x7ff00000
#define D_HI_NINF 0xfff00000
// whether x is +infinity, and whether it is -infinity
#define IS_D_INF(x) (*D_HI(x) == D_HI_PINF && *D_LO(x) == 0)
#define IS_D_MINF(x) (*D_HI(x) == D_HI_NINF && *D_LO(x) == 0)

// the special doubles, as _sptype tells them apart
#define T_PINF 1 // +infinity
#define T_NINF 2 // -infinity
#define T_QNAN 3 // a quiet NaN
#define T_SNAN 4 // a signalling NaN

// a double given by its words, the low one first, for one without a literal
typedef union DoubleWords {
    unsigned long words[2];
    double value;
} DoubleWords;

#ifdef __cplusplus
extern "C" {
#endif

extern DoubleWords _d_inf; // +infinity
// the indefinite: the negative quiet NaN of a masked invalid x87 operation
extern DoubleWords _d_ind;
extern DoubleWords _d_max; // DBL_MAX
extern DoubleWords _d_mzero; // -0
// nonzero to have the math functions set errno without a call of _matherr. it
// starts nonzero, and nothing writes it
extern int _matherr_flag;

// return the x87's status word, in the low 16 bits
unsigned int __cdecl _statfp(void);
// clear the x87's exception flags, and return the status word from before
unsigned int __cdecl _clrfp(void);
// set the bits of mask in the x87's control word to newctrl's, and return the
// word from before
unsigned int __cdecl _ctrlfp(unsigned int newctrl, unsigned int mask);
// set the x87's exception flags that sw names. an overflow or an underflow sets
// ISW_INEXACT too. the control word must mask each exception whose flag is set,
// or the x87 raises it here
void __cdecl _set_statfp(unsigned int sw);
// set the x87's precision to a double's 53 bits
void __cdecl _setdefaultprecision(void);

// finish a math function of one argument, which ran with every exception
// masked. flags are the exceptions its result res raised. opcode is its
// _FP_OPERATION_CODE, and cw its caller's control word. it returns the result
//
// _handle_exc deals with the exceptions that cw masks. where cw leaves one
// unmasked, _raise_exc raises one exception for all of flags. an error then
// goes to _matherr or errno, as _matherr_flag says. FP_P alone is no error. a
// handler or _matherr may change the result. cw is restored, with any change
// that a handler made to it
double __cdecl _except1(int flags, int opcode, double arg, double res,
                        unsigned int cw);
// _except1 for a function whose argument x is a quiet NaN. the error is
// _DOMAIN, but no exception is raised. it restores cw, and returns x or the
// retval that _matherr set
double __cdecl _handle_qnan1(unsigned int opcode, double x, unsigned int cw);
// raise the first of FP_I, FP_Z, FP_O, FP_U and FP_P that flags names. flags
// must name at least one. the caller sets record's Operand2, or clears
// Operand2.OperandValid. the x87's exception flags are cleared
//
// where a handler lets execution go on, *presult takes its result, and *pcw
// unmasks the exceptions it enabled. *pcw then rounds to nearest, whatever the
// handler asked for
void __cdecl _raise_exc(_FPIEEE_RECORD *record, unsigned int *pcw, int flags,
                        int opcode, double *parg1, double *presult);
// set the x87 status bits for exceptions masked by cw and update *presult on
// overflow or underflow. return 0 if cw leaves an exception unmasked, else 1.
// _set_statfp requires the active x87 control word to mask these exceptions too
//
// on underflow the caller supplies *presult scaled up by 2^1536. truncate
// toward zero to a denormal or zero regardless of the rounding mode in cw. set
// the underflow flag for lost bits, a zero input result or FP_P in flags
int __cdecl _handle_exc(unsigned int flags, double *presult, unsigned int cw);
// set errno for an error type of <math.h>: EDOM for _DOMAIN, and ERANGE for
// _SING and _OVERFLOW. any other type leaves errno as it was
void __cdecl _set_errno(int matherrtype);

// round x to an integer, as the x87's control word says
double __cdecl _frnd(double x);
// return which T_ x is, or 0 for a finite x
int __cdecl _sptype(double x);
// split a finite x into a mantissa, which it returns, and a power of two in
// *pexp. the mantissa has x's sign, and a magnitude from 0.5 to below 1. a zero
// of either sign gives +0 and a power of 0
double __cdecl _decomp(double x, int *pexp);

#ifdef __cplusplus
}
#endif

#endif
