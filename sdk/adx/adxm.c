// ADXM worker threads, SVM locking and synchronization with the idle thread

#include <cri_adxt.h>
#include <d3d8.h>
#include <excpt.h>
#include <winbase.h>
#include <xboxkrnl.h>
#include "adx/adxm.h"
#include "adx/compiler.h"
#include "adx/svm.h"
#include "adx/adxm/text.inc"

typedef void (*AdxmIdleFunc)(void *obj);

// count of ADXM_SetupThrd calls minus ADXM_ShutdownThrd calls. an outermost
// set-up that fails doesn't count
// @hack type: adxm_setup_count uses volatile int rather than int
volatile int adxm_setup_count = 0;

// priorities from the outermost ADXM_SetupThrd call. adxm_main_priority and
// unread_45ebf8 go unused. the latter stores prio->unk_4
int adxm_border_priority = 0;
int unread_45ebf8 = 0;
int adxm_vsync_priority = 0;
int adxm_fs_priority = 0;
int adxm_main_priority = 0;
// @hack type: volatile int for adxm_mwidle_priority instead of int
volatile int adxm_mwidle_priority = 0;

// calls to adxm_lock minus calls to adxm_unlock. nothing reads it
// @hack type: adxm_lock_count is volatile instead of a plain int
volatile int adxm_lock_count = 0;

// set by adxm_goto_mwidle_border, and cleared by the idle thread after its
// next pass. a border that times out leaves it set
volatile int adxm_border_wait = 0;

// pass counts for the vertical-blank and idle threads. nothing reads them
// @hack type: adxm_vsync_count and adxm_mwidle_count are both volatile, not
// plain ints
volatile int adxm_vsync_count = 0;
volatile int adxm_mwidle_count = 0;

// callback that the vertical-blank thread calls after each pass, and the idle
// thread before it sleeps, with adxm_idle_object. nothing sets it
// @hack type: adxm_idle_func is volatile instead of a plain pointer
volatile AdxmIdleFunc adxm_idle_func = 0;
void *adxm_idle_object = 0;

// cleared by the outermost ADXM_SetupThrd, and used by nothing else
int unread_45ec2c = 0;
int unread_45ec30 = 0;

// each thread runs while its quit flag is 0, and sets its done flag as it
// ends. nothing reads a done flag
volatile int adxm_vsync_quit = 0;
// @hack type: adxm_vsync_quit and adxm_vsync_done use volatile int, not int
volatile int adxm_vsync_done = 0;
volatile int adxm_fs_quit = 0;
// @hack type: declare adxm_fs_quit and adxm_fs_done volatile instead
// of plain int
volatile int adxm_fs_done = 0;
volatile int adxm_mwidle_quit = 0;
// @hack type: adxm_mwidle_quit and adxm_mwidle_done are volatile int
// instead of int
volatile int adxm_mwidle_done = 0;

AdxmCreateThreadFunc adxm_create_thread = 0;

// thread handles and ids
// @hack type: volatile instead of a plain pointer
void *volatile adxm_mwidle_thread;
// SVM's lock
RTL_CRITICAL_SECTION adxm_section;
// @hack type: declare adxm_vsync_thread as void *volatile instead of void *
void *volatile adxm_vsync_thread;
unsigned long adxm_fs_thread_id;
unsigned long adxm_vsync_thread_id;
unsigned long adxm_mwidle_thread_id;
// @hack type: both pointers are volatile. neither needs the qualifier
void *volatile adxm_main_thread;
void *volatile adxm_fs_thread;

void adxm_lock(void *obj)
{
    __try {
        EnterCriticalSection(&adxm_section);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        SVM_CallErr1(LOCK_FAILED_TEXT);
    }
    adxm_lock_count++;
}

void adxm_unlock(void *obj)
{
    adxm_lock_count--;
    __try {
        LeaveCriticalSection(&adxm_section);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        SVM_CallErr1(UNLOCK_FAILED_TEXT);
    }
}

