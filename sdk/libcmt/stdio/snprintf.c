#include <stdarg.h>
#include <stdio.h>
#include "libcmt/stdio/output.h"
#include "libcmt/stdio/stream.h"

// if the output fills string exactly, omit the terminator. longer output also
// returns -1. a null string requests only the length, regardless of count
int _snprintf(char *string, size_t count, const char *format, ...)
{
    FILE stream;
    va_list arglist;
    int written;

    va_start(arglist, format);

    stream._flag = _IOWRT | _IOSTRG;
    stream._ptr = stream._base = string;
    stream._cnt = count;

    written = _output(&stream, format, arglist);

    if (string != NULL) {
        _putc_lk('\0', &stream);
    }

    va_end(arglist);
    return written;
}
