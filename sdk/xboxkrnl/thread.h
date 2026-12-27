// kernel threads, priorities, floating-point state and waitable objects
#ifndef XBOXKRNL_THREAD_H
#define XBOXKRNL_THREAD_H
#include <winnt.h>
#include <xboxkrnl.h>

struct DebugMonitor;

typedef struct KTHREAD {
    unsigned char unk_0[4];
    unsigned char Signaled; // not 0 once the thread has ended
    unsigned char unk_5[23];
    void *StackBase;
    unsigned char unk_20[8];
    void *TlsData;
    unsigned char unk_2c[244];
    long ExitStatus;
    unsigned char unk_124[8];
    unsigned long UniqueThread; // its id
} KTHREAD;

// the processor's control block
typedef struct KPRCB {
    unsigned char unk_0[28];
    unsigned long DebugDpcTime;
    unsigned char unk_20[556];
    // an XnDebugNic, the debug monitor's network adapter, which xnet sends and
    // receives through. it is null without one
    void *DmEnetFunc;
    struct DebugMonitor *DebugMonitorData; // null without a debug monitor
} KPRCB;

#ifdef __cplusplus
extern "C" {
#endif

#ifdef NGB_ARM64
KPRCB *KeGetCurrentPrcb(void);
KTHREAD *KeGetCurrentThread(void);
KIRQL KeGetCurrentIrql(void);
#else
// the compiler's intrinsic, which none of its headers declares
unsigned long __readfsdword(unsigned long offset);
#pragma intrinsic(__readfsdword)

// @hack link: KeGetCurrentPrcb is a macro. an inline function here changes the
// code of XnStack::ip_recv_fragment, whose source includes this header but
// never calls the function
#define KeGetCurrentPrcb() ((KPRCB *)__readfsdword(0x20))

// @asm abi: a read through fs. this block keeps the read at the call. the
// compiler moves __readfsdword's read among the loads around it
__inline KTHREAD *KeGetCurrentThread(void)
{
    // clang-format off
    __asm mov eax, fs:[0x28]
    // clang-format on
}

// @asm operand: the byte at fs:0x24, loaded into eax. with __readfsbyte, the
// caller compares the byte in memory
__inline KIRQL KeGetCurrentIrql(void)
{
    // clang-format off
    __asm movzx eax, byte ptr fs:[0x24]
    // clang-format on
}

#endif

// make a thread that runs system_routine(start_routine, start_context). the
// sizes are in bytes. the caller closes *handle, and thread_id may be null. a
// suspended thread starts at NtResumeThread
__declspec(dllimport) NTSTATUS __stdcall
PsCreateSystemThreadEx(void **handle, ULONG extension_size, ULONG stack_size,
                       ULONG tls_size, ULONG *thread_id, void *start_routine,
                       void *start_context, BOOLEAN suspended,
                       BOOLEAN debugger_thread, void *system_routine);
__declspec(dllimport) __declspec(noreturn) void __stdcall
PsTerminateSystemThread(NTSTATUS status);
// the thread runs while its suspend count is 0. *previous_count gets the count
// from before the call
__declspec(dllimport) NTSTATUS __stdcall NtSuspendThread(void *thread,
                                                         ULONG *previous_count);
__declspec(dllimport) NTSTATUS __stdcall NtResumeThread(void *thread,
                                                        ULONG *previous_count);
// it returns STATUS_NO_YIELD_PERFORMED when no other thread is ready
__declspec(dllimport) NTSTATUS __stdcall NtYieldExecution(void);
// a negative interval counts 100 ns units from now
__declspec(dllimport) NTSTATUS __stdcall
KeDelayExecutionThread(KPROCESSOR_MODE mode, BOOLEAN alertable,
                       LARGE_INTEGER *interval);

// a DPC saves the floating-point state before it changes it, and restores it
// after. state is the caller's, 32 bytes
__declspec(dllimport) NTSTATUS __stdcall KeSaveFloatingPointState(void *state);
__declspec(dllimport) NTSTATUS __stdcall
KeRestoreFloatingPointState(void *state);

// a priority is one that SetThreadPriority takes, except that time critical is
// 16 and idle is -16. KeSetBasePriorityThread and KeSetDisableBoostThread
// return the setting they replace
__declspec(dllimport) LONG __stdcall KeSetBasePriorityThread(KTHREAD *thread,
                                                             LONG priority);
__declspec(dllimport) LONG __stdcall KeQueryBasePriorityThread(KTHREAD *thread);
__declspec(dllimport) ULONG __stdcall KeSetDisableBoostThread(KTHREAD *thread,
                                                              ULONG disable);

// the caller closes *handle. null attributes make an event with no name
__declspec(dllimport) NTSTATUS __stdcall
NtCreateEvent(void **handle, OBJECT_ATTRIBUTES *attributes, EVENT_TYPE type,
              BOOLEAN initial_state);
// previous_state may be null
__declspec(dllimport) NTSTATUS __stdcall NtSetEvent(void *handle,
                                                    LONG *previous_state);
// a negative timeout counts 100 ns units from now. a null one waits forever
__declspec(dllimport) NTSTATUS __stdcall
NtWaitForSingleObject(void *handle, BOOLEAN alertable, LARGE_INTEGER *timeout);
__declspec(dllimport) NTSTATUS __stdcall
NtWaitForSingleObjectEx(void *handle, KPROCESSOR_MODE mode, BOOLEAN alertable,
                        LARGE_INTEGER *timeout);

#ifdef __cplusplus
}
#endif

#endif
