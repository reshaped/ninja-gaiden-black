// CRI middleware server manager

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "adx/mwerr.h"
#include "adx/svm.h"
#include "adx/svm/text.inc"

// the one type of lock. the outermost SVM_Unlock checks that it releases the
// type that the outermost SVM_Lock took
#define LOCK_TYPE 1

SvmTestAndSetFunc svm_test_and_set_func = 0;

SvmCallback svm_lock_callback = {0};

SvmCallback svm_unlock_callback = {0};

int unread_45f314[2] = {0};

SvmServer svm_servers[SVM_SVTYPE_MAX][SVM_SVR_MAX] = {0};

int unread_45f560[2] = {0};

SvmErrorCallback svm_error_callback = {0};

SvmCallback svm_border_callbacks[SVM_BDR_MAX] = {0};

// @hack type: volatile int; a plain int is enough
volatile int svm_init_count = 0;

// @hack type: declare both volatile, not plain int
volatile int svm_lock_depth = 0;
volatile int svm_lock_type = 0; // LOCK_TYPE, or 0 while the lock is free

// 1 while a server of the type runs. nothing reads it
// @hack type: volatile elements instead of plain ints
volatile int svm_running[SVM_SVTYPE_MAX];

char svm_error_text[SVM_ERROR_TEXT_LEN];

// the passes over each type's servers. nothing reads them
// @hack type: volatile counters, not plain ints
volatile int svm_run_counts[SVM_SVTYPE_MAX];

void SVM_Lock(void)
{
    if (svm_lock_callback.func != 0) {
        svm_lock_callback.func(svm_lock_callback.obj);
        if (svm_lock_depth == 0) {
            svm_lock_type = LOCK_TYPE;
        }
        svm_lock_depth++;
    }
}

void SVM_CallErrFmt(const char *format, ...)
{
    va_list args;
    memset(svm_error_text, 0, sizeof(svm_error_text));
    va_start(args, format);
    vsprintf(svm_error_text, format, args);
    va_end(args);
    if (svm_error_callback.func != 0) {
        svm_error_callback.func(svm_error_callback.obj, svm_error_text);
    }
}

void SVM_CallErr1(const char *msg)
{
    strncpy(svm_error_text, msg, sizeof(svm_error_text) - 1);
    if (svm_error_callback.func != 0) {
        svm_error_callback.func(svm_error_callback.obj, svm_error_text);
    }
}

static int svm_set_cb_svr(int svtype, SvmServerFunc func, void *obj,
                          const char *name)
{
    int id;
    if (svtype < 0 || svtype >= SVM_SVTYPE_MAX) {
        // @bug logic: the report blames SVM_SetCbSvrId
        SVM_CallErr1(SET_CB_SVR_SVTYPE_RANGE_TEXT);
        return -1;
    }
    for (id = 0; id < SVM_SVR_MAX; id++) {
        SvmServer *server = &svm_servers[svtype][id];
        if (server->func == 0) {
            server->func = func;
            server->obj = obj;
            if (name != 0) {
                server->name = name;
            } else {
                server->name = DEFAULT_NAME_TEXT;
            }
            break;
        }
    }
    if (id == SVM_SVR_MAX) {
        SVM_CallErr1(SET_CB_SVR_FULL_TEXT);
        return -1;
    }
    return id;
}

static void svm_del_cb_svr(int svtype, int id)
{
    if (id < 0 || id >= SVM_SVR_MAX) {
        SVM_CallErr1(DEL_CB_SVR_ID_RANGE_TEXT);
        return;
    }
    if (svtype < 0 || svtype >= SVM_SVTYPE_MAX) {
        // @bug logic: the report blames SVM_SetCbSvrId
        SVM_CallErr1(DEL_CB_SVR_SVTYPE_RANGE_TEXT);
        return;
    }
    svm_servers[svtype][id].func = 0;
    svm_servers[svtype][id].obj = 0;
    svm_servers[svtype][id].name = 0;
}

static void svm_set_cb_svr_id(int svtype, int id, SvmServerFunc func, void *obj,
                              const char *name)
{
    SvmServer *server;
    if (id < 0 || id >= SVM_SVR_MAX) {
        SVM_CallErr1(SET_CB_SVR_ID_ID_RANGE_TEXT);
        return;
    }
    if (svtype < 0 || svtype >= SVM_SVTYPE_MAX) {
        SVM_CallErr1(SET_CB_SVR_ID_SVTYPE_RANGE_TEXT);
        return;
    }
    server = &svm_servers[svtype][id];
    if (server->func != 0) {
        SVM_CallErr1(SET_CB_SVR_ID_REPLACED_TEXT);
    }
    server->func = func;
    server->obj = obj;
    if (name != 0) {
        server->name = name;
    } else {
        server->name = DEFAULT_NAME_TEXT;
    }
}

void SVM_GotoSvrBorder(int border)
{
    if (svm_border_callbacks[border].func != 0) {
        svm_border_callbacks[border].func(svm_border_callbacks[border].obj);
    }
}

