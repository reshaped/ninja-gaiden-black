// case-insensitive string comparison in the C locale
#ifndef LIBCMT_STRING_ASCII_H
#define LIBCMT_STRING_ASCII_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// compare a and b as unsigned bytes, with A to Z made lower case. each returns
// -1, 0 or 1 as a sorts before, with or after b
int __cdecl __ascii_stricmp(const char *a, const char *b);
// __ascii_stricmp over at most count bytes
int __cdecl __ascii_strnicmp(const char *a, const char *b, size_t count);

#ifdef __cplusplus
}
#endif

#endif
