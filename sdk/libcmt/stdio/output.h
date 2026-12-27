// shared declarations for printf and wprintf formatting
#ifndef LIBCMT_STDIO_OUTPUT_H
#define LIBCMT_STDIO_OUTPUT_H
#include <stdarg.h>
#include <stdio.h>
#include <wchar.h>
#include "libcmt/convert/fltintrn.h"

// a conversion's flags, and what sets each
#define FL_SIGN 0x00001 // '+'
#define FL_SIGNSP 0x00002 // ' '
#define FL_LEFT 0x00004 // '-'
#define FL_LEADZERO 0x00008 // '0'
#define FL_LONG 0x00010 // 'l'
#define FL_SHORT 0x00020 // 'h', or _woutput's %C or %S with no size
#define FL_SIGNED 0x00040 // a type whose number has a sign
#define FL_ALTERNATE 0x00080 // '#'
#define FL_NEGATIVE 0x00100 // a negative number
#define FL_FORCEOCTAL 0x00200 // %#o, whose digits must begin with a 0
#define FL_WIDECHAR 0x00800 // 'w', or _output's %C or %S with no size
#define FL_I64 0x08000 // "I64"

#define BUFFERSIZE 512 // the characters of a conversion kept on the stack
#define MAXPRECISION 512 // the most precision a number gets
#define DEFAULT_PRECISION 6 // for a %e, %f or %g that gives none

// the conversions of floating point, called through _cfltcvt_tab
#define CALL_CFLTCVT(arg, buffer, format, precision, caps)                     \
    ((void (*)(_CRT_DOUBLE *, char *, int, int,                                \
               int))_cfltcvt_tab[CVT_CFLTCVT])(arg, buffer, format, precision, \
                                               caps)
#define CALL_CROPZEROS(buffer)                                                 \
    ((void (*)(char *))_cfltcvt_tab[CVT_CROPZEROS])(buffer)
#define CALL_FORCDECPT(buffer)                                                 \
    ((void (*)(char *))_cfltcvt_tab[CVT_FORCDECPT])(buffer)

// ST_NORMAL writes the character just read as literal text. each other state
// identifies its part in a conversion
typedef enum STATE {
    ST_NORMAL,
    ST_PERCENT,
    ST_FLAG,
    ST_WIDTH,
    ST_DOT,
    ST_PRECIS,
    ST_SIZE,
    ST_TYPE
} STATE;
#define NUMSTATES (ST_TYPE + 1)

// a format character's class, by the part of a conversion it can be
typedef enum CHARTYPE {
    CH_OTHER, // none
    CH_PERCENT,
    CH_DOT,
    CH_STAR,
    CH_ZERO,
    CH_DIGIT,
    CH_FLAG,
    CH_SIZE,
    CH_TYPE
} CHARTYPE;

// what %Z prints, laid out as the kernel's STRING. for %wZ, Buffer holds wide
// characters. Length is in bytes for both
typedef struct _count_string {
    short Length;
    short MaximumLength;
    char *Buffer;
} _count_string;

// whether s is a string stream with no string. the engines count the characters
// for it, and write none
#define STREAM_ONLY_COUNTS(s) (((s)->_flag & _IOSTRG) && (s)->_base == NULL)

// the class of the character c, CH_OTHER outside ' ' to 'x'
#define FIND_CHAR_CLASS(table, c)                                              \
    ((c) < ' ' || (c) > 'x' ? CH_OTHER : (table)[(c) - ' '] & 0xf)
// the state that a character of class chclass leads to from state
#define FIND_NEXT_STATE(table, chclass, state)                                 \
    ((table)[(chclass) * NUMSTATES + (state)] >> 4)

#ifdef __cplusplus
extern "C" {
#endif

// two tables in the same bytes, which the two macros above read: the classes in
// the low halves, and the states in the high halves
extern const char __lookuptable['x' - ' ' + 1];
// what a null string prints as, narrow and wide. %Z prints the narrow one
extern const char __nullstring[];
extern const wchar_t __wnullstring[];

// write format to stream, with the arguments at argptr. the caller holds
// stream's lock. it returns how many characters it wrote, or -1 where its last
// put failed. a string stream fails every put once it is full, so -1 from one
// means that the text didn't fit
int __cdecl _output(FILE *stream, const char *format, va_list argptr);
// _output for a format of wide characters. a U+FFFF counts as a put that
// failed, though it is written
int __cdecl _woutput(FILE *stream, const wchar_t *format, va_list argptr);

#ifdef __cplusplus
}
#endif

#endif
