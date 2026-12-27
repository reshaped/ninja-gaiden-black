// scanf matches wide fields one byte at a time. a matching lead byte consumes
// the next byte without testing it

#include <ctype.h>
#include <excpt.h>
#include <limits.h>
#include <malloc.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "libcmt/convert/fltintrn.h"
#include "libcmt/ctype/c_locale.h"
#include "libcmt/stdio/stream.h"

// the next character of stream, counted in charcount
#define INC() (++charcount, _inc(stream))
// put chr back onto stream, unless it is EOF. INC counts an EOF, so either way
// charcount drops by 1
#define UN_INC(chr) (--charcount, _un_inc(chr, stream))
#define EAT_WHITE() _whiteout(&charcount, stream)
// '[' as type holds it, with the bit of lower case set
#define LEFT_BRACKET ('[' | ('a' - 'A'))
// the bytes of a scanset's table, a bit for each character
#define TABLESIZE ((UCHAR_MAX + 1) / CHAR_BIT)
// _fassign, called through _cfltcvt_tab
#define CALL_FASSIGN(flag, argument, number)                                   \
    ((void (*)(int, char *, char *))_cfltcvt_tab[CVT_FASSIGN])(flag, argument, \
                                                               number)

static int _inc(FILE *fileptr);

static void _un_inc(int chr, FILE *fileptr)
{
    if (EOF != chr) {
        _ungetc_lk(chr, fileptr);
    }
}

// the first character past white space, or EOF. *counter counts each read
static int _whiteout(int *counter, FILE *fileptr)
{
    int ch;

    do {
        ++*counter;
        ch = _inc(fileptr);
    } while ((isspace)(ch));

    return ch;
}

// add '0' to the value of the hex digit. the caller subtracts '0' from every
// digit, including A through F
static int _hextodec(int chr)
{
    return isdigit(chr) ? chr : (chr & ~('a' - 'A')) - 'A' + 10 + '0';
}

static int _inc(FILE *fileptr)
{
    return getc(fileptr);
}

