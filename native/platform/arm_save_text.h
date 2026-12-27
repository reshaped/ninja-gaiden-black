#pragma once

// Xbox char16_t holds UTF-16. Darwin's wide CRT expects 32-bit characters.
// These are the formats used in the recovered save name and time callers.
#include <stddef.h>

static_assert(sizeof(char16_t) == 2 && sizeof(wchar_t) == 4);
void save_name_format(char16_t *out, size_t capacity, const char16_t *format,
                      ...);
long save_name_number(const char16_t *text, size_t capacity);
bool save_name_equal(const char16_t *a, const char16_t *b, size_t capacity);
void save_name_copy(char16_t *to, const char16_t *from, size_t capacity);
