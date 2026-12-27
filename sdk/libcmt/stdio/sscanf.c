#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "libcmt/stdio/stream.h"

int sscanf(const char *string, const char *format, ...)
{
    va_list arglist;
    FILE stream;

    va_start(arglist, format);

    // _IOMYBUF would have _freebuf free string, but nothing closes stream
    stream._flag = _IOREAD | _IOSTRG | _IOMYBUF;
    stream._ptr = stream._base = (char *)string;
    stream._cnt = strlen(string);

    return _input(&stream, (const unsigned char *)format, arglist);
}
