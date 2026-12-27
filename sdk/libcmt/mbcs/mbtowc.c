#include <stdlib.h>

// each C locale character occupies one byte. widen it as an unsigned value
int mbtowc(wchar_t *pwc, const char *s, size_t n)
{
    if (!s || n == 0) {
        return 0;
    }

    if (!*s) {
        if (pwc) {
            *pwc = 0;
        }
        return 0;
    }

    if (pwc) {
        *pwc = (unsigned char)*s;
    }

    return 1;
}
