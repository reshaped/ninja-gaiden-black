// Win32 wrapper for closing kernel handles

#include <winbase.h>
#include "xapi/error.h"
#include "xboxkrnl/io.h"
#include "xboxkrnl/types.h"

BOOL __stdcall CloseHandle(void *handle)
{
    NTSTATUS status = NtClose(handle);
    if (NT_SUCCESS(status)) {
        return TRUE;
    }
    XapiSetLastNTError(status);
    return FALSE;
}
