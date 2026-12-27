#include <stdarg.h>
#include <stdio.h>
#include "libcmt/stdio/output.h"
#include "libcmt/stdio/stream.h"

// a null string is only counted
int sprintf(char *string, const char *format, ...)
{
    FILE stream;
    va_list arglist;
    int count;

    va_start(arglist, format);

    stream._cnt = MAXSTR;
    stream._flag = _IOWRT | _IOSTRG;
    stream._ptr = stream._base = string;

    count = _output(&stream, format, arglist);

    if (string != NULL) {
        _putc_lk('\0', &stream);
    }

    va_end(arglist);
    return count;
}
