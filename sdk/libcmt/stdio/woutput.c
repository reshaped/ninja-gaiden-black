// wide character counterpart of printf's _output

#include <ctype.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "libcmt/convert/fltintrn.h"
#include "libcmt/stdio/output.h"
#include "libcmt/stdio/stream.h"

// put ch to f and count it in *pnumwritten, or make that -1 on a WEOF
static void write_wide_char(wchar_t ch, FILE *f, int *pnumwritten)
{
    if (STREAM_ONLY_COUNTS(f)) {
        ++(*pnumwritten);
        return;
    }

    if (_putwc_lk(ch, f) == WEOF) {
        *pnumwritten = -1;
    } else {
        // @bug logic: a put that succeeds after one that failed adds 1 to the
        // -1, and hides the failure. a full string stream fails every later
        // put. a U+FFFF is taken for a failure, though it is written and the
        // next put succeeds: swprintf's %-3c of 0xffff writes 3 characters and
        // returns 1
        ++(*pnumwritten);
    }
}

static void write_multi_wide_char(wchar_t ch, int num, FILE *f,
                                  int *pnumwritten)
{
    while (num-- > 0) {
        write_wide_char(ch, f, pnumwritten);
        if (*pnumwritten == -1) {
            break;
        }
    }
}

static void write_wide_string(wchar_t *string, int len, FILE *f,
                              int *pnumwritten)
{
    if (STREAM_ONLY_COUNTS(f)) {
        (*pnumwritten) += len;
        return;
    }

    while (len-- > 0) {
        write_wide_char(*string++, f, pnumwritten);
        if (*pnumwritten == -1) {
            break;
        }
    }
}

