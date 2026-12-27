// Win32 debugger breakpoint

#include <winbase.h>
#include "xboxkrnl/console.h"

void __stdcall DebugBreak(void)
{
    DbgBreakPoint();
}
