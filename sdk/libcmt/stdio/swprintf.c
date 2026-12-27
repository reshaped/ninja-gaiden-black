#include <stdarg.h>
#include <stdio.h>
#include <wchar.h>
#include "libcmt/stdio/output.h"
#include "libcmt/stdio/stream.h"

// string must not be null, even to count: the terminator is written to it
int swprintf(wchar_t *string, const wchar_t *format, ...)
{
    FILE stream;
    va_list arglist;
    int count;

    va_start(arglist, format);

    stream._flag = _IOWRT | _IOSTRG;
    stream._ptr = stream._base = (char *)string;
    stream._cnt = MAXSTR;

    count = _woutput(&stream, format, arglist);

    // the stream takes bytes, and a wide terminator is two
    _putc_lk('\0', &stream);
    _putc_lk('\0', &stream);

    va_end(arglist);
    return count;
}
