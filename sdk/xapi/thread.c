// Win32 thread creation and unhandled exception processing

#include <excpt.h>
#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <winnt.h>
#include <xbox.h>
#include <xboxkrnl.h>
#include "xapi/debug.h"
#include "xapi/error.h"
#include "xapi/image.h"
#include "xapi/tls.h"
#include "xboxkrnl/rtl.h"
#include "xboxkrnl/thread.h"
#include "xboxkrnl/types.h"

// the kernel's THREAD_PRIORITY_TIME_CRITICAL, or THREAD_PRIORITY_IDLE when
// negated
#define KERNEL_PRIORITY_LIMIT 16

// guards XapiThreadNotifyRoutineList
RTL_CRITICAL_SECTION XapiThreadNotifyRoutineLock = {
    SynchronizationEvent,
    0,
    sizeof(KEVENT) / sizeof(long),
    0,
    0,
    {&XapiThreadNotifyRoutineLock.WaitListHead,
     &XapiThreadNotifyRoutineLock.WaitListHead},
    -1,
    0,
    0};

// the XTHREAD_NOTIFICATIONs, linked by Reserved in the order registered
LIST_ENTRY XapiThreadNotifyRoutineList = {&XapiThreadNotifyRoutineList,
                                          &XapiThreadNotifyRoutineList};

LPTOP_LEVEL_EXCEPTION_FILTER XapiCurrentTopLevelFilter;

unsigned long XapiTlsSize;

// tell the registered routines that the calling thread starts, or that it ends
// when create is FALSE
void XapiCallThreadNotifyRoutines(BOOL create)
{
    LIST_ENTRY *entry;
    XTHREAD_NOTIFICATION *notification;

    RtlEnterCriticalSection(&XapiThreadNotifyRoutineLock);
    entry = XapiThreadNotifyRoutineList.Flink;
    while (entry != &XapiThreadNotifyRoutineList) {
        notification = CONTAINING_RECORD(entry, XTHREAD_NOTIFICATION, Reserved);
        entry = entry->Flink; // the routine may remove its own entry
        notification->pfnNotifyRoutine(create);
    }
    RtlLeaveCriticalSection(&XapiThreadNotifyRoutineLock);
}

BOOL __stdcall SetThreadPriority(void *thread, int priority)
{
    KTHREAD *object;
    NTSTATUS status =
        ObReferenceObjectByHandle(thread, PsThreadObjectType, (void **)&object);
    if (NT_SUCCESS(status)) {
        if (priority == THREAD_PRIORITY_TIME_CRITICAL) {
            priority = KERNEL_PRIORITY_LIMIT;
        } else if (priority == THREAD_PRIORITY_IDLE) {
            priority = -KERNEL_PRIORITY_LIMIT;
        }
        KeSetBasePriorityThread(object, priority);
        ObfDereferenceObject(object);
        return TRUE;
    }
    XapiSetLastNTError(status);
    return FALSE;
}

int __stdcall GetThreadPriority(void *thread)
{
    KTHREAD *object;
    int priority;
    NTSTATUS status =
        ObReferenceObjectByHandle(thread, PsThreadObjectType, (void **)&object);
    if (NT_SUCCESS(status)) {
        priority = KeQueryBasePriorityThread(object);
        if (priority == KERNEL_PRIORITY_LIMIT) {
            priority = THREAD_PRIORITY_TIME_CRITICAL;
        } else if (priority == -KERNEL_PRIORITY_LIMIT) {
            priority = THREAD_PRIORITY_IDLE;
        }
        ObfDereferenceObject(object);
        return priority;
    }
    XapiSetLastNTError(status);
    return THREAD_PRIORITY_ERROR_RETURN;
}

BOOL __stdcall SetThreadPriorityBoost(void *thread, BOOL disable)
{
    KTHREAD *object;
    NTSTATUS status =
        ObReferenceObjectByHandle(thread, PsThreadObjectType, (void **)&object);
    if (NT_SUCCESS(status)) {
        KeSetDisableBoostThread(object, disable != FALSE);
        ObfDereferenceObject(object);
        return TRUE;
    }
    XapiSetLastNTError(status);
    return FALSE;
}

#define SUSPEND_COUNT_FAILED 0xffffffff

unsigned long __stdcall SuspendThread(void *thread)
{
    unsigned long count;
    NTSTATUS status = NtSuspendThread(thread, &count);
    if (!NT_SUCCESS(status)) {
        XapiSetLastNTError(status);
        return SUSPEND_COUNT_FAILED;
    }
    return count;
}

unsigned long __stdcall ResumeThread(void *thread)
{
    unsigned long count;
    NTSTATUS status = NtResumeThread(thread, &count);
    if (!NT_SUCCESS(status)) {
        XapiSetLastNTError(status);
        return SUSPEND_COUNT_FAILED;
    }
    return count;
}

