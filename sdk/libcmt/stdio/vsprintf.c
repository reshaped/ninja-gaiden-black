#include <stdarg.h>
#include <stdio.h>
#include "libcmt/stdio/output.h"
#include "libcmt/stdio/stream.h"

int vsprintf(char *string, const char *format, va_list ap)
{
    FILE stream;
    int count;

    stream._cnt = MAXSTR;
    stream._flag = _IOWRT | _IOSTRG;
    stream._ptr = stream._base = string;

    count = _output(&stream, format, ap);

    if (string != NULL) {
        _putc_lk('\0', &stream);
    }

    return count;
}
