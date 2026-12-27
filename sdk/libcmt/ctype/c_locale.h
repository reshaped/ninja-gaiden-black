// C locale settings omitted from <ctype.h>. these stay fixed because the game
// has no setlocale
#ifndef LIBCMT_CTYPE_C_LOCALE_H
#define LIBCMT_CTYPE_C_LOCALE_H

#include <locale.h>

typedef unsigned long LCID;

// the C locale's handle, under which only A to Z have a lower case
#define _CLOCALEHANDLE 0
// c in the C locale's lower case. it evaluates c up to three times
#define ASCII_TOWLOWER(c)                                                      \
    (((c) >= L'A' && (c) <= L'Z') ? (c) - L'A' + L'a' : (c))

#ifdef __cplusplus
extern "C" {
#endif

extern char __decimal_point[2]; // single-character decimal point string
// the locale of each LC_ category, always _CLOCALEHANDLE
extern LCID __lc_handle[LC_MAX - LC_MIN + 1];
// _MB_CP_SBCS, the code page that _setmbcp takes _MB_CP_LOCALE to mean
extern int __lc_codepage;

#ifdef __cplusplus
}
#endif

#endif