int adxm_test_and_set(int *flag)
{
    long old = _InterlockedExchange((long *)flag, 1);
    return old == 0;
}

// the tries adxm_goto_mwidle_border makes before it reports a timeout
#define BORDER_TRIES 3000000

// wait until the idle thread ends its pass and clears adxm_border_wait. each
// try raises the thread to adxm_border_priority and wakes it
void adxm_goto_mwidle_border(void *obj)
{
    int i;
    adxm_border_wait = 1;
    for (i = 0; i < BORDER_TRIES; i++) {
        SetThreadPriority(adxm_mwidle_thread, adxm_border_priority);
        ResumeThread(adxm_mwidle_thread);
        if (adxm_border_wait == 0) {
            break;
        }
    }
    if (i == BORDER_TRIES) {
        SVM_CallErr1(BORDER_TIMEOUT_TEXT);
    }
    SetThreadPriority(adxm_mwidle_thread, adxm_mwidle_priority);
}

// the idle thread sleeps once a pass has nothing more to do, or once
// adxm_goto_mwidle_border waits for it. the vertical-blank thread wakes it
// at each blank, and adxm_goto_mwidle_border at each try
unsigned long __stdcall adxm_mwidle_thread_proc(void *parameter)
{
    while (adxm_mwidle_quit == 0) {
        adxm_mwidle_count++;
        if (SVM_ExecSvrMwIdle() == 0 || adxm_border_wait == 1) {
            if (adxm_border_wait == 1) {
                adxm_border_wait = 0;
                SetThreadPriority(adxm_mwidle_thread, adxm_mwidle_priority);
            }
            if (adxm_idle_func != 0) {
                adxm_idle_func(adxm_idle_object);
            }
            SuspendThread(adxm_mwidle_thread);
        }
    }
    adxm_mwidle_done = 1;
    return 0;
}

int adxm_is_setup(void)
{
    return adxm_setup_count != 0;
}

int adxm_exec_main(void)
{
    return adxm_run_servers();
}

void adxm_wait_vsync(void)
{
    D3DDevice_BlockUntilVerticalBlank();
}

// maximum number of waits per thread at shutdown and timeout in ms per wait
#define DESTROY_WAITS 30
#define DESTROY_WAIT_MS 1000

// close the threads and return the negative count of threads that failed to
// stop
static int adxm_destroy_thrd(void)
{
    int result = 0;
    int i;
    if (adxm_vsync_thread != 0) {
        // @hack redundant: this loop and the next two set the quit flag on
        // every try. once before each loop is enough
        for (i = 0; i < DESTROY_WAITS; i++) {
            adxm_vsync_quit = 1;
            SetThreadPriority(adxm_vsync_thread, THREAD_PRIORITY_HIGHEST);
            ResumeThread(adxm_vsync_thread);
            if (WaitForSingleObject(adxm_vsync_thread, DESTROY_WAIT_MS) !=
                WAIT_TIMEOUT) {
                break;
            }
        }
        if (i == DESTROY_WAITS) {
            SVM_CallErr1(DESTROY_VSYNC_TIMEOUT_TEXT);
            result--;
        }
        adxm_vsync_done = 0;
        // @bug logic: all three quit flags clear even if the waits time out.
        // any thread still running can continue until the next outermost
        // ADXM_ShutdownThrd
        adxm_vsync_quit = 0;
        CloseHandle(adxm_vsync_thread);
    }
    if (adxm_fs_thread != 0) {
        for (i = 0; i < DESTROY_WAITS; i++) {
            adxm_fs_quit = 1;
            SetThreadPriority(adxm_fs_thread, THREAD_PRIORITY_HIGHEST);
            ResumeThread(adxm_fs_thread);
            if (WaitForSingleObject(adxm_fs_thread, DESTROY_WAIT_MS) !=
                WAIT_TIMEOUT) {
                break;
            }
        }
        if (i == DESTROY_WAITS) {
            SVM_CallErr1(DESTROY_FS_TIMEOUT_TEXT);
            result--;
        }
        adxm_fs_done = 0;
        adxm_fs_quit = 0;
        // @bug memory: adxm_fs_thread and adxm_mwidle_thread still hold the
        // handles this function closes. if a later adxm_create_thrd fails
        // before replacing one, this function uses that closed handle
        CloseHandle(adxm_fs_thread);
    }
    if (adxm_mwidle_thread != 0) {
        for (i = 0; i < DESTROY_WAITS; i++) {
            adxm_mwidle_quit = 1;
            SetThreadPriority(adxm_mwidle_thread, THREAD_PRIORITY_HIGHEST);
            ResumeThread(adxm_mwidle_thread);
            if (WaitForSingleObject(adxm_mwidle_thread, DESTROY_WAIT_MS) !=
                WAIT_TIMEOUT) {
                break;
            }
        }
        if (i == DESTROY_WAITS) {
            SVM_CallErr1(DESTROY_MWIDLE_TIMEOUT_TEXT);
            result--;
        }
        adxm_mwidle_done = 0;
        adxm_mwidle_quit = 0;
        CloseHandle(adxm_mwidle_thread);
    }
    return result;
}

