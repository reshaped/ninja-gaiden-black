#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include "libcmt/internal.h"
#include "libcmt/lowio/ioinfo.h"
#include "libcmt/stdio/stream.h"

wint_t _putwc_lk(wint_t ch, FILE *str)
{
    if (!(str->_flag & _IOSTRG) &&
        (_pioinfo_safe(str->_file)->osfile & FTEXT)) {
        int size;
        char mbc[MB_LEN_MAX];
        int i;

        size = wctomb(mbc, ch);
        if (size == -1) {
            errno = EILSEQ;
            return WEOF;
        }

        for (i = 0; i < size; i++) {
            if (_putc_lk(mbc[i], str) == EOF) {
                return WEOF;
            }
        }

        return ch;
    }

    str->_cnt -= sizeof(wchar_t);
    if (str->_cnt >= 0) {
        *(wchar_t *)str->_ptr = ch;
        str->_ptr += sizeof(wchar_t);
        return ch;
    }

    return _flswbuf(ch, str);
}
