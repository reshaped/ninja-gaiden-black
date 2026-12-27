#include <errno.h>
#include <io.h>
#include <stdio.h>
#include <winbase.h>
#include <winerror.h>
#include "libcmt/internal.h"
#include "libcmt/lowio/ioinfo.h"

// a write in text mode goes out in pieces of this many bytes at most. the last
// byte is room for the LF of a CR-LF
#define TRANSLATED_SIZE 1025

// _write for an open fh whose lock the caller holds
int _write_lk(int fh, const void *buffer, unsigned int count)
{
    int total = 0;
    int crs_added = 0;
    unsigned long written;
    unsigned long error;
    char ch;
    const char *from;
    char *to;
    char translated[TRANSLATED_SIZE];

    if (count == 0) {
        return 0;
    }

    if (_osfile(fh) & FAPPEND) {
        _lseeki64_lk(fh, 0, SEEK_END);
    }

    if (_osfile(fh) & FTEXT) {
        from = buffer;
        error = ERROR_SUCCESS;

        while ((unsigned int)(from - (const char *)buffer) < count) {
            to = translated;

            while (to - translated < TRANSLATED_SIZE - 1 &&
                   (unsigned int)(from - (const char *)buffer) < count) {
                ch = *from++;
                if (ch == LF) {
                    crs_added++;
                    *to++ = CR;
                }
                *to++ = ch;
            }

            if (!WriteFile((void *)_osfhnd(fh), translated, to - translated,
                           &written, NULL)) {
                error = GetLastError();
                break;
            }

            total += written;
            // @hack type: written is cast to int in the comparison, which
            // needs no cast
            if ((int)written < to - translated) {
                break;
            }
        }
    } else if (WriteFile((void *)_osfhnd(fh), buffer, count, &written, NULL)) {
        error = ERROR_SUCCESS;
        total = written;
    } else {
        error = GetLastError();
    }

    if (total == 0) {
        if (error != ERROR_SUCCESS) {
            if (error == ERROR_ACCESS_DENIED) {
                errno = EBADF;
                _doserrno = error;
            } else {
                _dosmaperr(error);
            }
            return -1;
        }

        if ((_osfile(fh) & FDEV) && *(const char *)buffer == CTRLZ) {
            return 0;
        }

        errno = ENOSPC;
        _doserrno = 0;
        return -1;
    }

    // @bug logic: crs_added counts the CRs of the last piece even where they
    // weren't written. after a short write the result is then too low, and can
    // be 0 or below it
    return total - crs_added;
}

int _write(int fh, const void *buffer, unsigned int count)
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
            result = _write_lk(fh, buffer, count);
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
