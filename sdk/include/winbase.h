// XAPI implements Win32 calls on the Xbox kernel. failures set the calling
// thread's last error unless noted
#ifndef WINBASE_H
#define WINBASE_H
#include <windef.h>
#include <winnt.h>
#include <winerror.h>

#define INVALID_HANDLE_VALUE ((void *)-1) // no handle

// for CreateFileA's creation
#define CREATE_NEW 1
#define CREATE_ALWAYS 2 // empties a file that is there
#define OPEN_EXISTING 3
#define OPEN_ALWAYS 4
// empties a file, which must be there. it needs GENERIC_WRITE
#define TRUNCATE_EXISTING 5

// for CreateFileA's flags, with a new file's FILE_ATTRIBUTE_ bits
#define FILE_FLAG_WRITE_THROUGH 0x80000000
#define FILE_FLAG_OVERLAPPED 0x40000000
#define FILE_FLAG_NO_BUFFERING 0x20000000
#define FILE_FLAG_RANDOM_ACCESS 0x10000000
#define FILE_FLAG_SEQUENTIAL_SCAN 0x08000000
#define FILE_FLAG_DELETE_ON_CLOSE 0x04000000
#define FILE_FLAG_BACKUP_SEMANTICS 0x02000000

// for SetFilePointer's method
#define FILE_BEGIN 0
#define FILE_CURRENT 1
#define FILE_END 2

// GetFileSize and SetFilePointer return 0xffffffff on failure. if the low 32
// bits of a valid size or position equal 0xffffffff, the call returns that
// value and sets the last error to ERROR_SUCCESS
#define INVALID_FILE_SIZE 0xffffffff
#define INVALID_SET_FILE_POINTER 0xffffffff

#define CREATE_SUSPENDED 0x4 // for CreateThread's flags

#define THREAD_PRIORITY_LOWEST (-2)
#define THREAD_PRIORITY_ABOVE_NORMAL 1
#define THREAD_PRIORITY_HIGHEST 2
#define THREAD_PRIORITY_TIME_CRITICAL 15
#define THREAD_PRIORITY_IDLE (-15)
#define THREAD_PRIORITY_ERROR_RETURN 0x7fffffff // a failure

#define STILL_ACTIVE 0x103 // exit code while a thread is running

#define INFINITE 0xffffffff // a wait without end
#define WAIT_OBJECT_0 0
#define WAIT_TIMEOUT 0x102
#define WAIT_FAILED 0xffffffff

#define LMEM_ZEROINIT 0x40 // for LocalAlloc's flags

// a time in 100 ns units from the start of 1601, in UTC
typedef struct FILETIME {
    unsigned long dwLowDateTime;
    unsigned long dwHighDateTime;
} FILETIME;

typedef struct SYSTEMTIME {
    unsigned short wYear;
    unsigned short wMonth; // 1 for January
    unsigned short wDayOfWeek; // 0 for Sunday
    unsigned short wDay; // 1 to 31
    unsigned short wHour;
    unsigned short wMinute;
    unsigned short wSecond;
    unsigned short wMilliseconds;
} SYSTEMTIME;

// a read or write its caller doesn't wait for. it must outlive the request
typedef struct OVERLAPPED {
    unsigned long Internal; // its status, STATUS_PENDING while it runs
    unsigned long InternalHigh; // the bytes moved, once it has ended
    unsigned long Offset; // where in the file to start, in bytes
    unsigned long OffsetHigh;
    void *hEvent; // signaled when the request ends, or null
} OVERLAPPED;

typedef struct WIN32_FIND_DATAA {
    unsigned long dwFileAttributes; // FILE_ATTRIBUTE_ bits
    FILETIME ftCreationTime;
    FILETIME ftLastAccessTime;
    FILETIME ftLastWriteTime;
    unsigned long nFileSizeHigh;
    unsigned long nFileSizeLow;
    unsigned long dwReserved0;
    unsigned long dwReserved1;
    char cFileName[MAX_PATH]; // the name without its directory
    char cAlternateFileName[14]; // always empty
} WIN32_FIND_DATAA;

