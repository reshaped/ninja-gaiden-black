#include <stdio.h>
#include <stdlib.h>
#include "libcmt/stdio/stream.h"

void _freebuf(FILE *stream)
{
    if (STREAM_IS_OPEN(stream) && (stream->_flag & _IOMYBUF)) {
        free(stream->_base);
        stream->_flag &= ~(_IOMYBUF | _IOSETVBUF);
        stream->_base = stream->_ptr = NULL;
        stream->_cnt = 0;
    }
}