int _input(FILE *stream, const unsigned char *format, va_list arglist)
{
    char floatstring[_CVTBUFSIZE + 1];
    char *table = NULL; // the scanset
    int malloc_flag = 0; // table is from the heap, not the stack
    unsigned long number;
    unsigned __int64 num64;
    void *pointer = NULL; // where the field is stored
    // pointer as the field began. the field has matched once the two differ
    void *start;
    const unsigned char *setptr;
    char *floatptr;
    // the character read last, or EOF
    int ch = 0;
    int charcount; // the characters read
    int type; // the conversion's character, made lower case
    int count; // the fields stored
    int digits; // the digits the field has read
    int width;
    int widthset;
    char done_flag;
    // 1, less 1 for each h, plus 1 for each l or L. an integer is stored as a
    // short at 0, else as a long. a float is stored as a float at 1, else as a
    // double
    char size;
    int integer64;
    // below 0 for a narrow field, above 0 for a wide one, and 0 until known
    signed char wide;
    // -1 for %[^, which flips each byte of table, else 0
    char reject;
    char negative;
    char suppress; // %*: the field is read and not stored
    // a conversion matched, including %n and suppressed assignments
    char match;
    // the arguments before pointer was taken
    va_list arglistsave;
    char store_wide; // the field is stored as wide characters
    unsigned char setch;
    unsigned char last;
    unsigned char prevchar;

    match = 0;
    charcount = 0;
    count = 0;

    while (*format) {
        // white space in format matches any run of it in the input, or none
        if (isspace(*format)) {
            UN_INC(EAT_WHITE());

            while ((isspace)(*++format))
                ;

            continue;
        }

        if ('%' == *format) {
            number = 0;
            prevchar = 0;
            digits = 0;
            widthset = 0;
            width = 0;
            reject = 0;
            negative = 0;
            suppress = 0;
            done_flag = 0;
            store_wide = 0;
            wide = 0;

            size = 1;
            integer64 = 0;

            while (!done_flag) {
                type = *++format;

                // @hack type: type is cast to unsigned char before isdigit,
                // though it already holds one
                if (isdigit((int)(unsigned char)type)) {
                    ++widthset;
                    width = width * 10 + (type - '0');
                } else {
                    switch (type) {
                    // sizes that do nothing. F converts no float here
                    case 'F':
                    case 'N':
                        break;

                    case 'h':
                        --size;
                        --wide;
                        break;

                    case 'I':
                        if ((format[1] == '6') && (format[2] == '4')) {
                            format += 2;
                            ++integer64;
                            num64 = 0;
                            break;
                        } else if ((format[1] == '3') && (format[2] == '2')) {
                            format += 2;
                            break;
                        } else if ((format[1] == 'd') || (format[1] == 'i') ||
                                   (format[1] == 'o') || (format[1] == 'x') ||
                                   (format[1] == 'X')) {
                            break;
                        }
                        // an I that no 64, 32, d, i, o, x or X follows is read
                        // as the conversion %i. the I of %Iu is one
                        goto sizes_end;

                    case 'L':
                        ++size;
                        break;

                    case 'l':
                        ++size;
                        // fall through

                    case 'w':
                        ++wide;
                        break;

                    case '*':
                        ++suppress;
                        break;

                    default:
                    sizes_end:
                        ++done_flag;
                        break;
                    }
                }
            }

            if (!suppress) {
                arglistsave = arglist;
                pointer = va_arg(arglist, void *);
            }

            done_flag = 0;

            // with no size, %S and %C are wide, and the rest narrow
            if (!wide) {
                if ((*format == 'S') || (*format == 'C')) {
                    ++wide;
                } else {
                    --wide;
                }
            }

            // %E, %G and %X are %e, %g and %x
            type = *format | ('a' - 'A');

            // every conversion but %c, %[ and %n skips white space first
            if ('n' != type) {
                if ('c' != type && LEFT_BRACKET != type) {
                    ch = EAT_WHITE();
                } else {
                    ch = INC();
                }
            }

            if (!widthset || width) {
                switch (type) {
                case 'c':
                    if (!widthset) {
                        ++widthset;
                        ++width;
                    }
                    if (wide > 0) {
                        store_wide++;
                    }
                    goto scanit;

                case 's':
                    if (wide > 0) {
                        store_wide++;
                    }
                    goto scanit;

                case LEFT_BRACKET:
                    if (wide > 0) {
                        store_wide++;
                    }
                    setptr = ++format;

                    if ('^' == *setptr) {
                        ++setptr;
                        --reject;
                    }

                    // one table does for every scanset. it is on the stack, or
                    // on the heap where _alloca raises an exception
                    if (table == NULL) {
                        __try {
                            table = _alloca(TABLESIZE);
                        } __except (EXCEPTION_EXECUTE_HANDLER) {
                            table = malloc(TABLESIZE);
                            if (table == NULL) {
                                goto scan_end;
                            }
                            malloc_flag = 1;
                        }
                    }

                    memset(table, 0, TABLESIZE);

                    // @hack redundant: a test that always passes here
                    if (LEFT_BRACKET == type) {
                        // a first ']' is in the set, and doesn't end it
                        if (']' == *setptr) {
                            prevchar = ']';
                            ++setptr;

                            table[']' >> 3] = 1 << (']' & 7);
                        }
                    }

                    // @bug memory: a scanset with no ']' is read past the
                    // format's '\0' to the next ']' in memory, and the format
                    // goes on from there. the test for a '\0' after this loop
                    // never passes
                    while (']' != *setptr) {
                        setch = *setptr++;

                        // a '-' that comes first, last or after a range is in
                        // the set. any other makes a range, whose ends may come
                        // in either order
                        if ('-' != setch || !prevchar || ']' == *setptr) {
                            prevchar = setch;
                            table[setch >> 3] |= 1 << (setch & 7);
                        } else {
                            setch = *setptr++;

                            if (prevchar < setch) {
                                last = setch;
                            } else {
                                last = prevchar;
                                prevchar = setch;
                            }

                            // @bug logic: setch wraps from 0xff to 0, so a
                            // range that ends at 0xff never ends
                            for (setch = prevchar; setch <= last; ++setch) {
                                table[setch >> 3] |= 1 << (setch & 7);
                            }

                            prevchar = 0;
                        }
                    }

                    if (!*setptr) {
                        goto scan_end;
                    }

                    // @hack redundant: the same test, which always passes
                    if (LEFT_BRACKET == type) {
                        format = setptr;
                    }

                scanit:
                    start = pointer;

                    // the character read ahead is the field's first
                    UN_INC(ch);

                    while (!widthset || width--) {
                        ch = INC();

                        if ((EOF != ch) &&
                            (('c' == type) ||
                             (('s' == type &&
                               (!(ch >= '\t' && ch <= '\r') && ' ' != ch))) ||
                             ((LEFT_BRACKET == type) &&
                              ((table[ch >> 3] ^ reject) & (1 << (ch & 7)))))) {
                            if (!suppress) {
                                if (store_wide) {
                                    char temp[2];
                                    wchar_t wctemp;

                                    temp[0] = ch;
                                    if (isleadbyte(ch)) {
                                        temp[1] = INC();
                                    }
                                    mbtowc(&wctemp, temp, __mb_cur_max);
                                    *(wchar_t *)pointer = wctemp;
                                    pointer = (wchar_t *)pointer + 1;
                                } else {
                                    *(char *)pointer = ch;
                                    pointer = (char *)pointer + 1;
                                }
                            } else {
                                // with assignment suppressed, advance start
                                // instead of pointer so the comparison below
                                // still detects a match
                                start = (char *)start + 1;
                            }
                        } else {
                            UN_INC(ch);
                            break;
                        }
                    }

                    if (start != pointer) {
                        if (!suppress) {
                            ++count;
                            if ('c' != type) {
                                if (store_wide) {
                                    *(wchar_t *)pointer = L'\0';
                                } else {
                                    *(char *)pointer = '\0';
                                }
                            }
                        }
                    } else {
                        goto scan_end;
                    }

                    break;

                case 'i':
                    // decimal, unless the digits start with 0, for octal, or
                    // 0x, for hexadecimal
                    type = 'd';
                    // fall through

                case 'x':
                    if ('-' == ch) {
                        ++negative;
                    }
                    if ('-' == ch || '+' == ch) {
                        if (!--width && widthset) {
                            ++done_flag;
                        } else {
                            ch = INC();
                        }
                    }

                    if ('0' == ch) {
                        // @bug logic: the character after a 0, and the one
                        // after a 0x, are read before width is tested. where
                        // the width ends there, the character is neither taken
                        // nor put back. stream loses it, and %n counts it
                        ch = INC();
                        // @hack type: both tests for x and X cast ch to char.
                        // ch needs no cast here
                        if ('x' == (char)ch || 'X' == (char)ch) {
                            ch = INC();
                            if (widthset) {
                                width -= sizeof("0x") - 1;
                                if (width < 1) {
                                    ++done_flag;
                                }
                            }
                            type = 'x';
                        } else {
                            ++digits;
                            if ('x' != type) {
                                if (widthset && !--width) {
                                    ++done_flag;
                                }
                                type = 'o';
                            } else {
                                // the 0 is the first digit, and the character
                                // after it goes back
                                UN_INC(ch);
                                ch = '0';
                            }
                        }
                    }
                    goto getnum;

                case 'p':
                    // a hexadecimal long, whatever the size but I64
                    size = 1;
                    // fall through

                case 'o':
                case 'u':
                case 'd':
                    if ('-' == ch) {
                        ++negative;
                    }
                    if ('-' == ch || '+' == ch) {
                        if (!--width && widthset) {
                            ++done_flag;
                        } else {
                            ch = INC();
                        }
                    }

                getnum:
                    if (integer64) {
                        while (!done_flag) {
                            if ('x' == type || 'p' == type) {
                                if (isxdigit(ch)) {
                                    num64 <<= 4;
                                    ch = _hextodec(ch);
                                } else {
                                    ++done_flag;
                                }
                            } else if (isdigit(ch)) {
                                if ('o' == type) {
                                    if ('8' > ch) {
                                        num64 <<= 3;
                                    } else {
                                        ++done_flag;
                                    }
                                } else {
                                    num64 *= 10;
                                }
                            } else {
                                ++done_flag;
                            }

                            if (!done_flag) {
                                ++digits;
                                num64 += ch - '0';

                                if (widthset && !--width) {
                                    ++done_flag;
                                } else {
                                    ch = INC();
                                }
                            } else {
                                UN_INC(ch);
                            }
                        }

                        if (negative) {
                            num64 = -num64;
                        }
                    } else {
                        while (!done_flag) {
                            if ('x' == type || 'p' == type) {
                                if (isxdigit(ch)) {
                                    number <<= 4;
                                    ch = _hextodec(ch);
                                } else {
                                    ++done_flag;
                                }
                            } else if (isdigit(ch)) {
                                if ('o' == type) {
                                    if ('8' > ch) {
                                        number <<= 3;
                                    } else {
                                        ++done_flag;
                                    }
                                } else {
                                    number *= 10;
                                }
                            } else {
                                ++done_flag;
                            }

                            if (!done_flag) {
                                ++digits;
                                number += ch - '0';

                                if (widthset && !--width) {
                                    ++done_flag;
                                } else {
                                    ch = INC();
                                }
                            } else {
                                UN_INC(ch);
                            }
                        }

                        if (negative) {
                            number = -number;
                        }
                    }

                    // @hack redundant: type is lowercase, so it can't equal 'F'
                    if ('F' == type) {
                        digits = 0;
                    }

                    if (digits) {
                        if (!suppress) {
                            ++count;
                        assign_num:
                            if (integer64) {
                                *(__int64 *)pointer = num64;
                            } else if (size) {
                                *(long *)pointer = number;
                            } else {
                                *(short *)pointer = number;
                            }
                        }
                    } else {
                        goto scan_end;
                    }

                    break;

                case 'n':
                    // the characters read so far, not counted as a field
                    // @bug logic: %I64n stores 0, since assign_num takes num64,
                    // which I64 set to 0
                    number = charcount;
                    if (!suppress) {
                        goto assign_num;
                    }
                    break;

                case 'e':
                case 'f':
                case 'g':
                    floatptr = floatstring;

                    if ('-' == ch) {
                        *floatptr++ = '-';
                    }
                    if ('-' == ch || '+' == ch) {
                        --width;
                        ch = INC();
                    }

                    // @bug memory: the limit reserves space for the terminator
                    // but skips both minus signs. a leading minus followed by
                    // _CVTBUFSIZE digits writes one byte past floatstring. a
                    // leading minus, _CVTBUFSIZE - 1 digits and 'e-' write two
                    // bytes past it
                    if (!widthset || width > _CVTBUFSIZE) {
                        width = _CVTBUFSIZE;
                    }

                    while (isdigit(ch) && width--) {
                        ++digits;
                        *floatptr++ = ch;
                        ch = INC();
                    }

                    // @hack type: the *__decimal_point test casts ch to char,
                    // where ch itself is enough
                    if (*__decimal_point == (char)ch && width--) {
                        ch = INC();
                        *floatptr++ = *__decimal_point;

                        while (isdigit(ch) && width--) {
                            ++digits;
                            *floatptr++ = ch;
                            ch = INC();
                        }
                    }

                    if (digits && ('e' == ch || 'E' == ch) && width--) {
                        *floatptr++ = 'e';

                        if ('-' == (ch = INC())) {
                            *floatptr++ = '-';
                            goto exponent_sign;
                        } else if ('+' == ch) {
                        exponent_sign:
                            if (!width--) {
                                ++width;
                            } else {
                                ch = INC();
                            }
                        }

                        while (isdigit(ch) && width--) {
                            ++digits;
                            *floatptr++ = ch;
                            ch = INC();
                        }
                    }

                    UN_INC(ch);

                    if (digits) {
                        if (!suppress) {
                            ++count;
                            *floatptr = '\0';
                            CALL_FASSIGN(size - 1, pointer, floatstring);
                        }
                    } else {
                        goto scan_end;
                    }

                    break;

                default:
                    // match any other character, including '%', literally. this
                    // takes no argument and doesn't count as a conversion
                    if (*format != ch) {
                        UN_INC(ch);
                        goto scan_end;
                    } else {
                        match--;
                    }

                    if (!suppress) {
                        arglist = arglistsave;
                    }
                }

                match++;
            } else {
                UN_INC(ch);
                goto scan_end;
            }

            ++format;
        } else {
            ch = INC();
            if (*format++ != ch) {
                UN_INC(ch);
                goto scan_end;
            }

            if (isleadbyte(ch)) {
                int ch2;

                ch2 = INC();
                if (*format++ != ch2) {
                    UN_INC(ch2);
                    UN_INC(ch);
                    goto scan_end;
                }

                // a lead byte and its trail byte count as one character
                --charcount;
            }
        }

        // at the input's end, only a plain %n can go on
        if ((EOF == ch) && ((*format != '%') || (format[1] != 'n'))) {
            break;
        }
    }

scan_end:
    if (malloc_flag == 1) {
        free(table);
    }

    if (EOF == ch) {
        return (count || match) ? count : EOF;
    } else {
        return count;
    }
}
