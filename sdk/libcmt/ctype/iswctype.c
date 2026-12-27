#include <ctype.h>
#include <limits.h>

int iswctype(wint_t c, wctype_t mask)
{
    wctype_t classes;

    // @hack redundant: the WEOF arm sets classes to 0, as the last else
    // already does
    if (c == WEOF) {
        classes = 0;
    } else if (c < UCHAR_MAX + 1) {
        classes = _pwctype[c];
    } else {
        classes = 0;
    }

    return classes & mask;
}
