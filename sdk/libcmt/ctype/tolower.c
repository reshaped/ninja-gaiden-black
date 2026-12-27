#include <ctype.h>

int tolower(int c)
{
    return isupper(c) ? _tolower(c) : c;
}
