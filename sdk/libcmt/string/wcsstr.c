#include <string.h>

wchar_t *wcsstr(const wchar_t *string, const wchar_t *find)
{
    const wchar_t *start = string;
    const wchar_t *string_at, *find_at;

    if (!*find) {
        return (wchar_t *)string;
    }

    while (*start) {
        string_at = start;
        find_at = find;

        while (*string_at && *find_at && !(*string_at - *find_at)) {
            string_at++;
            find_at++;
        }

        if (!*find_at) {
            return (wchar_t *)start;
        }

        start++;
    }

    return NULL;
}
