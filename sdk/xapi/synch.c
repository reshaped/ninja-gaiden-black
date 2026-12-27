// Win32 events, waits and sleeps implemented through the kernel

#include <limits.h>
#include <winbase.h>
#include <windef.h>
#include <winerror.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include "xapi/error.h"
#include "xapi/format.h"

void *__stdcall CreateEventA(void *security, BOOL manual_reset,
                             BOOL initial_state, const char *name)
{
    OBJECT_ATTRIBUTES attributes;
    STRING object_name;
    OBJECT_ATTRIBUTES *attributes_used;
    void *handle;
    NTSTATUS status;

    if (name) {
        attributes_used =
            XapiFormatObjectAttributes(&attributes, &object_name, name);
    } else {
        attributes_used = 0;
    }
    status = NtCreateEvent(
        &handle, attributes_used,
        manual_reset ? NotificationEvent : SynchronizationEvent, initial_state);
    if (NT_SUCCESS(status)) {
        if (status == STATUS_OBJECT_NAME_EXISTS) {
            SetLastError(ERROR_ALREADY_EXISTS);
        } else {
            SetLastError(ERROR_SUCCESS);
        }
        return handle;
    }
    XapiSetLastNTError(status);
    return 0;
}

BOOL __stdcall SetEvent(void *event)
{
    NTSTATUS status = NtSetEvent(event, 0);
    if (NT_SUCCESS(status)) {
        return TRUE;
    }
    XapiSetLastNTError(status);
    return FALSE;
}

unsigned long __stdcall
WaitForSingleObjectEx(void *handle, unsigned long milliseconds, BOOL alertable)
{
    LARGE_INTEGER time;
    LARGE_INTEGER *timeout;
    NTSTATUS status;

    timeout = XapiFormatTimeOut(&time, milliseconds);
    // an alert without an APC restarts the wait with its full timeout
    do {
        status = NtWaitForSingleObjectEx(handle, UserMode, alertable, timeout);
        if (!NT_SUCCESS(status)) {
            XapiSetLastNTError(status);
            return WAIT_FAILED;
        }
    } while (alertable && status == STATUS_ALERTED);
    return status; // successful status codes equal their WAIT_* values
}

// what SleepEx returns when an APC ended the sleep
#define WAIT_IO_COMPLETION 0xc0

unsigned long __stdcall SleepEx(unsigned long milliseconds, BOOL alertable)
{
    LARGE_INTEGER time;
    LARGE_INTEGER *interval;
    NTSTATUS status;

    interval = XapiFormatTimeOut(&time, milliseconds);
    // the kernel requires a finite delay. map INFINITE to the longest interval
    if (!interval) {
        time.QuadPart = _I64_MIN;
        interval = &time;
    }
    do {
        status = KeDelayExecutionThread(UserMode, alertable, interval);
    } while (alertable && status == STATUS_ALERTED);
    return status == STATUS_USER_APC ? WAIT_IO_COMPLETION : 0;
}

unsigned long __stdcall WaitForSingleObject(void *handle,
                                            unsigned long milliseconds)
{
    return WaitForSingleObjectEx(handle, milliseconds, FALSE);
}

void __stdcall Sleep(unsigned long milliseconds)
{
    SleepEx(milliseconds, FALSE);
}
