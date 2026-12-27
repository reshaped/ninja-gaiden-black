#include <string.h>
#include "libcmt/convert/fltintrn.h"

void _fptostr(char *buf, int digits, STRFLT pflt)
{
    char *p = buf;
    char *mantissa = pflt->mantissa;

    // room for a carry out of the first digit
    *p++ = '0';

    while (digits > 0) {
        *p++ = *mantissa ? *mantissa++ : '0';
        digits--;
    }
    *p = '\0';

    // @bug logic: I10_OUTPUT's text for an infinity or a NaN comes here as
    // digits. a letter just past the cut is above '5', so the last character
    // kept is raised by one
    if (digits >= 0 && *mantissa >= '5') {
        while (*--p == '9') {
            *p = '0';
        }
        *p += 1;
    }

    if (*buf == '1') {
        pflt->decpt++;
    } else {
        memmove(buf, buf + 1, strlen(buf + 1) + 1);
    }
}
