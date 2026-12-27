#include <string.h>

size_t wcslen(const wchar_t *string)
{
    const wchar_t *end = string;

    while (*end++)
        ;

    return end - string - 1;
}
