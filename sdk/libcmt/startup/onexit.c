#include <malloc.h>
#include <stdlib.h>
#include "libcmt/internal.h"

#define INITIAL_CAPACITY 32
// double the table when full, adding at most MAX_GROWTH entries. if that
// allocation fails, try adding MIN_GROWTH entries
#define MAX_GROWTH 512
#define MIN_GROWTH 4

_PVFV *__onexitend;
_PVFV *__onexitbegin;

// add func to the table, under _EXIT_LOCK1. it returns func, or null where the
// table is full and can't grow
static _onexit_t _onexit_lk(_onexit_t func)
{
    _PVFV *table;
    unsigned int size;
    unsigned int growth;

    size = _msize(__onexitbegin);
    if (size < (char *)__onexitend - (char *)__onexitbegin + sizeof(_PVFV)) {
        growth = size < MAX_GROWTH * sizeof(_PVFV) ? size
                                                   : MAX_GROWTH * sizeof(_PVFV);
        table = realloc(__onexitbegin, size + growth);
        if (table == 0) {
            table = realloc(__onexitbegin, size + MIN_GROWTH * sizeof(_PVFV));
            if (table == 0) {
                return 0;
            }
        }
        __onexitend = table + (__onexitend - __onexitbegin);
        __onexitbegin = table;
    }

    *__onexitend++ = (_PVFV)func;
    return func;
}

int __onexitinit(void)
{
    __onexitbegin = malloc(INITIAL_CAPACITY * sizeof(_PVFV));
    if (__onexitbegin == 0) {
        return _RT_ONEXIT;
    }
    // @hack redundant: _onexit_lk overwrites this entry before its first read
    *__onexitbegin = 0;
    __onexitend = __onexitbegin;
    return 0;
}

_onexit_t _onexit(_onexit_t func)
{
    _onexit_t added;

    _lockexit();
    __try {
        added = _onexit_lk(func);
    } __finally {
        _unlockexit();
    }

    return added;
}

int atexit(_PVFV func)
{
    return _onexit((_onexit_t)func) == 0 ? -1 : 0;
}
