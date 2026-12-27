// scope guards for the library lock, DISPATCH_LEVEL and the floating-point
// state of the code a DPC interrupted
#ifndef DSOUND_GUARD_H
#define DSOUND_GUARD_H
#include <windef.h>
#include <winerror.h>
#include <xboxkrnl.h>

// the library's lock, which the title's calls hold while they run
extern RTL_CRITICAL_SECTION dsound_lock;

// TRUE once the system has begun to shut down. the title's calls then fail
extern BOOL dsound_stopped;

// enter dsound_lock, and return TRUE. above PASSIVE_LEVEL, where a thread can't
// wait, it returns FALSE without the lock
BOOL dsound_lock_enter_if_passive(void);

// dsound_lock for a scope, or nothing above PASSIVE_LEVEL
class AutoLock
{
    BOOL m_fLocked;

  public:
    // @hack type: narrow the BOOL to BOOLEAN and widen it back to BOOL.
    // m_fLocked can take the return value directly
    AutoLock()
    {
        m_fLocked = (BOOLEAN)dsound_lock_enter_if_passive();
    }
    ~AutoLock()
    {
        if (m_fLocked) {
            RtlLeaveCriticalSection(&dsound_lock);
        }
    }
};

// begin a method that the title calls: hold dsound_lock to the method's end.
// once dsound_stopped is set, the method returns E_FAIL instead, or nothing
// from ENTER_EXTERNAL_VOID_METHOD
#define ENTER_EXTERNAL_METHOD()                                                \
    AutoLock lock;                                                             \
    if (dsound_stopped)                                                        \
    return E_FAIL
#define ENTER_EXTERNAL_VOID_METHOD()                                           \
    AutoLock lock;                                                             \
    if (dsound_stopped)                                                        \
    return

// Raise saves the current interrupt level and switches to DISPATCH_LEVEL. Lower
// restores the saved level. raising twice loses the original level. lowering
// twice has no additional effect
class Irql
{
  public:
    KIRQL m_irql; // the level to go back to, while m_fRaised
    BOOL m_fRaised;

    Irql()
    {
        m_fRaised = 0;
    }
    void Raise();
    void Lower();
};

// DISPATCH_LEVEL for a scope
class AutoIrql : public Irql
{
  public:
    AutoIrql()
    {
        Raise();
    }
    ~AutoIrql()
    {
        Lower();
    }
};

// return the kernel word at fs:0x58. it is not 0 while a DPC runs
// @asm operand: load the word into eax and test it there. a test using
// __readfsdword compares the word in memory
inline ULONG dpc_routine_active(void)
{
#ifdef NGB_ARM64
    return 0; // the port has no deferred calls
#else
    // clang-format off
    __asm mov eax, fs:[0x58]
    // clang-format on
#endif
}

// the floating-point state saved for a scope while a DPC runs, so that the
// scope may use floats. scopes nest, and share one saved state
class AutoFpState
{
  public:
    AutoFpState()
    {
        Save();
    }
    ~AutoFpState()
    {
        Restore();
    }
    void Save();
    void Restore();
};

#endif
