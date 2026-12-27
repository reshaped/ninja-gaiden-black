#include <io.h>
#include <stdio.h>
#include "libcmt/lowio/ioinfo.h"
#include "libcmt/stdio/stream.h"

int _flswbuf(int ch, FILE *str)
{
    int count;
    int written;
    int fh = str->_file;

    if (!(str->_flag & (_IOWRT | _IORW)) || (str->_flag & _IOSTRG)) {
        str->_flag |= _IOERR;
        return WEOF;
    }

    if (str->_flag & _IOREAD) {
        str->_cnt = 0;
        if (!(str->_flag & _IOEOF)) {
            str->_flag |= _IOERR;
            return WEOF;
        }
        str->_ptr = str->_base;
        str->_flag &= ~_IOREAD;
    }

    str->_flag |= _IOWRT;
    str->_flag &= ~_IOEOF;
    str->_cnt = 0;
    written = 0;

    if (!STREAM_HAS_BUFFER(str) &&
        !((str == stdout || str == stderr) && _isatty(fh))) {
        _getbuf(str);
    }

    if (STREAM_IS_BUFFERED(str)) {
        count = str->_ptr - str->_base;
        str->_ptr = str->_base + sizeof(wchar_t);
        str->_cnt = str->_bufsiz - sizeof(wchar_t);

        if (count > 0) {
            written = _write(fh, str->_base, count);
        } else if (_pioinfo_safe(fh)->osfile & FAPPEND) {
            _lseek(fh, 0L, SEEK_END);
        }

        *(wchar_t *)str->_base = ch;
    } else {
        // @hack type: wc[2] reserves two wchar_t slots for one character
        wchar_t wc[2];

        wc[0] = ch;
        count = sizeof(wchar_t);
        written = _write(fh, wc, count);
    }

    if (written != count) {
        str->_flag |= _IOERR;
        return WEOF;
    }

    return ch & 0xffff;
}
