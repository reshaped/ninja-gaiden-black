// fallback filter for uncaught C++ exceptions

#include <eh.h>
#include <winbase.h>
#include <windef.h>
#include <winnt.h>
#include "libcmt/eh/ehdata.h"
#include "libcmt/eh/hooks.h"
#include "libcmt/eh/trnsctrl.h"

long __stdcall __CxxUnhandledExceptionFilter(EXCEPTION_POINTERS *pointers);

// the filter that __CxxSetUnhandledExceptionFilter replaced, or null
LPTOP_LEVEL_EXCEPTION_FILTER pOldExceptFilter;

LPTOP_LEVEL_EXCEPTION_FILTER unread_41ccd0[2] = {
    &__CxxUnhandledExceptionFilter, &__CxxUnhandledExceptionFilter};

long __stdcall __CxxUnhandledExceptionFilter(EXCEPTION_POINTERS *pointers)
{
    if (PER_IS_MSVC_EH((EHExceptionRecord *)pointers->ExceptionRecord)) {
        terminate();
    }
    if (pOldExceptFilter != 0 && _ValidateExecute((FARPROC)pOldExceptFilter)) {
        return pOldExceptFilter(pointers);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

int __CxxSetUnhandledExceptionFilter(void)
{
    pOldExceptFilter =
        SetUnhandledExceptionFilter(&__CxxUnhandledExceptionFilter);
    return 0;
}

void __CxxRestoreUnhandledExceptionFilter(void)
{
    SetUnhandledExceptionFilter(pOldExceptFilter);
}
