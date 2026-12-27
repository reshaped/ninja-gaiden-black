#include <ctype.h>
#include "libcmt/convert/fltintrn.h"
#include "libcmt/ctype/c_locale.h"

// the significant digits kept, whose value stays below 2 to the 80. one more is
// stored, which only shows that digits were dropped
#define KEPT_DIGITS 24

// the largest power of ten the digits are multiplied by. past it, up or down, a
// long double is an infinity or 0 whatever the digits
#define MAX_POWER 5200

// how far the number is read
enum {
    S_START, // before the number
    S_LEADING_ZERO, // after the 0s that open the number
    S_SIGN, // after the number's sign
    S_DIGITS, // at the first digit that isn't a 0, before any point
    S_FRACTION, // after the point, with a digit on one side of it
    S_POINT, // after a point that opens the number
    S_E, // after the letter that opens the exponent
    S_EXP_SIGN, // after the exponent's sign
    S_EXP_ZERO, // after a 0 that opens the exponent
    S_EXP_DIGITS, // at the exponent's first digit that isn't a 0
    S_END, // past the number
    S_IMPLICIT_E // at a sign after the digits, which may open the exponent
};

unsigned int __strgtold12(_LDBL12 *pld12, const char **p_end_ptr,
                          const char *str, int mult12, int scale, int decpt,
                          int implicit_E)
{
    char mantissa[KEPT_DIGITS + 1];
    char *manp = mantissa;
    _LDBL12 value;
    unsigned short sign = 0;
    int expsign = 1;
    unsigned int manlen = 0;
    int found_digit = 0;
    int found_decpoint = 0;
    int found_exponent = 0;
    int exp = 0;
    // the power of ten of the last digit in mantissa
    int manexp = 0;
    unsigned int result = 0;
    const char *p = str;
    const char *savedp = p;
    int state = S_START;
    char c;
    // @hack spelling: these four zeroed in each arm that gives 0, where they
    // could start at 0
    unsigned short extra;
    unsigned long man_low;
    unsigned long man_high;
    unsigned short sign_exponent;
    int overflow = 0;
    int underflow = 0;

    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') {
        p++;
    }

    do {
        c = *p++;
        switch (state) {
        case S_START:
            if (c >= '1' && c <= '9') {
                state = S_DIGITS;
                p--;
            } else if (c == *__decimal_point) {
                state = S_POINT;
            } else {
                switch (c) {
                case '+':
                    state = S_SIGN;
                    sign = 0;
                    break;
                case '-':
                    state = S_SIGN;
                    sign = LD_SIGN;
                    break;
                case '0':
                    state = S_LEADING_ZERO;
                    break;
                default:
                    state = S_END;
                    p--;
                }
            }
            break;

        case S_LEADING_ZERO:
            found_digit = 1;
            if (c >= '1' && c <= '9') {
                state = S_DIGITS;
                p--;
            } else if (c == *__decimal_point) {
                state = S_FRACTION;
            } else {
                switch (c) {
                case '+':
                case '-':
                    p--;
                    state = S_IMPLICIT_E;
                    break;
                case '0':
                    state = S_LEADING_ZERO;
                    break;
                case 'D':
                case 'E':
                case 'd':
                case 'e':
                    state = S_E;
                    break;
                default:
                    state = S_END;
                    p--;
                }
            }
            break;

        case S_SIGN:
            if (c >= '1' && c <= '9') {
                state = S_DIGITS;
                p--;
            } else if (c == *__decimal_point) {
                state = S_POINT;
            } else if (c == '0') {
                state = S_LEADING_ZERO;
            } else {
                state = S_END;
                p = savedp;
            }
            break;

        case S_DIGITS:
            found_digit = 1;
            while (isdigit((unsigned char)c)) {
                if (manlen < KEPT_DIGITS + 1) {
                    manlen++;
                    *manp++ = c - '0';
                } else {
                    manexp++;
                }
                c = *p++;
            }
            if (c == *__decimal_point) {
                state = S_FRACTION;
            } else {
                switch (c) {
                case '+':
                case '-':
                    p--;
                    state = S_IMPLICIT_E;
                    break;
                case 'D':
                case 'E':
                case 'd':
                case 'e':
                    state = S_E;
                    break;
                default:
                    state = S_END;
                    p--;
                }
            }
            break;

        case S_FRACTION:
            found_digit = 1;
            found_decpoint = 1;
            if (manlen == 0) {
                while (c == '0') {
                    manexp--;
                    c = *p++;
                }
            }
            while (isdigit((unsigned char)c)) {
                if (manlen < KEPT_DIGITS + 1) {
                    manlen++;
                    *manp++ = c - '0';
                    manexp--;
                }
                c = *p++;
            }
            switch (c) {
            case '+':
            case '-':
                p--;
                state = S_IMPLICIT_E;
                break;
            case 'D':
            case 'E':
            case 'd':
            case 'e':
                state = S_E;
                break;
            default:
                state = S_END;
                p--;
            }
            break;

        case S_POINT:
            found_decpoint = 1;
            if (isdigit((unsigned char)c)) {
                state = S_FRACTION;
                p--;
            } else {
                state = S_END;
                p = savedp;
            }
            break;

        case S_E:
            // the letter, where the number ends if no exponent follows it
            savedp = p - 2;
            if (c >= '1' && c <= '9') {
                state = S_EXP_DIGITS;
                p--;
            } else {
                switch (c) {
                case '+':
                    state = S_EXP_SIGN;
                    break;
                case '-':
                    state = S_EXP_SIGN;
                    expsign = -1;
                    break;
                case '0':
                    state = S_EXP_ZERO;
                    break;
                default:
                    state = S_END;
                    p = savedp;
                }
            }
            break;

        case S_EXP_ZERO:
            found_exponent = 1;
            while (c == '0') {
                c = *p++;
            }
            if (c >= '1' && c <= '9') {
                state = S_EXP_DIGITS;
                p--;
            } else {
                state = S_END;
                p--;
            }
            break;

        case S_EXP_SIGN:
            if (c >= '1' && c <= '9') {
                state = S_EXP_DIGITS;
                p--;
            } else if (c == '0') {
                state = S_EXP_ZERO;
            } else {
                state = S_END;
                p = savedp;
            }
            break;

        case S_EXP_DIGITS:
            found_exponent = 1;
            {
                int written = 0;

                // @bug arithmetic: capping the exponent at MAX_POWER + 1 before
                // adding manexp loses values that the adjustment could bring
                // back into range. a 1 followed by 5300 zeros and e-5300 parses
                // as 1e99
                while (isdigit((unsigned char)c)) {
                    written = written * 10 + (c - '0');
                    if (written > MAX_POWER) {
                        written = MAX_POWER + 1;
                        break;
                    }
                    c = *p++;
                }
                exp = written;
            }
            while (isdigit((unsigned char)c)) {
                c = *p++;
            }
            state = S_END;
            p--;
            break;

        case S_IMPLICIT_E:
            if (implicit_E) {
                savedp = p - 1;
                switch (c) {
                case '+':
                    state = S_EXP_SIGN;
                    break;
                case '-':
                    state = S_EXP_SIGN;
                    expsign = -1;
                    break;
                default:
                    state = S_END;
                    p = savedp;
                }
            } else {
                state = S_END;
                p--;
            }
            break;
        }
    } while (state != S_END);

    *p_end_ptr = p;

    if (found_digit) {
        if (manlen > KEPT_DIGITS) {
            // @bug arithmetic: the rounding tests the last digit kept, not the
            // one after it, which is stored for this. the number is off by up
            // to 1 in its 24th digit, which is below a long double's last
            // bit
            if (mantissa[KEPT_DIGITS - 1] >= 5) {
                mantissa[KEPT_DIGITS - 1]++;
            }
            manlen = KEPT_DIGITS;
            manp--;
            manexp++;
        }
        if (manlen > 0) {
            while (*--manp == 0) {
                manlen--;
                manexp++;
            }
            __mtold12(mantissa, manlen, &value);

            if (expsign < 0) {
                exp = -exp;
            }
            exp += manexp;
            if (!found_exponent) {
                exp += scale;
            }
            if (!found_decpoint) {
                exp -= decpt;
            }
            if (exp > MAX_POWER) {
                overflow = 1;
            } else if (exp < -MAX_POWER) {
                underflow = 1;
            } else {
                __multtenpow12(&value, exp, mult12);
                extra = LD12_EXTRA(&value);
                man_low = LD12_MANTISSA_LOW(&value);
                man_high = LD12_MANTISSA_HIGH(&value);
                sign_exponent = LD12_SIGN_EXPONENT(&value);
            }
        } else {
            extra = 0;
            sign_exponent = 0;
            man_high = 0;
            man_low = 0;
        }
    }

    // @hack spelling: overflow and underflow acted on here, where the arms that
    // find them could set the result
    if (!found_digit) {
        extra = 0;
        sign_exponent = 0;
        man_high = 0;
        man_low = 0;
        result = SLD_NODIGITS;
    } else if (overflow) {
        sign_exponent = LD_MAXEXP;
        man_high = LD_LEADING_BIT;
        man_low = 0;
        extra = 0;
        result = SLD_OVERFLOW;
    } else if (underflow) {
        extra = 0;
        sign_exponent = 0;
        man_high = 0;
        man_low = 0;
        result = SLD_UNDERFLOW;
    }

    LD12_MANTISSA_HIGH(pld12) = man_high;
    LD12_MANTISSA_LOW(pld12) = man_low;
    LD12_SIGN_EXPONENT(pld12) = sign_exponent | sign;
    LD12_EXTRA(pld12) = extra;
    return result;
}
