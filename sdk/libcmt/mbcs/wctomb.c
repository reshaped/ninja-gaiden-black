#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include "libcmt/internal.h"

// only characters that fit in one byte can be written in the C locale
int wctomb(char *s, wchar_t wchar)
{
    if (!s) {
        return 0;
    }

    if (wchar > UCHAR_MAX) {
        errno = EILSEQ;
        return -1;
    }

    *s = (char)wchar;
    return 1;
}
