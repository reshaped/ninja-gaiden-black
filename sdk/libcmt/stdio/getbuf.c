#include <stdio.h>
#include <stdlib.h>
#include "libcmt/stdio/stream.h"

// the bytes of _charbuf that an unbuffered stream has for its buffer
#define UNBUFFERED_SIZE 2

void _getbuf(FILE *str)
{
    _cflush++;

    str->_base = malloc(_INTERNAL_BUFSIZ);
    if (str->_base != NULL) {
        str->_flag |= _IOMYBUF;
        str->_bufsiz = _INTERNAL_BUFSIZ;
    } else {
        str->_flag |= _IONBF;
        str->_base = (char *)&str->_charbuf;
        str->_bufsiz = UNBUFFERED_SIZE;
    }

    str->_ptr = str->_base;
    str->_cnt = 0;
}
