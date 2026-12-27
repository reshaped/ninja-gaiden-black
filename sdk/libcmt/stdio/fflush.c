#include <io.h>
#include <stdio.h>
#include "libcmt/mtdll.h"
#include "libcmt/stdio/stream.h"

// what flsall does. FLUSHALL flushes every open stream, and returns how many
// flushes succeeded. FFLUSHNULL, which nothing passes, flushes each stream that
// is writing, and returns 0, or EOF where a flush fails
#define FFLUSHNULL 0
#define FLUSHALL 1

int _flush(FILE *str)
{
    int rc = 0;
    int nchar;

    if ((str->_flag & (_IOREAD | _IOWRT)) == _IOWRT &&
        STREAM_IS_BUFFERED(str)) {
        nchar = str->_ptr - str->_base;
        if (nchar > 0) {
            if (_write(str->_file, str->_base, nchar) == nchar) {
                if (str->_flag & _IORW) {
                    str->_flag &= ~_IOWRT;
                }
            } else {
                str->_flag |= _IOERR;
                rc = EOF;
            }
        }
    }

    str->_ptr = str->_base;
    str->_cnt = 0;

    return rc;
}

// flush str, whose lock the caller holds, and commit its handle where it has
// _IOCOMMIT. it returns 0, or EOF where either fails
int _fflush_lk(FILE *str)
{
    if (_flush(str)) {
        return EOF;
    }

    if (str->_flag & _IOCOMMIT) {
        return _commit(str->_file) ? EOF : 0;
    }

    return 0;
}

static int flsall(int flushflag)
{
    int i;
    int count = 0;
    int errcode = 0;

    _lock(_IOB_SCAN_LOCK);
    __try {
        for (i = 0; i < _nstream; i++) {
            if (__piob[i] != NULL && STREAM_IS_OPEN((FILE *)__piob[i])) {
                _lock_file2(i, __piob[i]);
                __try {
                    // the stream may have closed before its lock was taken
                    if (STREAM_IS_OPEN((FILE *)__piob[i])) {
                        if (flushflag == FLUSHALL) {
                            if (_fflush_lk(__piob[i]) != EOF) {
                                count++;
                            }
                        } else if (flushflag == FFLUSHNULL &&
                                   (((FILE *)__piob[i])->_flag & _IOWRT)) {
                            if (_fflush_lk(__piob[i]) == EOF) {
                                errcode = EOF;
                            }
                        }
                    }
                } __finally {
                    _unlock_file2(i, __piob[i]);
                }
            }
        }
    } __finally {
        _unlock(_IOB_SCAN_LOCK);
    }

    if (flushflag == FLUSHALL) {
        return count;
    }
    return errcode;
}

int _flushall(void)
{
    return flsall(FLUSHALL);
}
