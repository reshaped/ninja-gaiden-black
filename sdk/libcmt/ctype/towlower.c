#include <ctype.h>
#include <limits.h>
#include <locale.h>
#include "libcmt/ctype/c_locale.h"

wchar_t towlower(wchar_t c)
{
    // @hack redundant: a test of WEOF, which every path below returns as is
    if (c == WEOF) {
        return c;
    }

    if (__lc_handle[LC_CTYPE] == _CLOCALEHANDLE) {
        return ASCII_TOWLOWER(c);
    }

    // @hack redundant: this if, since the last return is the same
    if (c < UCHAR_MAX + 1 && !iswupper(c)) {
        return c;
    }

    return c;
}
