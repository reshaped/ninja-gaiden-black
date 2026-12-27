// completion status for asynchronous reads and writes

#include <winbase.h>
#include <windef.h>
#include <winerror.h>
#include "xapi/error.h"
#include "xboxkrnl/types.h"

BOOL __stdcall GetOverlappedResult(void *file, OVERLAPPED *overlapped,
                                   unsigned long *transferred, BOOL wait)
{
    unsigned long result;

    if (overlapped->Internal == STATUS_PENDING) {
        if (wait) {
            result = WaitForSingleObject(
                overlapped->hEvent ? overlapped->hEvent : file, INFINITE);
        } else {
            result = WAIT_TIMEOUT;
        }
        if (result == WAIT_TIMEOUT) {
            SetLastError(ERROR_IO_INCOMPLETE);
            return FALSE;
        }
        if (result != WAIT_OBJECT_0) {
            return FALSE; // the failed wait has set the last error
        }
    }
    *transferred = overlapped->InternalHigh;
    if (NT_SUCCESS(overlapped->Internal)) {
        return TRUE;
    }
    XapiSetLastNTError(overlapped->Internal);
    return FALSE;
}