void SVM_SetCbLock(SvmCallbackFunc func, void *obj)
{
    svm_lock_callback.func = func;
    svm_lock_callback.obj = obj;
}

void SVM_SetCbUnlock(SvmCallbackFunc func, void *obj)
{
    svm_unlock_callback.func = func;
    svm_unlock_callback.obj = obj;
}

int svm_exec_svr(int svtype)
{
    int result = 0;
    int id;
    // @hack spelling: advance server alongside id and read func and obj before
    // the test instead of using svm_servers[svtype][id]
    SvmServer *server = svm_servers[svtype];
    for (id = 0; id < SVM_SVR_MAX; id++, server++) {
        SvmServerFunc func = server->func;
        void *obj = server->obj;
        if (func != 0) {
            svm_running[svtype] = 1;
            result |= func(obj);
            svm_running[svtype] = 0;
        }
    }
    svm_run_counts[svtype]++;
    return result;
}

int SVM_ExecSvrType0(void)
{
    return svm_exec_svr(0);
}

int SVM_ExecSvrType1(void)
{
    return svm_exec_svr(1);
}

int SVM_ExecSvrVsync(void)
{
    return svm_exec_svr(SVM_SVTYPE_VSYNC);
}

int SVM_ExecSvrType3(void)
{
    return svm_exec_svr(3);
}

int SVM_ExecSvrFs(void)
{
    return svm_exec_svr(SVM_SVTYPE_FS);
}

int SVM_ExecSvrMain(void)
{
    return svm_exec_svr(SVM_SVTYPE_MAIN);
}

int SVM_ExecSvrMwIdle(void)
{
    return svm_exec_svr(SVM_SVTYPE_MWIDLE);
}

int SVM_ExecSvrUsrIdle(void)
{
    return svm_exec_svr(SVM_SVTYPE_USRIDLE);
}

static void svm_reset(void)
{
    int i;
    memset((void *)svm_running, 0, sizeof(svm_running));
    memset(&svm_lock_callback, 0, sizeof(svm_lock_callback));
    memset(&svm_unlock_callback, 0, sizeof(svm_unlock_callback));
    memset(unread_45f560, 0, sizeof(unread_45f560));
    memset(unread_45f314, 0, sizeof(unread_45f314));
    // @bug logic: SVM_SVR_MAX where SVM_SVTYPE_MAX was meant. the counts of the
    // two idle types outlive the reset
    for (i = 0; i < SVM_SVR_MAX; i++) {
        svm_run_counts[i] = 0;
    }
    svm_test_and_set_func = 0;
}

void SVM_Init(void)
{
    if (svm_init_count == 0) {
        svm_reset();
    }
    svm_init_count++;
}

void SVM_Finish(void)
{
    if (--svm_init_count == 0) {
        svm_reset();
        memset(&svm_error_callback, 0, sizeof(svm_error_callback));
    }
}

int SVM_SetCbTestAndSet(SvmTestAndSetFunc func)
{
    if (svm_test_and_set_func != 0) {
        return 0;
    }
    svm_test_and_set_func = func;
    return 1;
}

void SVM_Unlock(void)
{
    if (svm_unlock_callback.func != 0) {
        if (--svm_lock_depth == 0) {
            if (svm_lock_type != LOCK_TYPE) {
                SVM_CallErrFmt(UNLOCK_TYPE_MISMATCH_TEXT, svm_lock_type,
                               LOCK_TYPE);
            }
            svm_lock_type = 0;
        }
        svm_unlock_callback.func(svm_unlock_callback.obj);
    }
}

int SVM_SetCbSvr(int svtype, SvmServerFunc func, void *obj, const char *name)
{
    int id;
    SVM_Lock();
    id = svm_set_cb_svr(svtype, func, obj, name);
    SVM_Unlock();
    return id;
}

void SVM_DelCbSvr(int svtype, int id)
{
    SVM_Lock();
    svm_del_cb_svr(svtype, id);
    SVM_Unlock();
}

void SVM_SetCbSvrId(int svtype, int id, SvmServerFunc func, void *obj,
                    const char *name)
{
    SVM_Lock();
    svm_set_cb_svr_id(svtype, id, func, obj, name);
    SVM_Unlock();
}

void SVM_SetCbBdr(int border, SvmCallbackFunc func, void *obj)
{
    SVM_Lock();
    svm_border_callbacks[border].func = func;
    svm_border_callbacks[border].obj = obj;
    SVM_Unlock();
}

void SVM_EntryErrFunc(MW_ERRFN func, void *obj)
{
    SVM_Lock();
    svm_error_callback.func = func;
    svm_error_callback.obj = obj;
    SVM_Unlock();
}

int SVM_TestAndSet(int *flag)
{
    int was_clear;
    if (svm_test_and_set_func != 0) {
        return svm_test_and_set_func(flag);
    }
    SVM_Lock();
    was_clear = *flag != 1;
    *flag = 1;
    SVM_Unlock();
    return was_clear;
}
