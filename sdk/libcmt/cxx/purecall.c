// vtable entry for pure virtual functions

#include <stdlib.h>
#include "libcmt/internal.h"

// what _purecall calls first, or null. nothing sets it
_purecall_handler __pPurecall = 0;

void _purecall(void)
{
    if (__pPurecall != 0) {
        __pPurecall();
    }
    _amsg_exit(_RT_PUREVIRT);
}
