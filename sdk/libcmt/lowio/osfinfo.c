#include <errno.h>
#include <io.h>
#include <xboxkrnl.h>
#include "libcmt/internal.h"
#include "libcmt/lowio/ioinfo.h"
#include "libcmt/mtdll.h"

int _free_osfhnd(int fh)
{
    if ((unsigned int)fh < (unsigned int)_nhandle && (_osfile(fh) & FOPEN) &&
        _osfhnd(fh) != -1) {
        _osfhnd(fh) = -1;
        return 0;
    }

    errno = EBADF;
    _doserrno = 0;
    return -1;
}

intptr_t _get_osfhandle(int fh)
{
    if ((unsigned int)fh < (unsigned int)_nhandle && (_osfile(fh) & FOPEN)) {
        return _osfhnd(fh);
    }

    errno = EBADF;
    _doserrno = 0;
    return -1;
}

int _lock_fhandle(int fh)
{
    ioinfo *entry = _pioinfo(fh);

    if (entry->lockinitflag == 0) {
        _lock(_LOCKTAB_LOCK);
        __try {
            // another thread may have made the lock while this one waited
            if (entry->lockinitflag == 0) {
                if (!__crtInitCritSecAndSpinCount(&entry->lock,
                                                  _CRT_SPINCOUNT)) {
                    return 0;
                }
                entry->lockinitflag++;
            }
        } __finally {
            _unlock(_LOCKTAB_LOCK);
        }
    }

    // @hack redundant: _pioinfo(fh) looks up the entry again though entry
    // already holds it
    RtlEnterCriticalSection(&_pioinfo(fh)->lock);
    return 1;
}

void _unlock_fhandle(int fh)
{
    RtlLeaveCriticalSection(&_pioinfo(fh)->lock);
}
