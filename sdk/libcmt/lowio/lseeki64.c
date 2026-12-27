#include <errno.h>
#include <io.h>
#include <winbase.h>
#include <winerror.h>
#include "libcmt/internal.h"
#include "libcmt/lowio/ioinfo.h"

__int64 _lseeki64_lk(int fh, __int64 offset, int origin)
{
    LARGE_INTEGER position;
    unsigned long error;
    void *handle;

    position.QuadPart = offset;

    handle = (void *)_get_osfhandle(fh);
    if (handle == INVALID_HANDLE_VALUE) {
        errno = EBADF;
        return -1;
    }

    position.LowPart =
        SetFilePointer(handle, position.LowPart, &position.HighPart, origin);
    if (position.LowPart == INVALID_SET_FILE_POINTER) {
        error = GetLastError();
        if (error != ERROR_SUCCESS) {
            _dosmaperr(error);
            return -1;
        }
    }

    _osfile(fh) &= ~FEOFLAG;
    return position.QuadPart;
}
