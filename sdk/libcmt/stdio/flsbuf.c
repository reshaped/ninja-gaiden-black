#include <io.h>
#include <stdio.h>
#include "libcmt/lowio/ioinfo.h"
#include "libcmt/stdio/stream.h"

// what putc does once the buffer is full: write it out and start it again with
// ch, or write ch alone where str is unbuffered. it returns ch as an unsigned
// char, or EOF with _IOERR set where it fails. it fails where the write falls
// short, and always for a string stream, a str not open to write and one still
// reading
//
// a buffered str whose write falls short loses what its buffer held, but keeps
// ch, so its next put succeeds
int _flsbuf(int ch, FILE *str)
{
    int charcount;
    int written;
    int fh;

    fh = str->_file;

    if (!(str->_flag & (_IOWRT | _IORW)) || (str->_flag & _IOSTRG)) {
        str->_flag |= _IOERR;
        return EOF;
    }

    if (str->_flag & _IOREAD) {
        str->_cnt = 0;
        if (!(str->_flag & _IOEOF)) {
            str->_flag |= _IOERR;
            return EOF;
        }
        str->_ptr = str->_base;
        str->_flag &= ~_IOREAD;
    }

    str->_flag |= _IOWRT;
    str->_flag &= ~_IOEOF;
    str->_cnt = 0;
    written = 0;

    // the standard output and error stay unbuffered on a terminal
    if (!STREAM_HAS_BUFFER(str) &&
        !((str == stdout || str == stderr) && _isatty(fh))) {
        _getbuf(str);
    }

    if (STREAM_IS_BUFFERED(str)) {
        charcount = str->_ptr - str->_base;
        str->_ptr = str->_base + 1;
        str->_cnt = str->_bufsiz - 1;

        if (charcount > 0) {
            written = _write(fh, str->_base, charcount);
        } else if (_pioinfo_safe(fh)->osfile & FAPPEND) {
            _lseek(fh, 0L, SEEK_END);
        }

        *str->_base = ch;
    } else {
        charcount = 1;
        written = _write(fh, &ch, charcount);
    }

    if (written != charcount) {
        str->_flag |= _IOERR;
        return EOF;
    }

    return ch & 0xff;
}