// returns the thread's exit code
typedef unsigned long(__stdcall *LPTHREAD_START_ROUTINE)(void *parameter);

// returning from this routine stops the console
typedef void(__stdcall *LPFIBER_START_ROUTINE)(void *parameter);

// returns EXCEPTION_CONTINUE_EXECUTION or EXCEPTION_CONTINUE_SEARCH
typedef long(__stdcall *LPTOP_LEVEL_EXCEPTION_FILTER)(
    EXCEPTION_POINTERS *exception);

#define GetCurrentThread() ((void *)-2)

#define InitializeCriticalSection(section) RtlInitializeCriticalSection(section)
#define EnterCriticalSection(section) RtlEnterCriticalSection(section)
#define LeaveCriticalSection(section) RtlLeaveCriticalSection(section)
#define DeleteCriticalSection(section) // nothing to free

#ifdef __cplusplus
extern "C" {
#endif

// these need a thread that CreateThread or XAPI's startup began
unsigned long __stdcall GetLastError(void);
void __stdcall SetLastError(unsigned long error);

// open or create a file, by its path from a drive's root. without
// FILE_FLAG_OVERLAPPED each read and write of it waits, and without
// FILE_FLAG_BACKUP_SEMANTICS name can't be a directory. it returns a handle for
// CloseHandle, or INVALID_HANDLE_VALUE. security and template_file are not
// read
void *__stdcall CreateFileA(const char *name, unsigned long access,
                            unsigned long share, void *security,
                            unsigned long creation, unsigned long flags,
                            void *template_file);
// read from the file's position, and wait. read must not be null. the end of
// the file returns TRUE, with *read 0.
//
// with overlapped, read from its offset instead. the end of the file then
// returns FALSE with ERROR_HANDLE_EOF. FALSE with ERROR_IO_PENDING means that
// the read runs on, for GetOverlappedResult
BOOL __stdcall ReadFile(void *file, void *buffer, unsigned long length,
                        unsigned long *read, OVERLAPPED *overlapped);
// as ReadFile
BOOL __stdcall WriteFile(void *file, const void *buffer, unsigned long length,
                         unsigned long *written, OVERLAPPED *overlapped);
// report the byte count even if the request failed. for a pending request, wait
// == TRUE blocks until completion. wait == FALSE returns FALSE with
// ERROR_IO_INCOMPLETE
BOOL __stdcall GetOverlappedResult(void *file, OVERLAPPED *overlapped,
                                   unsigned long *transferred, BOOL wait);
// return the low 32 bits of the new position. if supplied, *distance_high
// provides the high 32 bits of the distance and receives the high 32 bits of
// the position. positions before the start fail, as do positions at or above 4
// GB without distance_high
unsigned long __stdcall SetFilePointer(void *file, long distance,
                                       long *distance_high,
                                       unsigned long method);
BOOL __stdcall SetFilePointerEx(void *file, LARGE_INTEGER distance,
                                LARGE_INTEGER *new_position,
                                unsigned long method);
// set the file length to the current position
BOOL __stdcall SetEndOfFile(void *file);
BOOL __stdcall FlushFileBuffers(void *file);
BOOL __stdcall GetFileSizeEx(void *file, LARGE_INTEGER *size);
// return the low half of the file's size, and put the high half in *size_high,
// unless that is null
unsigned long __stdcall GetFileSize(void *file, unsigned long *size_high);
BOOL __stdcall DeleteFileA(const char *name);
// security is not read
BOOL __stdcall CreateDirectoryA(const char *name, void *security);
// the directory must be empty
BOOL __stdcall RemoveDirectoryA(const char *name);
// find the first file that a path's last part matches, where "*.*" matches
// every name. it returns a handle for FindNextFileA and CloseHandle, or
// INVALID_HANDLE_VALUE
void *__stdcall FindFirstFileA(const char *name, WIN32_FIND_DATAA *data);
// return FALSE with ERROR_NO_MORE_FILES after the last
BOOL __stdcall FindNextFileA(void *handle, WIN32_FIND_DATAA *data);
// any of the three results may be null
BOOL __stdcall GetDiskFreeSpaceExA(const char *directory,
                                   ULARGE_INTEGER *free_to_caller,
                                   ULARGE_INTEGER *total,
                                   ULARGE_INTEGER *total_free);

// start a thread with a copy of thread-local data. zero stack_size selects the
// size in the image header. close the returned handle with CloseHandle. failure
// returns null unless the caller lacks thread-local data, in which case the
// result is undefined. thread_id is optional. attributes is ignored
void *__stdcall CreateThread(void *attributes, unsigned long stack_size,
                             LPTHREAD_START_ROUTINE start, void *parameter,
                             unsigned long flags, unsigned long *thread_id);
// end the calling thread. the routines that XRegisterThreadNotifyRoutine
// registered are told first
__declspec(noreturn) void __stdcall ExitThread(unsigned long exit_code);
BOOL __stdcall GetExitCodeThread(void *thread, unsigned long *exit_code);
unsigned long __stdcall GetCurrentThreadId(void);
BOOL __stdcall SetThreadPriority(void *thread, int priority);
int __stdcall GetThreadPriority(void *thread);
BOOL __stdcall SetThreadPriorityBoost(void *thread, BOOL disable);
// return the previous suspend count or 0xffffffff on failure
unsigned long __stdcall SuspendThread(void *thread);
unsigned long __stdcall ResumeThread(void *thread);
// return FALSE if no other thread is ready
BOOL __stdcall SwitchToThread(void);

BOOL __stdcall CloseHandle(void *handle);
// make an event, or open the one of that name and set ERROR_ALREADY_EXISTS. it
// returns null where it fails. name may be null, and security is not read
void *__stdcall CreateEventA(void *security, BOOL manual_reset,
                             BOOL initial_state, const char *name);
BOOL __stdcall SetEvent(void *event);
unsigned long __stdcall WaitForSingleObject(void *handle,
                                            unsigned long milliseconds);
void __stdcall Sleep(unsigned long milliseconds);

// create a fiber that runs start(parameter) on its first switch. stack_size
// defaults to the image header value for zero and has a minimum of 0x3000.
// return null on allocation failure
void *__stdcall CreateFiber(unsigned long stack_size,
                            LPFIBER_START_ROUTINE start, void *parameter);
// free a fiber created by CreateFiber. the fiber must be stopped
void __stdcall DeleteFiber(void *fiber);
// run fiber, and return once another switches back. the calling thread must be
// a fiber itself
void __stdcall SwitchToFiber(void *fiber);
// make the calling thread a fiber, and return it
void *__stdcall ConvertThreadToFiber(void *parameter);

// in UTC
void __stdcall GetSystemTime(SYSTEMTIME *time);
// in the time zone of the console's settings
void __stdcall GetLocalTime(SYSTEMTIME *time);
void __stdcall GetSystemTimeAsFileTime(FILETIME *time);
// return the milliseconds since the console started
unsigned long __stdcall GetTickCount(void);
BOOL __stdcall FileTimeToSystemTime(const FILETIME *file_time,
                                    SYSTEMTIME *time);
// wDayOfWeek is not read
BOOL __stdcall SystemTimeToFileTime(const SYSTEMTIME *time,
                                    FILETIME *file_time);
BOOL __stdcall QueryPerformanceCounter(LARGE_INTEGER *counter);
// CPU frequency in hertz (733,333,333)
BOOL __stdcall QueryPerformanceFrequency(LARGE_INTEGER *frequency);

// zero maximum_size allows growth. return null on failure
void *__stdcall HeapCreate(unsigned long options, unsigned long initial_size,
                           unsigned long maximum_size);
BOOL __stdcall HeapDestroy(void *heap);
// failure returns FALSE without setting the last error
BOOL __stdcall HeapFree(void *heap, unsigned long flags, void *block);
// return the heap of LocalAlloc, LocalFree and XMemAllocDefault
void *__stdcall GetProcessHeap(void);
// allocation failure returns null without setting the last error
void *__stdcall LocalAlloc(unsigned int flags, unsigned int size);
// return null on success or block on failure without setting the last error
void *__stdcall LocalFree(void *block);

// raise code with up to 15 arguments
void __stdcall RaiseException(unsigned long code, unsigned long flags,
                              unsigned long count,
                              const unsigned long *arguments);
// return the filter set before, or null
LPTOP_LEVEL_EXCEPTION_FILTER __stdcall
SetUnhandledExceptionFilter(LPTOP_LEVEL_EXCEPTION_FILTER filter);
// return EXCEPTION_CONTINUE_EXECUTION if the registered filter returns that
// value. otherwise return EXCEPTION_CONTINUE_SEARCH. skip the filter if the
// debugger handles the exception
long __stdcall UnhandledExceptionFilter(EXCEPTION_POINTERS *exception);

// a string call that faults sets no last error

// return -1, 0 or 1 as a sorts before, with or after b, by the low byte of each
// character. a null string sorts first
int __stdcall lstrcmpW(const WCHAR *a, const WCHAR *b);
// return the destination pointer or null on a string access fault
WCHAR *__stdcall lstrcpyW(WCHAR *to, const WCHAR *from);
// copy up to length - 1 characters and append a null. a zero length writes
// nothing. return the destination pointer or null on a string access fault
char *__stdcall lstrcpynA(char *to, const char *from, int length);
// return 0 for a null s, and for one that faults
int __stdcall lstrlenA(const char *s);

void __stdcall DebugBreak(void);
void __stdcall OutputDebugStringA(const char *output);
// return TRUE if the bytes are unreadable. a zero size returns FALSE
BOOL __stdcall IsBadReadPtr(const void *pointer, unsigned int size);
BOOL __stdcall IsBadWritePtr(void *pointer, unsigned int size);
BOOL __stdcall IsBadCodePtr(FARPROC function);

// compute number * numerator / denominator, rounding ties away from zero.
// overflow and division by zero return -1 without setting the last error
int __stdcall MulDiv(int number, int numerator, int denominator);

#ifdef __cplusplus
}
#endif

