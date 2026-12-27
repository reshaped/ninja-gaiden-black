#include <errno.h>
#include <stdlib.h>
#include <xboxkrnl.h>
#include "libcmt/internal.h"
#include "libcmt/mtdll.h"

// static locks use critical sections from lclcritsects. locks of kind 0
// allocate theirs on the heap
#define LOCK_STATIC 1
// eleven of the locks below _STREAM_LOCKS, and the standard streams' three
#define STATIC_LOCK_COUNT 14

struct LockTableEntry {
    RTL_CRITICAL_SECTION *lock; // null until the lock is made
    int kind;
};

struct LockTableEntry _locktable[_TOTAL_LOCKS] = {
#include "libcmt/startup/lock/_locktable.inc"
};

int unread_41bef0[2] = {
#include "libcmt/startup/lock/unread_41bef0.inc"
};

// the static locks' critical sections, in the order of _locktable
RTL_CRITICAL_SECTION lclcritsects[STATIC_LOCK_COUNT] = {0};

int _mtinitlocks(void)
{
    int locknum;
    int next_section = 0;

    for (locknum = 0; locknum < _TOTAL_LOCKS; locknum++) {
        if (_locktable[locknum].kind == LOCK_STATIC) {
            _locktable[locknum].lock = &lclcritsects[next_section++];
            if (!__crtInitCritSecAndSpinCount(_locktable[locknum].lock,
                                              _CRT_SPINCOUNT)) {
                _locktable[locknum].lock = 0;
                return 0;
            }
        }
    }

    return 1;
}

// a critical section holds nothing to delete on the Xbox, so its memory is all
// there is to free
void _mtdeletelocks(void)
{
    int locknum;

    for (locknum = 0; locknum < _TOTAL_LOCKS; locknum++) {
        if (_locktable[locknum].lock != 0 &&
            _locktable[locknum].kind != LOCK_STATIC) {
            free(_locktable[locknum].lock);
            _locktable[locknum].lock = 0;
        }
    }
}

void _unlock(int locknum)
{
    RtlLeaveCriticalSection(_locktable[locknum].lock);
}

// make a lock on the heap, unless it is made already. it returns 1, or 0 with
// errno ENOMEM where it can't
int _mtinitlocknum(int locknum)
{
    RTL_CRITICAL_SECTION *section;

    if (_locktable[locknum].lock != 0) {
        return 1;
    }

    section = malloc(sizeof(RTL_CRITICAL_SECTION));
    if (section == 0) {
        errno = ENOMEM;
        return 0;
    }

    _lock(_LOCKTAB_LOCK);
    __try {
        // another thread may have made the lock while this one waited
        if (_locktable[locknum].lock == 0) {
            if (!__crtInitCritSecAndSpinCount(section, _CRT_SPINCOUNT)) {
                free(section);
                errno = ENOMEM;
                return 0;
            }
            _locktable[locknum].lock = section;
        } else {
            free(section);
        }
    } __finally {
        _unlock(_LOCKTAB_LOCK);
    }

    return 1;
}

void _lock(int locknum)
{
    if (_locktable[locknum].lock == 0 && !_mtinitlocknum(locknum)) {
        _amsg_exit(_RT_LOCK);
    }

    RtlEnterCriticalSection(_locktable[locknum].lock);
}
