#include "arm_save_text.h"
#include <cstdarg>
#include <cstdio>
#include <cstdlib>

void save_name_format(char16_t *out, size_t capacity, const char16_t *format,
                      ...)
{
    va_list args;
    va_start(args, format);
    auto write = [&](char16_t c) {
        if (capacity == 0) {
            std::abort();
        }
        *out++ = c;
        --capacity;
    };
    while (*format) {
        if (*format != '%') {
            write(*format++);
            continue;
        }
        ++format;
        if (*format == 's') {
            auto text = va_arg(args, char16_t *);
            while (*text) {
                write(*text++);
            }
            ++format;
            continue;
        }
        int width = 0;
        if (*format == '0' && format[1] >= '1' && format[1] <= '9') {
            width = format[1] - '0';
            format += 2;
        }
        if (*format++ != 'd') {
            std::abort();
        }
        char digits[16];
        int n = std::snprintf(digits, sizeof(digits), "%0*d", width,
                              va_arg(args, int));
        if (n < 0 || n >= static_cast<int>(sizeof(digits))) {
            std::abort();
        }
        for (int i = 0; i < n; ++i) {
            write(digits[i]);
        }
    }
    write(0);
    va_end(args);
}

long save_name_number(const char16_t *text, size_t capacity)
{
    char digits[128];
    if (capacity > sizeof(digits)) {
        std::abort();
    }
    for (size_t i = 0; i < capacity; ++i) {
        digits[i] = text[i] < 128 ? static_cast<char>(text[i]) : 0;
        if (digits[i] == 0) {
            return std::strtol(digits, nullptr, 10);
        }
    }
    std::abort();
}

bool save_name_equal(const char16_t *a, const char16_t *b, size_t capacity)
{
    for (size_t i = 0; i < capacity; ++i) {
        if (a[i] != b[i]) {
            return false;
        }
        if (!a[i]) {
            return true;
        }
    }
    std::abort();
}

void save_name_copy(char16_t *to, const char16_t *from, size_t capacity)
{
    for (size_t i = 0; i < capacity; ++i) {
        to[i] = from[i];
        if (!to[i]) {
            return;
        }
    }
    std::abort();
}