// return zero on success or the negative count of failed calls
static int adxm_set_priorities(void)
{
    int result = 0;
    if (!SetThreadPriority(adxm_vsync_thread, adxm_vsync_priority)) {
        SVM_CallErr1(PRIORITY_VSYNC_FAILED_TEXT);
        result--;
    }
    if (!SetThreadPriority(adxm_fs_thread, adxm_fs_priority)) {
        SVM_CallErr1(PRIORITY_FS_FAILED_TEXT);
        result--;
    }
    if (!SetThreadPriority(adxm_mwidle_thread, adxm_mwidle_priority)) {
        SVM_CallErr1(PRIORITY_MWIDLE_FAILED_TEXT);
        result--;
    }
    if (!SetThreadPriorityBoost(adxm_vsync_thread, TRUE)) {
        SVM_CallErr1(BOOST_VSYNC_FAILED_TEXT);
        result--;
    }
    if (!SetThreadPriorityBoost(adxm_fs_thread, TRUE)) {
        SVM_CallErr1(BOOST_FS_FAILED_TEXT);
        result--;
    }
    if (!SetThreadPriorityBoost(adxm_mwidle_thread, TRUE)) {
        SVM_CallErr1(BOOST_MWIDLE_FAILED_TEXT);
        result--;
    }
    if (!SetThreadPriorityBoost(adxm_main_thread, TRUE)) {
        SVM_CallErr1(BOOST_MAIN_FAILED_TEXT);
        result--;
    }
    return result;
}

unsigned long __stdcall adxm_vsync_thread_proc(void *parameter)
{
    while (adxm_vsync_quit == 0) {
        D3DDevice_BlockUntilVerticalBlank();
        SwitchToThread();
        adxm_vsync_count++;
        SVM_Lock();
        SVM_ExecSvrVsync();
        SVM_Unlock();
        ResumeThread(adxm_mwidle_thread);
        if (adxm_idle_func != 0) {
            adxm_idle_func(adxm_idle_object);
        }
    }
    adxm_vsync_done = 1;
    return 0;
}

unsigned long __stdcall adxm_fs_thread_proc(void *parameter)
{
    while (adxm_fs_quit == 0) {
        D3DDevice_BlockUntilVerticalBlank();
        SwitchToThread();
        SVM_ExecSvrFs();
    }
    adxm_fs_done = 1;
    return 0;
}

void ADXM_ShutdownThrd(void)
{
    // @bug logic: a failed ADXM_SetupThrd isn't counted, and doesn't say so.
    // a shut-down that answers it takes the count to -1, and the next
    // ADXM_SetupThrd then only brings it back to 0
    if (--adxm_setup_count == 0) {
        adxm_destroy_thrd();
        SVM_Finish();
        __try {
            DeleteCriticalSection(&adxm_section);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            SVM_CallErr1(DELETE_SECTION_FAILED_TEXT);
        }
    }
}

