#include <ctype.h>

// the body's isspace is <ctype.h>'s macro, which C has only without _MT
int(isspace)(int c)
{
    return isspace(c);
}
