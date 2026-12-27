// per-thread error codes and XAPI variables in thread-local storage order

#include <winbase.h>
#include "xapi/error.h"
#include "xapi/fiber.h"
#include "xapi/tls.h"
#include "xboxkrnl/rtl.h"
#include "xboxkrnl/types.h"

// @hack link: 8 unread bytes, which put the thread-locals after them at their
// places in a thread's storage
__declspec(thread) void *pad_tls[2];

__declspec(thread) XapiFiber *XapiCurrentFiber;

__declspec(thread) XapiFiber XapiThreadFiber;

__declspec(thread) unsigned long XapiLastError;

unsigned long __stdcall GetLastError(void)
{
    // @hack redundant: a test whose result nothing reads
    (void)XapiIsXapiThread();
    return XapiLastError;
}

void __stdcall SetLastError(unsigned long error)
{
    // @hack redundant: as in GetLastError
    (void)XapiIsXapiThread();
    XapiLastError = error;
}

unsigned long __stdcall XapiSetLastNTError(NTSTATUS status)
{
    unsigned long error = RtlNtStatusToDosError(status);
    SetLastError(error);
    return error;
}
