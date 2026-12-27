// the streams' table, start-up, end and locks

#include <stdio.h>
#include <stdlib.h>
#include "libcmt/internal.h"
#include "libcmt/lowio/ioinfo.h"
#include "libcmt/mtdll.h"
#include "libcmt/stdio/stream.h"
#include "xboxkrnl/rtl.h"

// a stream past _iob, with its own lock. nothing in the game makes one
typedef struct {
    FILE f;
    RTL_CRITICAL_SECTION lock;
} _FILEX;

FILE _iob[_IOB_ENTRIES] = {
#include "libcmt/stdio/file/_iob.inc"
};

int unread_41c178[6] = {
#include "libcmt/stdio/file/unread_41c178.inc"
};

void **__piob;

int _nstream;

int __initstdio(void)
{
    int i;

    if (_nstream == 0) {
        _nstream = _NSTREAM_;
    } else if (_nstream < _IOB_ENTRIES) {
        _nstream = _IOB_ENTRIES;
    }

    __piob = calloc(_nstream, sizeof(void *));
    if (__piob == NULL) {
        _nstream = _IOB_ENTRIES;
        __piob = calloc(_nstream, sizeof(void *));
        if (__piob == NULL) {
            return _RT_STDIOINIT;
        }
    }

    for (i = 0; i < _IOB_ENTRIES; i++) {
        __piob[i] = &_iob[i];
    }

    // _ioinit sets every OS handle to -1, so all three streams get _file = -1
    for (i = 0; i < STANDARD_STREAMS; i++) {
        if (_osfhnd(i) == -1 || _osfhnd(i) == 0) {
            _iob[i]._file = -1;
        }
    }

    return 0;
}

void __endstdio(void)
{
    _flushall();

    if (_exitflag) {
        _fcloseall();
    }
}

void _lock_file(FILE *pf)
{
    if (pf >= _iob && pf <= &_iob[_IOB_ENTRIES - 1]) {
        _lock(_STREAM_LOCKS + (pf - _iob));
    } else {
        RtlEnterCriticalSection(&((_FILEX *)pf)->lock);
    }
}

void _lock_file2(int i, void *s)
{
    if (i < _IOB_ENTRIES) {
        _lock(_STREAM_LOCKS + i);
    } else {
        RtlEnterCriticalSection(&((_FILEX *)s)->lock);
    }
}

void _unlock_file(FILE *pf)
{
    if (pf >= _iob && pf <= &_iob[_IOB_ENTRIES - 1]) {
        _unlock(_STREAM_LOCKS + (pf - _iob));
    } else {
        RtlLeaveCriticalSection(&((_FILEX *)pf)->lock);
    }
}

void _unlock_file2(int i, void *s)
{
    if (i < _IOB_ENTRIES) {
        _unlock(_STREAM_LOCKS + i);
    } else {
        RtlLeaveCriticalSection(&((_FILEX *)s)->lock);
    }
}
