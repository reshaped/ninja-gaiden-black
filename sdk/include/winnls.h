// wide string comparison and multibyte conversion to UTF-16
#ifndef WINNLS_H
#define WINNLS_H
#include <windef.h>
#include <winnt.h>

// for CompareStringW's flags
#define NORM_IGNORECASE 0x1
#define NORM_IGNORESYMBOLS 0x4
#define SORT_STRINGSORT 0x1000 // changes nothing

#define CSTR_LESS_THAN 1
#define CSTR_EQUAL 2
#define CSTR_GREATER_THAN 3

#define CP_UTF7 65000
#define CP_UTF8 65001

#ifdef __cplusplus
extern "C" {
#endif

// compare the low bytes of characters in a and b. length -1 stops at the null.
// return a CSTR_ result or zero for a null pointer. the string whose length
// limit is reached first compares greater even if the other ends there
int __stdcall CompareStringW(unsigned long flags, const WCHAR *a, int a_length,
                             const WCHAR *b, int b_length);
// convert CP_UTF8 or the console code page to UTF-16. source_length == -1
// includes the terminating null. return the character count written, or the
// required count if target_length is zero. errors and CP_UTF7 return zero.
//
// the console code page appends a null and includes it in the count. counts of
// 65,536 or more are incorrect. target_length values of 32,768 or more can
// cause failure.
//
// CP_UTF8 skips input validation. a final sequence one byte short causes a read
// past the end of source
int __stdcall MultiByteToWideChar(unsigned int code_page, unsigned long flags,
                                  const char *source, int source_length,
                                  WCHAR *target, int target_length);

#ifdef __cplusplus
}
#endif

#endif
