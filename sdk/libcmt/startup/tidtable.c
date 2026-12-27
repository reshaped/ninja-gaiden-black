#include <stdlib.h>
#include <winbase.h>
#include <xbox.h>
#include <xboxkrnl.h>
#include "libcmt/internal.h"
#include "libcmt/mtdll.h"

void _initptd(_tiddata *ptd);

threadmbcinfostruct *__ptmbcinfo;

// the calling thread's data, or null. the threads without TLS data share
// thread_data_without_tls
__declspec(thread) _tiddata *thread_data;
_tiddata *thread_data_without_tls;

XTHREAD_NOTIFICATION thread_notification = {0};

// the kernel's bug check for a call made at too high an IRQL
#define IRQL_NOT_LESS_OR_EQUAL 0xa

static __forceinline _tiddata **thread_data_slot(void)
{
    if (KeGetCurrentIrql() >= DISPATCH_LEVEL) {
        KeBugCheck(IRQL_NOT_LESS_OR_EQUAL);
    }
    return KeGetCurrentThread()->TlsData ? &thread_data
                                         : &thread_data_without_tls;
}

_tiddata *_getptd(void)
{
    _tiddata **slot = thread_data_slot();
    _tiddata *ptd = *slot;

    if (ptd == 0) {
        ptd = calloc(1, sizeof(_tiddata));
        if (ptd != 0) {
            *slot = ptd;
            _initptd(ptd);
            ptd->thread_id = GetCurrentThreadId();
            ptd->thread_handle = (unsigned long)-1;
        } else {
            _amsg_exit(_RT_THREAD);
        }
    }

    return ptd;
}

void __stdcall _freefls(void *data)
{
    _tiddata *ptd = data;
    threadmbcinfostruct *mbcinfo;

    if (ptd != 0) {
        if (ptd->errmsg) {
            free(ptd->errmsg);
        }
        if (ptd->namebuf0) {
            free(ptd->namebuf0);
        }
        if (ptd->namebuf1) {
            free(ptd->namebuf1);
        }
        if (ptd->asctimebuf) {
            free(ptd->asctimebuf);
        }
        if (ptd->gmtimebuf) {
            free(ptd->gmtimebuf);
        }
        if (ptd->cvtbuf) {
            free(ptd->cvtbuf);
        }
        if (ptd->exception_actions != _XcptActTab) {
            free(ptd->exception_actions);
        }

        _lock(_MB_CP_LOCK);
        __try {
            mbcinfo = ptd->mbcinfo;
            if (mbcinfo && --mbcinfo->refcount == 0 && mbcinfo != __ptmbcinfo) {
                free(mbcinfo);
            }
        } __finally {
            _unlock(_MB_CP_LOCK);
        }

        free(ptd);
    }
}

void _freeptd(_tiddata *ptd)
{
    _tiddata **slot = thread_data_slot();

    _freefls(ptd ? ptd : *slot);
    *slot = 0;
}

int _mtinit(void)
{
    _tiddata *ptd;

    if (!_mtinitlocks()) {
        _mtdeletelocks();
        return 0;
    }

    ptd = calloc(1, sizeof(_tiddata));
    thread_data = ptd;
    // @bug logic: the inverted test calls _initptd only when calloc fails, so
    // it writes through null. on success the first thread keeps seed 0 and a
    // null exception_actions pointer. _getptd initializes other threads with
    // seed 1 and _XcptActTab
    if (ptd == 0) {
        _initptd(ptd);
    }
    ptd->thread_id = GetCurrentThreadId();
    ptd->thread_handle = (unsigned long)-1;

    thread_notification.pfnNotifyRoutine = _mtxthreadnotification;
    XRegisterThreadNotifyRoutine(&thread_notification, TRUE);

    return 0;
}

void _initptd(_tiddata *ptd)
{
    ptd->exception_actions = _XcptActTab;
    ptd->seed = 1;
}
