// printf and scanf use _cfltcvt_tab for floating-point conversions
#ifndef LIBCMT_CONVERT_FLTINTRN_H
#define LIBCMT_CONVERT_FLTINTRN_H
#include <wchar.h>
#include "libcmt/internal.h"

// a double and a float, each in a struct so that it is copied as bytes. loading
// it into the x87 would make a signalling NaN quiet
typedef struct _CRT_DOUBLE {
    double x;
} _CRT_DOUBLE;
typedef struct _CRT_FLOAT {
    float f;
} _CRT_FLOAT;
// the x87's long double: 64 bits of mantissa, the leading one written out, and
// then the word of the sign and the exponent
typedef struct _LDOUBLE {
    unsigned char ld[10];
} _LDOUBLE;
// an _LDOUBLE with 16 more bits below its mantissa. the shifts and the add
// take it as a 96-bit integer, its lowest byte first
typedef struct _LDBL12 {
    unsigned char ld12[12];
} _LDBL12;

// the word of the sign and the exponent: the sign's bit, and the exponent's
// bits, which are all set in an infinity or a NaN. a number from 1 to below 2
// has the exponent LD_BIAS
#define LD_SIGN 0x8000
#define LD_MAXEXP 0x7fff
#define LD_BIAS 0x3fff
// the leading bit, in the high 32 bits of the mantissa
#define LD_LEADING_BIT 0x80000000

// the 16 or the 32 bits of *p at offset, in bytes
#define LD12_U16(p, offset) (*(unsigned short *)((p)->ld12 + (offset)))
#define LD12_U32(p, offset) (*(unsigned long *)((p)->ld12 + (offset)))
// the three 32-bit words of *p as a 96-bit integer
#define LD12_LOW(p) LD12_U32(p, 0)
#define LD12_MIDDLE(p) LD12_U32(p, 4)
#define LD12_HIGH(p) LD12_U32(p, 8)
// *p's parts as a long double. LD12_EXTRA is the 16 bits below its mantissa
#define LD12_EXTRA(p) LD12_U16(p, 0)
#define LD12_MANTISSA_LOW(p) LD12_U32(p, 2)
#define LD12_MANTISSA_HIGH(p) LD12_U32(p, 6)
#define LD12_SIGN_EXPONENT(p) LD12_U16(p, 10)
// the parts of *p, an _LDOUBLE
#define LD10_MANTISSA_LOW(p) (*(unsigned long *)((p)->ld))
#define LD10_MANTISSA_HIGH(p) (*(unsigned long *)((p)->ld + 4))
#define LD10_SIGN_EXPONENT(p) (*(unsigned short *)((p)->ld + 8))

#define MAX_MAN_DIGITS 21

// a number's sign and decimal digits, as I10_OUTPUT gives them. the digits in
// man all come after the point, and exp is the power of ten: 25 is "25" with
// exp 2
typedef struct FOS {
    short exp;
    char sign; // ' ' or '-'
    char ManLen;
    char man[MAX_MAN_DIGITS + 1];
} FOS;

// a FOS as _fltout2 gives it to the conversions to text
typedef struct _strflt {
    int sign; // ' ' or '-'
    int decpt; // the power of ten, FOS.exp
    int flag; // 0 for an infinity or a NaN, else 1
    char *mantissa;
} *STRFLT;

// _cfltcvt_tab's entries
enum {
    CVT_CFLTCVT,
    CVT_CROPZEROS,
    CVT_FASSIGN,
    CVT_FORCDECPT,
    CVT_POSITIVE,
    CVT_CFLTCVT_LONG, // _cfltcvt again, for a long double
    CVT_ENTRIES
};

