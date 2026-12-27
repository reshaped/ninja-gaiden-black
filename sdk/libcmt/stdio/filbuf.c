#include <io.h>
#include <stdio.h>
#include "libcmt/lowio/ioinfo.h"
#include "libcmt/stdio/stream.h"

// what getc does once the buffer is empty: fill it with one read, and return
// the first byte as an unsigned char. it returns EOF with _IOEOF set at the
// file's end, or with _IOERR set where the read fails or str is writing
//
// a closed stream or a string stream gives EOF with no flag set, and keeps the
// _cnt that getc took below 0
int _filbuf(FILE *str)
{
    if (!STREAM_IS_OPEN(str) || (str->_flag & _IOSTRG)) {
        return EOF;
    }

    if (str->_flag & _IOWRT) {
        str->_flag |= _IOERR;
        return EOF;
    }

    str->_flag |= _IOREAD;

    if (!STREAM_HAS_BUFFER(str)) {
        _getbuf(str);
    } else {
        str->_ptr = str->_base;
    }

    str->_cnt = _read(str->_file, str->_base, str->_bufsiz);

    if (str->_cnt == 0 || str->_cnt == -1) {
        str->_flag |= str->_cnt ? _IOERR : _IOEOF;
        str->_cnt = 0;
        return EOF;
    }

    // @hack redundant: _IOWRT in the mask, which no stream here has
    if (!(str->_flag & (_IOWRT | _IORW)) &&
        (_pioinfo_safe(str->_file)->osfile & (FTEXT | FEOFLAG)) ==
            (FTEXT | FEOFLAG)) {
        str->_flag |= _IOCTRLZ;
    }

    if (str->_bufsiz == _SMALL_BUFSIZ && (str->_flag & _IOMYBUF) &&
        !(str->_flag & _IOSETVBUF)) {
        str->_bufsiz = _INTERNAL_BUFSIZ;
    }

    str->_cnt--;
    return *str->_ptr++ & 0xff;
}
