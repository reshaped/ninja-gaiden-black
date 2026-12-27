#include <errno.h>
#include <limits.h>
#include <wchar.h>
#include "libcmt/convert/fltintrn.h"
#include "libcmt/internal.h"

// what wcstoxl is asked for, and what it notes
#define FL_UNSIGNED 1 // the result is an unsigned long, not a long
#define FL_NEG 2
#define FL_OVERFLOW 4 // the number passed ULONG_MAX
#define FL_READDIGIT 8

// return the number that nptr opens with, as wcstoul where flags holds
// FL_UNSIGNED and else as wcstol. its digits are _wchartodigit's and the ASCII
// letters. an ibase that isn't 0 or from 2 to 36 gives 0, with *endptr at
// nptr
static unsigned long wcstoxl(const wchar_t *nptr, const wchar_t **endptr,
                             int ibase, int flags)
{
    const wchar_t *p;
    wchar_t c;
    unsigned long number;
    unsigned int digval;
    unsigned long maxval;

    p = nptr;
    number = 0;

    c = *p++;
    while (iswspace(c)) {
        c = *p++;
    }

    if (c == '-') {
        flags |= FL_NEG;
        c = *p++;
    } else if (c == '+') {
        c = *p++;
    }

    if (ibase < 0 || ibase == 1 || ibase > 36) {
        if (endptr) {
            *endptr = nptr;
        }
        return 0;
    }
    if (ibase == 0) {
        if (_wchartodigit(c) != 0) {
            ibase = 10;
        } else if (*p == 'x' || *p == 'X') {
            ibase = 16;
        } else {
            ibase = 8;
        }
    }

    // @bug logic: a 0x with no digit after it reads as no number, not as the 0
    // alone. *endptr is then nptr, not the x
    if (ibase == 16 && _wchartodigit(c) == 0 && (*p == 'x' || *p == 'X')) {
        ++p;
        c = *p++;
    }

    maxval = ULONG_MAX / ibase;

    for (;;) {
        digval = _wchartodigit(c);
        if (digval == -1) {
            if (('A' <= c && c <= 'Z') || ('a' <= c && c <= 'z')) {
                digval =
                    (c >= 'a' && c <= 'z' ? c - ('a' - 'A') : c) - 'A' + 10;
            } else {
                break;
            }
        }
        if (digval >= (unsigned int)ibase) {
            break;
        }

        flags |= FL_READDIGIT;

        if (number < maxval ||
            (number == maxval && digval <= ULONG_MAX % ibase)) {
            number = number * ibase + digval;
        } else {
            flags |= FL_OVERFLOW;
        }

        c = *p++;
    }

    --p;

    if (!(flags & FL_READDIGIT)) {
        if (endptr) {
            p = nptr;
        }
        number = 0;
    } else if ((flags & FL_OVERFLOW) ||
               (!(flags & FL_UNSIGNED) &&
                (((flags & FL_NEG) && number > (unsigned long)LONG_MAX + 1) ||
                 (!(flags & FL_NEG) && number > LONG_MAX)))) {
        errno = ERANGE;
        if (flags & FL_UNSIGNED) {
            number = ULONG_MAX;
        } else if (flags & FL_NEG) {
            number = (unsigned long)LONG_MAX + 1;
        } else {
            number = LONG_MAX;
        }
    }

    if (endptr) {
        *endptr = p;
    }

    if (flags & FL_NEG) {
        number = -number;
    }

    return number;
}

long wcstol(const wchar_t *nptr, wchar_t **endptr, int ibase)
{
    return wcstoxl(nptr, (const wchar_t **)endptr, ibase, 0);
}
