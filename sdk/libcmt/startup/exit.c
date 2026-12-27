#include <stdlib.h>
#include <xboxkrnl.h>
#include "libcmt/internal.h"
#include "libcmt/mtdll.h"

char _exitflag = 0;

// 1 once doexit has begun. nothing reads it
int _C_Termination_Done = 0;

static void _initterm(_PVFV *begin, _PVFV *end)
{
    while (begin < end) {
        if (*begin != 0) {
            (*begin)();
        }
        ++begin;
    }
}

void _lockexit(void)
{
    _lock(_EXIT_LOCK1);
}

void _unlockexit(void)
{
    _unlock(_EXIT_LOCK1);
}

// its one caller passes quick 1 and return_to_caller 0, so atexit's functions,
// the pre-terminators and _unlockexit never run
static void doexit(int quick, int return_to_caller)
{
    _lockexit();
    __try {
        _C_Termination_Done = 1;
        _exitflag = return_to_caller;

        if (!quick) {
            if (__onexitbegin != 0) {
                while (--__onexitend >= __onexitbegin) {
                    if (*__onexitend != 0) {
                        (*__onexitend)();
                    }
                }
            }
            _initterm(__xp_a, __xp_z);
        }
        _initterm(__xt_a, __xt_z);
    } __finally {
        if (return_to_caller) {
            _unlockexit();
        }
    }

    if (!return_to_caller) {
        KeBugCheck(0);
    }
}

// run the terminators and stop the console. code isn't used
void _exit(int code)
{
    doexit(1, 0);
}