#ifdef NGB_ARM64
LONG InterlockedIncrement(LONG volatile *Addend);
LONG InterlockedDecrement(LONG volatile *Addend);
LONG InterlockedExchange(LONG volatile *Target, LONG Value);
LONG InterlockedCompareExchange(LONG volatile *Destination, LONG Exchange,
                                LONG Comperand);
#else
// the console has one processor, so none of these locks the bus

// @asm opcode: xadd without a lock prefix, which no intrinsic makes
__inline LONG InterlockedIncrement(LONG volatile *Addend)
{
    // clang-format off
    __asm {
        mov eax, 1
        mov ecx, Addend
        xadd [ecx], eax
        inc eax
    }
    // clang-format on
}

// @asm opcode: xadd without a lock prefix, which no intrinsic makes
__inline LONG InterlockedDecrement(LONG volatile *Addend)
{
    // clang-format off
    __asm {
        mov eax, -1
        mov ecx, Addend
        xadd [ecx], eax
        dec eax
    }
    // clang-format on
}

// return what *Target held
// @asm opcode: cmpxchg without a lock prefix, which no intrinsic makes
__inline LONG InterlockedExchange(LONG volatile *Target, LONG Value)
{
    // clang-format off
    __asm {
        mov edx, Value
        mov ecx, Target
        mov eax, [ecx]
    retry:
        cmpxchg [ecx], edx
        jne retry
    }
    // clang-format on
}

// return the old value of *Destination, and store Exchange there only if that
// value equals Comperand
// @asm opcode: cmpxchg without a lock prefix, which no intrinsic makes
__inline LONG InterlockedCompareExchange(LONG volatile *Destination,
                                         LONG Exchange, LONG Comperand)
{
    // clang-format off
    __asm {
        mov eax, Comperand
        mov ecx, Destination
        mov edx, Exchange
        cmpxchg [ecx], edx
    }
    // clang-format on
}

#endif
#endif
