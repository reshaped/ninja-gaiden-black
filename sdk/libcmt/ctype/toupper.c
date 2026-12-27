#include <ctype.h>

int toupper(int c)
{
    return islower(c) ? _toupper(c) : c;
}