#ifdef __cplusplus
extern "C" {
#endif

// the conversions that printf and scanf call, by their CVT_. nothing calls the
// last two. every entry is _fptrap until the floating-point package starts and
// sets each to the function it is named for. a caller casts an entry back to
// that function's type
extern _PVFV _cfltcvt_tab[CVT_ENTRIES];
// end the program with the run-time error _RT_FLOAT
void __cdecl _fptrap(void);

// write *argument as text into buffer, of _CVTBUFSIZE + precision characters,
// and return buffer. format is printf's 'e', 'E' or 'f', and any other is 'g',
// whose precision must be 1 or more. 'g' keeps the zeros that end its fraction.
// an exponent has three digits, after an 'E' where caps is nonzero. an infinity
// or a NaN is written as I10_OUTPUT's text for it, which is cut and rounded as
// if it were digits
char *__cdecl _cfltcvt(_CRT_DOUBLE *argument, char *buffer, int format,
                       int precision, int caps);
// remove trailing zeros from the fractional part in buffer. if no fractional
// digits remain, remove the decimal point too
void __cdecl _cropzeros(char *buffer);
// add the decimal point that the number in buffer lacks, before its exponent
// or at its end. buffer needs room for the character
void __cdecl _forcdecpt(char *buffer);
// return 1 where *argument is 0 or more, else 0
int __cdecl _positive(double *argument);
// convert the text at number and store it at argument: as _atodbl does where
// is_double is nonzero, else as _atoflt does. a number out of range isn't
// reported
void __cdecl _fassign(int is_double, char *argument, char *number);

// set *flt to x as I10_OUTPUT gives it, to 17 digits, and return flt.
// flt->mantissa points to resultstr, which needs 18 characters and must last as
// long as *flt
STRFLT __cdecl _fltout2(_CRT_DOUBLE x, STRFLT flt, char *resultstr);
// write digits characters from the mantissa to buf, rounding by the next digit
// or padding with zeros. a carry can add a digit and increment pflt->decpt.
// allow digits + 2 characters. a negative digit count gives an empty string and
// still needs two characters
void __cdecl _fptostr(char *buf, int digits, STRFLT pflt);
// the output_flags bit that makes ndigits count the digits after the point
#define SO_FFORMAT 1
// store the sign and up to ndigits rounded digits in *fos. trim trailing zeros
// and limit the count to MAX_MAN_DIGITS. values outside double range may have
// leading zeros. zero has sign ' '. return 1 for finite values or 0 for
// infinity or NaN, with text in man identifying the result.
//
// ndigits must be positive except with SO_FFORMAT. that mode prints zero for
// magnitudes below the last requested place value even if rounding would give a
// nonzero digit
int __cdecl I10_OUTPUT(_LDOUBLE ld, int ndigits, unsigned int output_flags,
                       FOS *fos);

typedef enum {
    INTRNCVT_OK,
    INTRNCVT_OVERFLOW, // too large, and stored as an infinity
    // too small for a normal number, and stored as a denormal or a 0
    INTRNCVT_UNDERFLOW
} INTRNCVT_STATUS;

// convert the initial number in str using __strgtold12. missing numbers and
// magnitudes too small for long double become zero with INTRNCVT_OK. normal
// results round to nearest with ties toward zero. a subnormal result can be one
// unit low in the last place. if the first rounding carries into a power of two
// in the subnormal range, conversion can store twice that power or zero
INTRNCVT_STATUS __cdecl _atodbl(_CRT_DOUBLE *d, char *str);
INTRNCVT_STATUS __cdecl _atoflt(_CRT_FLOAT *f, char *str);
// __strgtold12's failures
#define SLD_UNDERFLOW 1 // a power of ten below -5200: *pld12 is 0
#define SLD_OVERFLOW 2 // a power of ten above 5200: *pld12 is an infinity
#define SLD_NODIGITS 4 // no number: *pld12 is 0
// skip leading whitespace and parse up to 24 significant digits into *pld12.
// set *p_end_ptr past the number. return zero or an SLD_ error. even a
// successful conversion may produce infinity, a subnormal or zero.
//
// exponents start with e, E, d or D. implicit_E also accepts a sign alone. add
// scale to the power of ten if there is no exponent and subtract decpt if there
// is no decimal point. mult12 supplies keep_extra to __multtenpow12
unsigned int __cdecl __strgtold12(_LDBL12 *pld12, const char **p_end_ptr,
                                  const char *str, int mult12, int scale,
                                  int decpt, int implicit_E);
// set *ld to the whole number that length digits make, 1 to 24 of them. each is
// a value from 0 to 9, not a character, but the last can be rounded up to 10.
// the digits must not all be 0, or it never returns
void __cdecl __mtold12(char *digits, unsigned int length, _LDBL12 *ld);
// multiply *ld by 10^power for power from -8191 through 8191. if keep_extra is
// zero and power is nonzero, first clear the 16 bits below the mantissa
void __cdecl __multtenpow12(_LDBL12 *ld, int power, unsigned int keep_extra);
// multiply *px by *py, and keep the 16 bits below the mantissa. where either is
// an infinity or a NaN, or the product is too large, *px is an infinity. a
// product too small is a denormal or a 0
void __cdecl __ld12mul(_LDBL12 *px, _LDBL12 *py);
// add *y to *x, or shift *p left or right by one bit, as 96-bit integers. a bit
// carried or shifted out is lost
void __cdecl __add_12(_LDBL12 *x, _LDBL12 *y);
void __cdecl __shl_12(_LDBL12 *p);
void __cdecl __shr_12(_LDBL12 *p);
// store x + y in *sum and return its carry, 0 or 1
int __cdecl __addl(unsigned long x, unsigned long y, unsigned long *sum);

// return the value of ch as a decimal digit, or -1. it knows ASCII's digits,
// the fullwidth ones and 16 other sets
int __cdecl _wchartodigit(wchar_t ch);

#ifdef __cplusplus
}
#endif

#endif
