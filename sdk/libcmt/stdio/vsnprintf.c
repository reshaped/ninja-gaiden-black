#include <stdarg.h>
#include <stdio.h>
#include "libcmt/stdio/output.h"
#include "libcmt/stdio/stream.h"

int _vsnprintf(char *string, size_t count, const char *format, va_list ap)
{
    FILE stream;
    int written;

    stream._flag = _IOWRT | _IOSTRG;
    stream._ptr = stream._base = string;
    stream._cnt = count;

    written = _output(&stream, format, ap);

    if (string != NULL) {
        _putc_lk('\0', &stream);
    }

    return written;
}
