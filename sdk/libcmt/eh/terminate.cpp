// C++ runtime termination

#include <eh.h>
#include <excpt.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include "libcmt/eh/hooks.h"
#include "libcmt/mtdll.h"

// what _inconsistency calls first. nothing writes it
terminate_function __pInconsistency = terminate;

void terminate(void)
{
    if (_getptd()->terminate_handler != 0) {
        __try {
            _getptd()->terminate_handler();
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }

    KeBugCheck(STATUS_UNHANDLED_EXCEPTION);
    __assume(0);
}

void _inconsistency(void)
{
    if (__pInconsistency != 0) {
        __try {
            __pInconsistency();
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }

    terminate();
}
