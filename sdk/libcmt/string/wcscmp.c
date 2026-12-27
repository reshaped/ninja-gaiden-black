#include <string.h>

// its result is always -1, 0 or 1
int wcscmp(const wchar_t *a, const wchar_t *b)
{
    int result;

    // @hack spelling: the difference is taken in the loop test, rather than
    // testing *a == *b there and subtracting after the loop
    while ((result = *a - *b) == 0 && *b) {
        a++;
        b++;
    }

    if (result < 0) {
        result = -1;
    } else if (result > 0) {
        result = 1;
    }

    return result;
}
