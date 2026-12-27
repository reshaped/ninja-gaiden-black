#include <winbase.h>
#include <winnt.h>
#include "libcmt/internal.h"
#include "libcmt/security/seccinit/values.inc"

// a cookie not yet mixed, as SECURITY_COOKIE_INITIAL is
#define DEFAULT_SECURITY_COOKIE 0xbb40e64e

unsigned int __security_cookie = SECURITY_COOKIE_INITIAL;

// each holds 0 or 1
int unread_41ccdc[73] = {
#include "libcmt/security/seccinit/unread_41ccdc.inc"
};

void __security_init_cookie(void)
{
    unsigned int cookie;
    FILETIME system_time;
    LARGE_INTEGER counter;

    if (__security_cookie && __security_cookie != DEFAULT_SECURITY_COOKIE) {
        return;
    }

    GetSystemTimeAsFileTime(&system_time);
    cookie = system_time.dwLowDateTime;
    cookie ^= system_time.dwHighDateTime;
    cookie ^= GetCurrentThreadId();
    cookie ^= GetTickCount();
    QueryPerformanceCounter(&counter);
    cookie ^= counter.LowPart;
    cookie ^= counter.HighPart;

    __security_cookie = cookie ? cookie : DEFAULT_SECURITY_COOKIE;
}

// the first of the C++ initializers: the linker sorts .CRT$XCAA after __xc_a
// and before the compiler's .CRT$XCU. only the game's own code is compiled with
// /GS, and none of it runs before this
#pragma data_seg(".CRT$XCAA")
static _PVFV init_cookie = __security_init_cookie;
#pragma data_seg()
