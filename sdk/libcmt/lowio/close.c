#include <errno.h>
#include <io.h>
#include <winbase.h>
#include <winerror.h>
#include "libcmt/internal.h"
#include "libcmt/lowio/ioinfo.h"

#define STDOUT_HANDLE 1
#define STDERR_HANDLE 2

// _close for an open fh whose lock the caller holds. a system handle that
// standard output and error share stays open for the other. the entry is closed
// even where the system's close fails
int _close_lk(int fh)
{
    unsigned long error;

    if (_get_osfhandle(fh) == -1 ||
        ((fh == STDOUT_HANDLE || fh == STDERR_HANDLE) &&
         _get_osfhandle(STDOUT_HANDLE) == _get_osfhandle(STDERR_HANDLE)) ||
        CloseHandle((void *)_get_osfhandle(fh))) {
        error = ERROR_SUCCESS;
    } else {
        error = GetLastError();
    }

    _free_osfhnd(fh);
    _osfile(fh) = 0;

    if (error != ERROR_SUCCESS) {
        _dosmaperr(error);
        return -1;
    }

    return 0;
}

int _close(int fh)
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
            result = _close_lk(fh);
        } else {
            errno = EBADF;
            result = -1;
        }
    } __finally {
        _unlock_fhandle(fh);
    }

    return result;
}
