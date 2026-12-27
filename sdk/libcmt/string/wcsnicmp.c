#include <ctype.h>
#include <locale.h>
#include <string.h>
#include "libcmt/ctype/c_locale.h"

int _wcsnicmp(const wchar_t *a, const wchar_t *b, size_t count)
{
    wchar_t lower_a, lower_b;
    int result = 0;

    if (count) {
        if (__lc_handle[LC_CTYPE] == _CLOCALEHANDLE) {
            do {
                lower_a = ASCII_TOWLOWER(*a);
                lower_b = ASCII_TOWLOWER(*b);
                a++;
                b++;
            } while (--count && lower_a && lower_a == lower_b);
        } else {
            // this never runs, since nothing sets another locale
            do {
                lower_a = towlower(*a++);
                lower_b = towlower(*b++);
            } while (--count && lower_a && lower_a == lower_b);
        }
        result = lower_a - lower_b;
    }

    return result;
}
