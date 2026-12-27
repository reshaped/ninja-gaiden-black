#include <ctype.h>
#include <locale.h>
#include <string.h>
#include "libcmt/ctype/c_locale.h"
#include "libcmt/string/ascii.h"

int _strnicmp(const char *a, const char *b, size_t count)
{
    int lower_a, lower_b;

    if (count) {
        if (__lc_handle[LC_CTYPE] == _CLOCALEHANDLE) {
            return __ascii_strnicmp(a, b, count);
        }

        // this never runs, since nothing sets another locale
        do {
            lower_a = tolower((unsigned char)*a++);
            lower_b = tolower((unsigned char)*b++);
        } while (--count && lower_a && lower_a == lower_b);

        return lower_a - lower_b;
    }

    return 0;
}
