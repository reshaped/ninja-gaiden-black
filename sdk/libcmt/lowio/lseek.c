#include <errno.h>
#include <io.h>
#include <stddef.h>
#include <winbase.h>
#include <winerror.h>
#include "libcmt/internal.h"
#include "libcmt/lowio/ioinfo.h"

long _lseek_lk(int fh, long offset, int origin)
{
    void *handle;
    unsigned long position;
    unsigned long error;

    handle = (void *)_get_osfhandle(fh);
    if (handle == INVALID_HANDLE_VALUE) {
        errno = EBADF;
        return -1;
    }

    position = SetFilePointer(handle, offset, NULL, origin);
    // @hack spelling: error tested below, where the first arm could test it
    if (position == INVALID_SET_FILE_POINTER) {
        error = GetLastError();
    } else {
        error = ERROR_SUCCESS;
    }

    if (error != ERROR_SUCCESS) {
        _dosmaperr(error);
        return -1;
    }

    _osfile(fh) &= ~FEOFLAG;
    // @bug arithmetic: positions from 2 GiB on return as negative longs.
    // 0xffffffff returns as -1, the same value as a failed seek
    return position;
}

long _lseek(int fh, long offset, int origin)
{
    long result;

    if ((unsigned int)fh >= (unsigned int)_nhandle || !(_osfile(fh) & FOPEN)) {
        errno = EBADF;
        _doserrno = 0;
        return -1;
    }

    _lock_fhandle(fh);
    __try {
        if (_osfile(fh) & FOPEN) {
            result = _lseek_lk(fh, offset, origin);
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
