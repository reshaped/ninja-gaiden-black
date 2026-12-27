#include <ctype.h>
#include <limits.h>
#include <mbstring.h>

int _ismbcspace(unsigned int c)
{
    if (c > UCHAR_MAX) {
        return 0;
    }

    return isspace(c);
}
