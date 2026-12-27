#include <errno.h>
#include <io.h>
#include <winbase.h>
#include "libcmt/internal.h"
#include "libcmt/lowio/ioinfo.h"

int _commit(int fh)
{
    int result;

    if ((unsigned int)fh >= (unsigned int)_nhandle || !(_osfile(fh) & FOPEN)) {
        errno = EBADF;
        return -1;
    }

    _lock_fhandle(fh);
    __try {
        if (_osfile(fh) & FOPEN) {
            // @hack spelling: the error held in result and tested after the
            // if, where the first arm could handle it
            if (!FlushFileBuffers((void *)_get_osfhandle(fh))) {
                result = GetLastError();
            } else {
                result = 0;
            }

            if (result != 0) {
                _doserrno = result;
                errno = EBADF;
                result = -1;
            }
        } else {
            errno = EBADF;
            result = -1;
        }
    } __finally {
        _unlock_fhandle(fh);
    }

    return result;
}
