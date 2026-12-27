#include <excpt.h>
#include <winbase.h>
#include <winerror.h>
#include <xboxkrnl.h>
#include "libcmt/mtdll.h"

typedef int(__stdcall *CriticalSectionInitializer)(
    RTL_CRITICAL_SECTION *section, unsigned long spin_count);

// null until the first call of __crtInitCritSecAndSpinCount, which sets it to
// __crtInitCritSecNoSpinCount
CriticalSectionInitializer __pInitCritSecAndSpinCount = 0;

static int __stdcall __crtInitCritSecNoSpinCount(RTL_CRITICAL_SECTION *section,
                                                 unsigned long spin_count)
{
    RtlInitializeCriticalSection(section);
    return 1;
}

int __crtInitCritSecAndSpinCount(RTL_CRITICAL_SECTION *section,
                                 unsigned long spin_count)
{
    int initialized;

    if (__pInitCritSecAndSpinCount == 0) {
        __pInitCritSecAndSpinCount = __crtInitCritSecNoSpinCount;
    }

    __try {
        initialized = __pInitCritSecAndSpinCount(section, spin_count);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (GetExceptionCode() == STATUS_NO_MEMORY) {
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        }
        initialized = 0;
    }

    return initialized;
}
