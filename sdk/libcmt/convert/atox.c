#include <mbstring.h>
#include <stdlib.h>

#define DIGIT_VALUE(c) ((c) >= '0' && (c) <= '9' ? (c) - '0' : -1)

long atol(const char *nptr)
{
    int c;
    long total;
    int sign;

    while (_ismbcspace((unsigned char)*nptr)) {
        ++nptr;
    }

    c = (unsigned char)*nptr++;
    sign = c;
    if (c == '-' || c == '+') {
        c = (unsigned char)*nptr++;
    }

    total = 0;

    while ((c = DIGIT_VALUE(c)) != -1) {
        total = 10 * total + c;
        c = (unsigned char)*nptr++;
    }

    if (sign == '-') {
        return -total;
    }
    return total;
}

int atoi(const char *nptr)
{
    return atol(nptr);
}

__int64 _atoi64(const char *nptr)
{
    int c;
    __int64 total;
    int sign;

    while (_ismbcspace((unsigned char)*nptr)) {
        ++nptr;
    }

    c = (unsigned char)*nptr++;
    sign = c;
    if (c == '-' || c == '+') {
        c = (unsigned char)*nptr++;
    }

    total = 0;

    while ((c = DIGIT_VALUE(c)) != -1) {
        total = 10 * total + c;
        c = (unsigned char)*nptr++;
    }

    if (sign == '-') {
        return -total;
    }
    return total;
}