void __stdcall RaiseException(unsigned long code, unsigned long flags,
                              unsigned long count,
                              const unsigned long *arguments)
{
    EXCEPTION_RECORD record;

    record.ExceptionCode = code;
    record.ExceptionRecord = 0;
    record.ExceptionFlags = flags & EXCEPTION_NONCONTINUABLE;
    record.ExceptionAddress = (void *)RaiseException;
    if (arguments) {
        if (count > EXCEPTION_MAXIMUM_PARAMETERS) {
            count = EXCEPTION_MAXIMUM_PARAMETERS;
        }
        record.NumberParameters = count;
        // @hack redundant: memcpy needs no test of count around it
        if (count) {
            memcpy(record.ExceptionInformation, arguments,
                   count * sizeof(unsigned long));
        }
    } else {
        record.NumberParameters = 0;
    }
    RtlRaiseException(&record);
}

BOOL __stdcall SwitchToThread(void)
{
    return NtYieldExecution() != STATUS_NO_YIELD_PERFORMED;
}

void __stdcall ExitThread(unsigned long exit_code)
{
    XapiCallThreadNotifyRoutines(FALSE);
    PsTerminateSystemThread(exit_code);
}

BOOL __stdcall GetExitCodeThread(void *thread, unsigned long *exit_code)
{
    KTHREAD *object;
    NTSTATUS status =
        ObReferenceObjectByHandle(thread, PsThreadObjectType, (void **)&object);
    if (NT_SUCCESS(status)) {
        *exit_code = object->Signaled ? object->ExitStatus : STILL_ACTIVE;
        ObfDereferenceObject(object);
        return TRUE;
    }
    XapiSetLastNTError(status);
    return FALSE;
}

LPTOP_LEVEL_EXCEPTION_FILTER __stdcall
SetUnhandledExceptionFilter(LPTOP_LEVEL_EXCEPTION_FILTER filter)
{
    LPTOP_LEVEL_EXCEPTION_FILTER previous = XapiCurrentTopLevelFilter;
    XapiCurrentTopLevelFilter = filter;
    return previous;
}

void __stdcall XRegisterThreadNotifyRoutine(XTHREAD_NOTIFICATION *notification,
                                            BOOL do_register)
{
    RtlEnterCriticalSection(&XapiThreadNotifyRoutineLock);
    if (do_register) {
        InsertTailList(&XapiThreadNotifyRoutineList, &notification->Reserved);
    } else {
        RemoveEntryList(&notification->Reserved);
    }
    RtlLeaveCriticalSection(&XapiThreadNotifyRoutineLock);
}

long __stdcall UnhandledExceptionFilter(EXCEPTION_POINTERS *exception)
{
    DebugMonitor *monitor = KeGetCurrentPrcb()->DebugMonitorData;

    // @hack spelling: the conditional and comparison with 0 express !monitor ||
    // !monitor->notify(...)
    if ((monitor ? monitor->notify(DEBUG_MONITOR_UNHANDLED_EXCEPTION, 0) : 0) ==
            0 &&
        XapiCurrentTopLevelFilter &&
        XapiCurrentTopLevelFilter(exception) == EXCEPTION_CONTINUE_EXECUTION) {
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

// where CreateThread's threads begin
void __stdcall XapiThreadStartup(LPTHREAD_START_ROUTINE start, void *parameter)
{
    KTHREAD *thread;
    void **tls;
    unsigned long size;
    unsigned long exit_code;

    // the filter never returns EXCEPTION_EXECUTE_HANDLER, so the empty handler
    // never runs with exit_code unset
    __try {
        thread = KeGetCurrentThread();
        tls = (void **)thread->TlsData + 1;
        tls[-1] = tls; // where _tls_index points
        size = _tls_used.EndAddressOfRawData - _tls_used.StartAddressOfRawData;
        memcpy(tls, (void *)_tls_used.StartAddressOfRawData, size);
        if (_tls_used.SizeOfZeroFill) {
            memset((char *)tls + size, 0, _tls_used.SizeOfZeroFill);
        }
        XapiCallThreadNotifyRoutines(TRUE);
        exit_code = start(parameter);
        XapiCallThreadNotifyRoutines(FALSE);
    } __except (UnhandledExceptionFilter(GetExceptionInformation())) {
    }
    PsTerminateSystemThread(exit_code);
}

void *__stdcall CreateThread(void *attributes, unsigned long stack_size,
                             LPTHREAD_START_ROUTINE start, void *parameter,
                             unsigned long flags, unsigned long *thread_id)
{
    void *handle;
    NTSTATUS status;

    if (!stack_size) {
        stack_size = XeImageHeader()->stack_commit;
    }
    status = PsCreateSystemThreadEx(
        &handle, 0, stack_size, XapiTlsSize, thread_id, start, parameter,
        (flags & CREATE_SUSPENDED) != 0, FALSE, XapiThreadStartup);
    // @bug logic: only XAPI threads report a creation failure. other callers
    // receive handle even if PsCreateSystemThreadEx left it unset
    if (!NT_SUCCESS(status) && XapiIsXapiThread()) {
        XapiSetLastNTError(status);
        return 0;
    }
    return handle;
}

unsigned long __stdcall GetCurrentThreadId(void)
{
    return KeGetCurrentThread()->UniqueThread;
}
