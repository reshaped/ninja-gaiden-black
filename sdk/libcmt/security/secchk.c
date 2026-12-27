#include <excpt.h>
#include <stdlib.h>
#include "libcmt/internal.h"

void report_failure(void)
{
    __try {
        __security_error_handler(_SECERR_BUFFER_OVERRUN, NULL);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    // reached only where the handler raises an exception
    _exit(SECURITY_FAILURE_EXIT_CODE);
}

// @asm abi: the caller keeps a result in eax across this call. only the flags
// change, though the calling convention allows eax to change too
__declspec(naked) void __fastcall __security_check_cookie(unsigned int cookie)
{
    // clang-format off
    __asm {
        cmp ecx, __security_cookie
        jne failure
        ret
    failure:
        jmp report_failure
    }
    // clang-format on
}