#define THREAD_STACK_SIZE 0x3000 // in bytes

// create three suspended threads. return -1 on failure. a null
// adxm_create_thread skips creation and returns zero
static int adxm_create_thrd(void)
{
    if (adxm_create_thread != 0) {
        adxm_vsync_thread =
            adxm_create_thread(0, THREAD_STACK_SIZE, adxm_vsync_thread_proc, 0,
                               CREATE_SUSPENDED, &adxm_vsync_thread_id);
        if (adxm_vsync_thread == 0) {
            SVM_CallErr1(CREATE_VSYNC_FAILED_TEXT);
            return -1;
        }
        adxm_fs_thread =
            adxm_create_thread(0, THREAD_STACK_SIZE, adxm_fs_thread_proc, 0,
                               CREATE_SUSPENDED, &adxm_fs_thread_id);
        if (adxm_fs_thread == 0) {
            SVM_CallErr1(CREATE_FS_FAILED_TEXT);
            return -1;
        }
        adxm_mwidle_thread =
            adxm_create_thread(0, THREAD_STACK_SIZE, adxm_mwidle_thread_proc, 0,
                               CREATE_SUSPENDED, &adxm_mwidle_thread_id);
        if (adxm_mwidle_thread == 0) {
            SVM_CallErr1(CREATE_MWIDLE_FAILED_TEXT);
            return -1;
        }
        adxm_main_thread = GetCurrentThread();
        // @hack redundant: the test of a handle that is never null
        if (adxm_main_thread == 0) {
            SVM_CallErr1(CURRENT_THREAD_FAILED_TEXT);
            return -1;
        }
    }
    return 0;
}

void ADXM_SetupThrd(AdxmThreadPriorities *prio)
{
    if (adxm_setup_count == 0) {
        unread_45ec2c = 0;
        unread_45ec30 = 0;
        adxm_vsync_quit = 0;
        adxm_vsync_done = 0;
        adxm_mwidle_quit = 0;
        adxm_mwidle_done = 0;
        adxm_vsync_count = 0;
        __try {
            InitializeCriticalSection(&adxm_section);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            SVM_CallErr1(INIT_SECTION_FAILED_TEXT);
        }
        SVM_Init();
        SVM_SetCbLock(adxm_lock, 0);
        SVM_SetCbUnlock(adxm_unlock, 0);
        SVM_SetCbTestAndSet(adxm_test_and_set);
        if (prio == 0) {
            // @hack spelling: this branch writes adxm_main_priority first. the
            // other follows field order
            adxm_main_priority = 0;
            adxm_border_priority = THREAD_PRIORITY_TIME_CRITICAL;
            unread_45ebf8 = 2;
            adxm_vsync_priority = THREAD_PRIORITY_ABOVE_NORMAL;
            adxm_fs_priority = THREAD_PRIORITY_ABOVE_NORMAL;
            adxm_mwidle_priority = THREAD_PRIORITY_LOWEST;
        } else {
            adxm_border_priority = prio->border_priority;
            unread_45ebf8 = prio->unk_4;
            adxm_vsync_priority = prio->vsync_priority;
            adxm_fs_priority = prio->fs_priority;
            adxm_main_priority = prio->main_priority;
            adxm_mwidle_priority = prio->mwidle_priority;
        }
        if (adxm_create_thrd() < 0) {
            adxm_destroy_thrd();
            SVM_Finish();
            return;
        }
        if (adxm_set_priorities() < 0) {
            adxm_destroy_thrd();
            SVM_Finish();
            return;
        }
        ResumeThread(adxm_vsync_thread);
        ResumeThread(adxm_fs_thread);
        ResumeThread(adxm_mwidle_thread);
        SVM_SetCbBdr(SVM_SVTYPE_MWIDLE, adxm_goto_mwidle_border, 0);
    }
    adxm_setup_count++;
}