int _woutput(FILE *stream, const wchar_t *format, va_list argptr)
{
    // offset from '9' + 1 to 'a', or to 'A' for %X and %p
    int hexadd;
    wchar_t ch;
    int flags;
    STATE state;
    CHARTYPE chclass;
    int radix;
    // the characters written, or -1 after a put that failed
    int charsout;
    int fldwidth;
    // -1 where the format gives none
    int precision;
    // the sign, or the 0x of %#x, written before any zeros of padding
    wchar_t prefix[2];
    int prefixlen;
    int capexp; // %E or %G, whose exponent's letter is a capital
    // for %n, and for a %c that can't be converted
    int no_output;
    union {
        char *sz;
        wchar_t *wz;
    } text;
    int textlen;
    // wide for a character, narrow for a number
    union {
        wchar_t wz[BUFFERSIZE];
        char sz[BUFFERSIZE];
    } buffer;
    wchar_t wchar;
    int textiswide; // text is wz
    // the text of a float whose precision buffer can't hold, or null
    char *heapbuf;

    textlen = 0;
    charsout = 0;
    state = ST_NORMAL;
    heapbuf = NULL;

    while ((ch = *format++) != L'\0' && charsout >= 0) {
        chclass = FIND_CHAR_CLASS(__lookuptable, ch);
        state = FIND_NEXT_STATE(__lookuptable, chclass, state);

        switch (state) {

        case ST_NORMAL:
        NORMAL_STATE:
            // @hack redundant: a store that ST_PERCENT overwrites unread
            textiswide = 1;
            write_wide_char(ch, stream, &charsout);
            break;

        case ST_PERCENT:
            capexp = 0;
            no_output = 0;
            fldwidth = 0;
            prefixlen = 0;
            flags = 0;
            precision = -1;
            textiswide = 0;
            break;

        case ST_FLAG:
            switch (ch) {
            case '-':
                flags |= FL_LEFT;
                break;
            case '+':
                flags |= FL_SIGN;
                break;
            case ' ':
                flags |= FL_SIGNSP;
                break;
            case '#':
                flags |= FL_ALTERNATE;
                break;
            case '0':
                flags |= FL_LEADZERO;
                break;
            }
            break;

        case ST_WIDTH:
            if (ch == '*') {
                fldwidth = va_arg(argptr, int);
                if (fldwidth < 0) {
                    flags |= FL_LEFT;
                    fldwidth = -fldwidth;
                }
            } else {
                fldwidth = fldwidth * 10 + (ch - '0');
            }
            break;

        case ST_DOT:
            precision = 0;
            break;

        case ST_PRECIS:
            if (ch == '*') {
                precision = va_arg(argptr, int);
                if (precision < 0) {
                    precision = -1;
                }
            } else {
                precision = precision * 10 + (ch - '0');
            }
            break;

        case ST_SIZE:
            switch (ch) {
            case 'l':
                flags |= FL_LONG;
                break;
            case 'I':
                if (*format == '6' && format[1] == '4') {
                    format += 2;
                    flags |= FL_I64;
                } else if (*format == '3' && format[1] == '2') {
                    format += 2;
                    flags &= ~FL_I64;
                } else if (!(*format == 'd' || *format == 'i' ||
                             *format == 'o' || *format == 'u' ||
                             *format == 'x' || *format == 'X')) {
                    // an I that no size or integer type follows is text
                    state = ST_NORMAL;
                    goto NORMAL_STATE;
                }
                break;
            case 'h':
                flags |= FL_SHORT;
                break;
            case 'w':
                flags |= FL_WIDECHAR;
                break;
            }
            break;

        case ST_TYPE:
            // @bug memory: __lookuptable gives 'B' the class CH_TYPE, but no
            // case here takes it. a %B writes up to textlen characters from the
            // bytes the last conversion left at text.sz. if that conversion
            // took heapbuf, those bytes are in freed memory. no format in the
            // game holds %B
            switch (ch) {

            case 'C':
                if (!(flags & (FL_SHORT | FL_LONG | FL_WIDECHAR))) {
                    flags |= FL_SHORT;
                }
                // fall through

            case 'c': {
                textiswide = 1;
                wchar = va_arg(argptr, int);
                if (flags & FL_SHORT) {
                    char tempchar[2];

                    tempchar[0] = (char)wchar;
                    tempchar[1] = '\0';
                    if (mbtowc(buffer.wz, tempchar, MB_CUR_MAX) < 0) {
                        no_output = 1;
                    }
                } else {
                    buffer.wz[0] = wchar;
                }
                text.wz = buffer.wz;
                textlen = 1;
            } break;

            case 'Z': {
                struct _count_string *pstr;

                pstr = va_arg(argptr, struct _count_string *);
                if (pstr == NULL || pstr->Buffer == NULL) {
                    text.sz = (char *)__nullstring;
                    textlen = strlen(text.sz);
                } else {
                    if (flags & FL_WIDECHAR) {
                        text.wz = (wchar_t *)pstr->Buffer;
                        textlen = pstr->Length / (int)sizeof(wchar_t);
                        textiswide = 1;
                    } else {
                        // @hack redundant: the 0 that ST_PERCENT has stored
                        textiswide = 0;
                        text.sz = pstr->Buffer;
                        textlen = pstr->Length;
                    }
                }
            } break;

            case 'S':
                if (!(flags & (FL_SHORT | FL_LONG | FL_WIDECHAR))) {
                    flags |= FL_SHORT;
                }
                // fall through

            case 's': {
                int limit;
                char *next;

                limit = (precision == -1) ? INT_MAX : precision;
                text.sz = va_arg(argptr, char *);

                if (flags & FL_SHORT) {
                    if (text.sz == NULL) {
                        text.sz = (char *)__nullstring;
                    }
                    next = text.sz;
                    for (textlen = 0; textlen < limit && *next; textlen++) {
                        // @bug memory: a string that ends in a lead byte has
                        // its '\0' taken for the trail byte, and is counted on
                        // past it. the game's table of character types marks no
                        // lead byte
                        if (isleadbyte(*next)) {
                            ++next;
                        }
                        ++next;
                    }
                } else {
                    wchar_t *pwch;

                    if (text.wz == NULL) {
                        text.wz = (wchar_t *)__wnullstring;
                    }
                    textiswide = 1;
                    pwch = text.wz;
                    while (limit-- && *pwch) {
                        ++pwch;
                    }
                    textlen = pwch - text.wz;
                }
            } break;

            case 'n': {
                void *target;

                target = va_arg(argptr, void *);
                if (flags & FL_SHORT) {
                    *(short *)target = charsout;
                } else {
                    *(int *)target = charsout;
                }
                no_output = 1;
            } break;

            case 'E':
            case 'G':
                capexp = 1;
                ch += 'a' - 'A';
                // fall through

            case 'e':
            case 'f':
            case 'g': {
                _CRT_DOUBLE argument;

                flags |= FL_SIGNED;
                text.sz = buffer.sz;

                if (precision < 0) {
                    precision = DEFAULT_PRECISION;
                } else if (precision == 0 && ch == 'g') {
                    precision = 1;
                } else if (precision > MAXPRECISION) {
                    precision = MAXPRECISION;
                }

                // if malloc fails, the precision is cut to fit buffer
                if (precision > BUFFERSIZE - _CVTBUFSIZE) {
                    heapbuf = malloc(_CVTBUFSIZE + precision);
                    if (heapbuf != NULL) {
                        text.sz = heapbuf;
                    } else {
                        precision = BUFFERSIZE - _CVTBUFSIZE;
                    }
                }

                argument = va_arg(argptr, _CRT_DOUBLE);

                // @hack type: CALL_CFLTCVT gets (char)ch rather than ch
                CALL_CFLTCVT(&argument, text.sz, (char)ch, precision, capexp);

                if ((flags & FL_ALTERNATE) && precision == 0) {
                    CALL_FORCDECPT(text.sz);
                }

                if (ch == 'g' && !(flags & FL_ALTERNATE)) {
                    CALL_CROPZEROS(text.sz);
                }

                if (*text.sz == '-') {
                    flags |= FL_NEGATIVE;
                    ++text.sz;
                }

                textlen = strlen(text.sz);
            } break;

            case 'd':
            case 'i':
                flags |= FL_SIGNED;
                // fall through

            case 'u':
                radix = 10;
                goto COMMON_INT;

            case 'p':
                // every hexadecimal digit of the pointer
                precision = 2 * sizeof(void *);
                // fall through

            case 'X':
                hexadd = 'A' - '9' - 1;
                goto COMMON_HEX;

            case 'x':
                hexadd = 'a' - '9' - 1;

            COMMON_HEX:
                radix = 16;
                if (flags & FL_ALTERNATE) {
                    // 'x', or 'X' where hexadd makes capitals
                    prefix[0] = '0';
                    prefix[1] = 'x' - 'a' + '9' + 1 + hexadd;
                    prefixlen = 2;
                }
                goto COMMON_INT;

            case 'o':
                radix = 8;
                if (flags & FL_ALTERNATE) {
                    flags |= FL_FORCEOCTAL;
                }

            COMMON_INT: {
                unsigned __int64 number;
                int digit;
                __int64 argument;

                if (flags & FL_I64) {
                    argument = va_arg(argptr, __int64);
                } else if (flags & FL_SHORT) {
                    if (flags & FL_SIGNED) {
                        argument = (short)va_arg(argptr, int);
                    } else {
                        argument = (unsigned short)va_arg(argptr, int);
                    }
                } else {
                    if (flags & FL_SIGNED) {
                        argument = va_arg(argptr, int);
                    } else {
                        argument = va_arg(argptr, unsigned int);
                    }
                }

                if ((flags & FL_SIGNED) && argument < 0) {
                    number = -argument;
                    flags |= FL_NEGATIVE;
                } else {
                    number = argument;
                }

                // @hack redundant: the value already fits in 32 bits
                if ((flags & FL_I64) == 0) {
                    number &= 0xffffffff;
                }

                if (precision < 0) {
                    precision = 1;
                } else {
                    flags &= ~FL_LEADZERO;
                    if (precision > MAXPRECISION) {
                        precision = MAXPRECISION;
                    }
                }

                if (number == 0) {
                    prefixlen = 0;
                }

                // the digits go backward from the end of sz
                text.sz = &buffer.sz[BUFFERSIZE - 1];

                while (precision-- > 0 || number != 0) {
                    digit = (int)(number % radix) + '0';
                    number /= radix;

                    if (digit > '9') {
                        digit += hexadd;
                    }
                    *text.sz-- = digit;
                }

                textlen = &buffer.sz[BUFFERSIZE - 1] - text.sz;
                ++text.sz;

                if (flags & FL_FORCEOCTAL) {
                    if (*text.sz != '0' || textlen == 0) {
                        *--text.sz = '0';
                        ++textlen;
                    }
                }
            } break;
            }
            if (!no_output) {
                int padding;

                if (flags & FL_SIGNED) {
                    if (flags & FL_NEGATIVE) {
                        prefix[0] = '-';
                        prefixlen = 1;
                    } else if (flags & FL_SIGN) {
                        prefix[0] = '+';
                        prefixlen = 1;
                    } else if (flags & FL_SIGNSP) {
                        prefix[0] = ' ';
                        prefixlen = 1;
                    }
                }

                padding = fldwidth - textlen - prefixlen;

                if (!(flags & (FL_LEFT | FL_LEADZERO))) {
                    write_multi_wide_char(' ', padding, stream, &charsout);
                }

                write_wide_string(prefix, prefixlen, stream, &charsout);

                if ((flags & FL_LEADZERO) && !(flags & FL_LEFT)) {
                    write_multi_wide_char('0', padding, stream, &charsout);
                }

                // narrow text goes through mbtowc, up to a '\0' or the first
                // character it can't convert
                if (!textiswide && textlen > 0) {
                    char *next;
                    int bytes, left;

                    next = text.sz;
                    left = textlen;
                    while (left-- > 0) {
                        bytes = mbtowc(&wchar, next, MB_CUR_MAX);
                        if (bytes <= 0) {
                            break;
                        }
                        write_wide_char(wchar, stream, &charsout);
                        next += bytes;
                    }
                } else {
                    write_wide_string(text.wz, textlen, stream, &charsout);
                }

                if (flags & FL_LEFT) {
                    write_multi_wide_char(' ', padding, stream, &charsout);
                }
            }

            if (heapbuf != NULL) {
                free(heapbuf);
                heapbuf = NULL;
            }
            break;
        }
    }

    return charsout;
}
