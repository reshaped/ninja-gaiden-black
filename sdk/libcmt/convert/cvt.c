// printf and scanf conversion functions registered in _cfltcvt_tab

#include <ctype.h>
#include <string.h>
#include "libcmt/convert/fltintrn.h"
#include "libcmt/ctype/c_locale.h"
#include "libcmt/convert/cvt/text.inc"

// the room for _fltout2's digits, more than the 18 characters it needs
#define DIGITS_SIZE 21

void _forcdecpt(char *buffer)
{
    char holdchar;
    char nextchar;

    if (tolower(*buffer) != 'e') {
        do {
            buffer++;
        } while (isdigit(*buffer));
    }

    holdchar = *buffer;
    *buffer++ = *__decimal_point;

    do {
        nextchar = *buffer;
        *buffer = holdchar;
        holdchar = nextchar;
    } while (*buffer++);
}

void _cropzeros(char *buffer)
{
    char *stop;

    while (*buffer && *buffer != *__decimal_point) {
        buffer++;
    }

    if (*buffer++) {
        while (*buffer && *buffer != 'e' && *buffer != 'E') {
            buffer++;
        }

        stop = buffer--;

        while (*buffer == '0') {
            buffer--;
        }

        if (*buffer == *__decimal_point) {
            buffer--;
        }

        while ((*++buffer = *stop++) != '\0')
            ;
    }
}

int _positive(double *argument)
{
    return *argument >= 0.0;
}

void _fassign(int is_double, char *argument, char *number)
{
    // @hack spelling: the number copied out of a local, where _atodbl and
    // _atoflt could store it through argument
    _CRT_DOUBLE as_double;
    _CRT_FLOAT as_float;

    if (is_double) {
        _atodbl(&as_double, number);
        *(_CRT_DOUBLE *)argument = as_double;
    } else {
        _atoflt(&as_float, number);
        *(_CRT_FLOAT *)argument = as_float;
    }
}

// move string and its '\0' right by distance characters
static void _shift(char *string, int distance)
{
    if (distance) {
        memmove(string + distance, string, strlen(string) + 1);
    }
}

// format the digits in buffer in exponential notation. leave room for a minus
// sign if negative. normally precision + 1 digits follow a space for the
// decimal point. g_format supplies precision digits without that space. the
// exponent overwrites any extra digit from a carry
static char *_cftoe2(char *buffer, int precision, int caps, STRFLT flt,
                     char g_format)
{
    char *p;
    int exponent;

    if (g_format) {
        p = buffer + (flt->sign == '-');
        _shift(p, precision > 0);
    }

    p = buffer;
    if (flt->sign == '-') {
        *p++ = '-';
    }

    if (precision > 0) {
        *p = p[1];
        *++p = *__decimal_point;
    }

    // the exponent 0: a letter, a '+' and three digits, which are set below
    p = strcpy(p + precision + !g_format, EXPONENT_TEXT);

    if (caps) {
        *p = 'E';
    }
    p++;

    if (*flt->mantissa != '0') {
        exponent = flt->decpt - 1;
        if (exponent < 0) {
            exponent = -exponent;
            *p = '-';
        }
        p++;
        if (exponent >= 100) {
            *p += exponent / 100;
            exponent %= 100;
        }
        p++;
        if (exponent >= 10) {
            *p += exponent / 10;
            exponent %= 10;
        }
        *++p += exponent;
    }

    return buffer;
}

char *_cftoe(_CRT_DOUBLE *value, char *buffer, int precision, int caps)
{
    struct _strflt parts;
    char digits[DIGITS_SIZE];

    _fltout2(*value, &parts, digits);
    _fptostr(buffer + (parts.sign == '-') + (precision > 0), precision + 1,
             &parts);
    _cftoe2(buffer, precision, caps, &parts, 0);

    return buffer;
}

// write the f format around the digits of flt, already in buffer after room for
// the '-' of a negative number
static char *_cftof2(char *buffer, int precision, STRFLT flt, char g_format)
{
    char *p;
    int magnitude = flt->decpt - 1;

    // @hack redundant: a branch that never runs, since _cftog calls this only
    // for a magnitude below precision
    if (g_format && magnitude == precision) {
        p = buffer + (flt->sign == '-') + magnitude;
        p[0] = '0';
        p[1] = '\0';
    }

    p = buffer;
    if (flt->sign == '-') {
        *p++ = '-';
    }

    if (flt->decpt <= 0) {
        _shift(p, 1);
        *p++ = '0';
    } else {
        p += flt->decpt;
    }

    if (precision > 0) {
        _shift(p, 1);
        *p++ = *__decimal_point;

        if (flt->decpt < 0) {
            if (g_format) {
                precision = -flt->decpt;
            } else {
                precision = precision < -flt->decpt ? precision : -flt->decpt;
            }
            _shift(p, precision);
            memset(p, '0', precision);
        }
    }

    return buffer;
}

char *_cftof(_CRT_DOUBLE *value, char *buffer, int precision)
{
    struct _strflt parts;
    char digits[DIGITS_SIZE];

    _fltout2(*value, &parts, digits);
    _fptostr(buffer + (parts.sign == '-'), precision + parts.decpt, &parts);
    _cftof2(buffer, precision, &parts, 0);

    return buffer;
}

char *_cftog(_CRT_DOUBLE *value, char *buffer, int precision, int caps)
{
    struct _strflt parts;
    char digits[DIGITS_SIZE];
    int magnitude;
    char round_expansion;
    char *p;

    _fltout2(*value, &parts, digits);
    magnitude = parts.decpt - 1;
    p = buffer + (parts.sign == '-');
    _fptostr(p, precision, &parts);

    // a carry out of the first digit raises decpt and adds a digit, which the
    // format f must cut off
    round_expansion = magnitude < parts.decpt - 1;
    magnitude = parts.decpt - 1;

    if (magnitude < -4 || magnitude >= precision) {
        return _cftoe2(buffer, precision, caps, &parts, 1);
    }
    if (round_expansion) {
        while (*p++)
            ;
        p[-2] = '\0';
    }
    return _cftof2(buffer, precision, &parts, 1);
}

char *_cfltcvt(_CRT_DOUBLE *argument, char *buffer, int format, int precision,
               int caps)
{
    if (format == 'e' || format == 'E') {
        return _cftoe(argument, buffer, precision, caps);
    }
    if (format == 'f') {
        return _cftof(argument, buffer, precision);
    }
    return _cftog(argument, buffer, precision, caps);
}
