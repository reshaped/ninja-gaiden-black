// kernel strings, critical sections, exceptions and calendar time
#ifndef XBOXKRNL_RTL_H
#define XBOXKRNL_RTL_H
#include <winnt.h>
#include <xboxkrnl.h>

struct UNICODE_STRING;

// recursive lock. each acquisition by the owner needs a corresponding release
typedef struct RTL_CRITICAL_SECTION {
    // the fields from Type to WaitListHead are an event's header. the threads
    // that want the lock wait on that event
    unsigned char Type;
    unsigned char Absolute;
    unsigned char Size;
    unsigned char Inserted;
    long SignalState;
    LIST_ENTRY WaitListHead;
    long LockCount; // -1 while it is free
    long RecursionCount;
    void *OwningThread;
} RTL_CRITICAL_SECTION;

#define EXCEPTION_MAXIMUM_PARAMETERS 15

typedef struct EXCEPTION_RECORD {
    unsigned long ExceptionCode;
    unsigned long ExceptionFlags;
    // the exception being handled as this one was raised, or null
    struct EXCEPTION_RECORD *ExceptionRecord;
    void *ExceptionAddress;
    // how many of ExceptionInformation are set
    unsigned long NumberParameters;
    unsigned long ExceptionInformation[EXCEPTION_MAXIMUM_PARAMETERS];
} EXCEPTION_RECORD;

typedef struct TIME_FIELDS {
    short Year;
    short Month;
    short Day;
    short Hour;
    short Minute;
    short Second;
    short Milliseconds;
    short Weekday; // 0 for Sunday
} TIME_FIELDS;

#ifdef __cplusplus
extern "C" {
#endif

// point string at source, which isn't copied and must outlast it
__declspec(dllimport) void __stdcall RtlInitAnsiString(STRING *string,
                                                       const char *source);
// allocate is TRUE to allocate the buffer, and FALSE to fill the caller's
__declspec(dllimport) NTSTATUS __stdcall
RtlAnsiStringToUnicodeString(struct UNICODE_STRING *destination, STRING *source,
                             BOOLEAN allocate);
__declspec(dllimport) BOOLEAN __stdcall
RtlEqualString(const STRING *a, const STRING *b, BOOLEAN case_insensitive);
// return the bytes from source to the first 32-bit word that isn't pattern, or
// length when every word is
__declspec(dllimport) ULONG __stdcall
RtlCompareMemoryUlong(void *source, ULONG length, ULONG pattern);
// return the Win32 error that status stands for
__declspec(dllimport) ULONG __stdcall RtlNtStatusToDosError(NTSTATUS status);

__declspec(dllimport) void __stdcall
RtlInitializeCriticalSection(RTL_CRITICAL_SECTION *section);
__declspec(dllimport) void __stdcall
RtlEnterCriticalSection(RTL_CRITICAL_SECTION *section);
__declspec(dllimport) void __stdcall
RtlLeaveCriticalSection(RTL_CRITICAL_SECTION *section);

__declspec(dllimport) void __stdcall
RtlRaiseException(EXCEPTION_RECORD *record);
// unwind every exception registration newer than target_frame
void __stdcall RtlUnwind(void *target_frame, void *target_ip,
                         EXCEPTION_RECORD *record, void *return_value);

// a time is in 100 ns units since 1601. RtlTimeFieldsToTime returns FALSE
// when fields is no real date
__declspec(dllimport) BOOLEAN __stdcall
RtlTimeFieldsToTime(TIME_FIELDS *fields, LARGE_INTEGER *time);
__declspec(dllimport) void __stdcall
RtlTimeToTimeFields(const LARGE_INTEGER *time, TIME_FIELDS *fields);

#ifdef __cplusplus
}
#endif

#endif
