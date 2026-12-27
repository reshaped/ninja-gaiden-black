#include <string.h>

wchar_t *wcsncpy(wchar_t *to, const wchar_t *from, size_t count)
{
    wchar_t *start = to;

    while (count && (*to++ = *from++)) {
        count--;
    }

    if (count) {
        while (--count) {
            *to++ = 0;
        }
    }

    return start;
}
