#include <stdarg.h>
#include <stdio.h>
#include <wchar.h>
#include "libcmt/stdio/output.h"
#include "libcmt/stdio/stream.h"

// if the output fills string exactly, omit the terminator. longer output also
// returns -1. a null string requests only the length and requires count 0
// because the terminator writes are unconditional
int _snwprintf(wchar_t *string, size_t count, const wchar_t *format, ...)
{
    FILE stream;
    va_list arglist;
    int written;

    va_start(arglist, format);

    stream._flag = _IOWRT | _IOSTRG;
    stream._ptr = stream._base = (char *)string;
    stream._cnt = count * sizeof(wchar_t);

    written = _woutput(&stream, format, arglist);

    // the stream takes bytes, and a wide terminator is two
    _putc_lk('\0', &stream);
    _putc_lk('\0', &stream);

    va_end(arglist);
    return written;
}
