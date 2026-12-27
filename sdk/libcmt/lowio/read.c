#include <errno.h>
#include <io.h>
#include <stdio.h>
#include <winbase.h>
#include <winerror.h>
#include "libcmt/internal.h"
#include "libcmt/lowio/ioinfo.h"

// _read for an open fh whose lock the caller holds
int _read_lk(int fh, void *buffer, unsigned int count)
{
    int total = 0;
    char *next = buffer;
    unsigned long got;
    char *from, *to;
    char peeked;
    unsigned long error;

    if (count == 0 || (_osfile(fh) & FEOFLAG)) {
        return 0;
    }

    if ((_osfile(fh) & (FPIPE | FDEV)) && _pipech(fh) != LF) {
        *next++ = _pipech(fh);
        count--;
        total++;
        _pipech(fh) = LF;
    }

    // @bug logic: where this fails, the byte from pipech is lost: it is stored,
    // but the result doesn't count it
    if (!ReadFile((void *)_osfhnd(fh), next, count, &got, NULL)) {
        error = GetLastError();
        if (error == ERROR_ACCESS_DENIED) {
            errno = EBADF;
            _doserrno = error;
        } else if (error == ERROR_BROKEN_PIPE) {
            // a pipe that every writer has closed is at its end
            return 0;
        } else {
            _dosmaperr(error);
        }
        return -1;
    }

    total += got;

    if (_osfile(fh) & FTEXT) {
        if (got != 0 && *(char *)buffer == LF) {
            _osfile(fh) |= FCRLF;
        } else {
            _osfile(fh) &= ~FCRLF;
        }

        from = to = buffer;
        while (from < (char *)buffer + total) {
            if (*from == CTRLZ) {
                if (!(_osfile(fh) & FDEV)) {
                    _osfile(fh) |= FEOFLAG;
                }
                break;
            }

            if (*from != CR) {
                *to++ = *from++;
            } else if (from < (char *)buffer + total - 1) {
                if (from[1] == LF) {
                    from += 2;
                    *to++ = LF;
                } else {
                    *to++ = *from++;
                }
            } else {
                // the CR is the last byte read. the one after it, read now,
                // says whether the two are a CR-LF
                from++;
                // @hack redundant: a failed ReadFile triggers a second check
                // for GetLastError() != ERROR_SUCCESS
                if ((!ReadFile((void *)_osfhnd(fh), &peeked, 1, &got, NULL) &&
                     GetLastError() != ERROR_SUCCESS) ||
                    got == 0) {
                    *to++ = CR;
                } else if (_osfile(fh) & (FDEV | FPIPE)) {
                    if (peeked == LF) {
                        *to++ = LF;
                    } else {
                        *to++ = CR;
                        _pipech(fh) = peeked;
                    }
                } else if (to == buffer && peeked == LF) {
                    // a read that stores nothing says the file has ended, so
                    // the LF is stored now
                    *to++ = LF;
                } else {
                    // the next read takes peeked again. where it is an LF, that
                    // read stores it and the CR is dropped
                    _lseek_lk(fh, -1, SEEK_CUR);
                    if (peeked != LF) {
                        *to++ = CR;
                    }
                }
            }
        }

        total = to - (char *)buffer;
    }

    return total;
}

int _read(int fh, void *buffer, unsigned int count)
{
    int result;

    if ((unsigned int)fh >= (unsigned int)_nhandle || !(_osfile(fh) & FOPEN)) {
        errno = EBADF;
        _doserrno = 0;
        return -1;
    }

    _lock_fhandle(fh);
    __try {
        if (_osfile(fh) & FOPEN) {
            result = _read_lk(fh, buffer, count);
        } else {
            errno = EBADF;
            _doserrno = 0;
            result = -1;
        }
    } __finally {
        _unlock_fhandle(fh);
    }

    return result;
}
