// startup, exit and XAPI launch hook tables. the linker sorts sections by name
// to place entries between table boundaries. C++ initializers go in .CRT$XCU

#include "libcmt/eh/hooks.h"
#include "libcmt/internal.h"
#include "xapi/reboot.h"
#include "xonline/launch.h"
#include "xonline/signature.h"

#pragma comment(linker, "/merge:.CRT=.data")

// this file is C++ to name XOnline's functions. the tables' names are C's
extern "C" {

#pragma data_seg(".CRT$RIA")
_PVFV __xri_a[1] = {0};
#pragma data_seg(".CRT$RIB")
_PVFV runtime_initializers[2] = {(_PVFV)_mtinit, (_PVFV)_ioinit};
#pragma data_seg(".CRT$RIZ")
_PVFV __xri_z[1] = {0};

#pragma data_seg(".CRT$XCA")
_PVFV __xc_a[1] = {0};
#pragma data_seg(".CRT$XCZ")
_PVFV __xc_z[1] = {0};

#pragma data_seg(".CRT$XIA")
_PVFV __xi_a[1] = {0};
#pragma data_seg(".CRT$XIC")
_PVFV c_initializers[5] = {
    (_PVFV)xo_signature_install,
    (_PVFV)__onexitinit,
    (_PVFV)__initstdio,
    (_PVFV)__initmbctable,
    (_PVFV)__CxxSetUnhandledExceptionFilter,
};
#pragma data_seg(".CRT$XIZ")
_PVFV __xi_z[1] = {0};

#pragma data_seg(".CRT$XPA")
_PVFV __xp_a[1] = {0};
#pragma data_seg(".CRT$XPX")
_PVFV stdio_preterminator = __endstdio;
#pragma data_seg(".CRT$XPZ")
_PVFV __xp_z[1] = {0};

#pragma data_seg(".CRT$XTA")
_PVFV __xt_a[1] = {0};
#pragma data_seg(".CRT$XTX")
_PVFV filter_terminator = __CxxRestoreUnhandledExceptionFilter;
#pragma data_seg(".CRT$XTZ")
_PVFV __xt_z[1] = {0};

#pragma data_seg(".CRT$XXA")
XapiLaunchHook XapiLaunchHooksStart[1] = {0};
#pragma data_seg(".CRT$XXB")
XapiLaunchHook xonline_launch_hook = (XapiLaunchHook)xo_launch_hook;
#pragma data_seg(".CRT$XXZ")
XapiLaunchHook XapiLaunchHooksEnd[1] = {0};

#pragma data_seg()
}
