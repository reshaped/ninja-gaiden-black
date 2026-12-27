#include <string.h>

wchar_t *wcscpy(wchar_t *to, const wchar_t *from)
{
    wchar_t *at = to;

    while (*at++ = *from++)
        ;

    return to;
}
