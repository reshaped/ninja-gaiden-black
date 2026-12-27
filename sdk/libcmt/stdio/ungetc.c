#include <stdio.h>
#include "libcmt/stdio/stream.h"

int _ungetc_lk(int ch, FILE *str)
{
    if (ch == EOF || !((str->_flag & _IOREAD) ||
                       ((str->_flag & _IORW) && !(str->_flag & _IOWRT)))) {
        return EOF;
    }

    if (str->_base == NULL) {
        _getbuf(str);
    }

    if (str->_ptr == str->_base) {
        if (str->_cnt) {
            return EOF;
        }
        str->_ptr++;
    }

    str->_ptr--;

    if (str->_flag & _IOSTRG) {
        if (*str->_ptr != (char)ch) {
            // @bug logic: if the push began at the start of the buffer, this
            // leaves _ptr one byte ahead. _cnt is still 0, so getc still sees
            // EOF. _input avoids this branch by pushing back the bytes it read
            // in reverse order
            str->_ptr++;
            return EOF;
        }
    } else {
        *str->_ptr = ch;
    }

    // @bug logic: a byte pushed onto a string stream that getc has run past the
    // end of is never read back, since _filbuf left _cnt below 0. _input makes
    // such a push only of a lead byte, and the game's table of character types
    // marks none
    str->_cnt++;
    str->_flag &= ~_IOEOF;
    str->_flag |= _IOREAD;

    return ch & 0xff;
}
