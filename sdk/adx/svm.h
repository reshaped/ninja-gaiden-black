// CRI server groups, locking and error reporting
#ifndef ADX_SVM_H
#define ADX_SVM_H

#include "adx/mwerr.h"

// the types of server, by what runs them. without ADXM's threads (adx/adxm.h),
// adxm_exec_main runs every type. no server is of type 0, 1, 3 or
// SVM_SVTYPE_USRIDLE
#define SVM_SVTYPE_VSYNC 2 // ADXM's vsync thread, at each vertical blank
#define SVM_SVTYPE_FS 4 // ADXM's file thread, at each vertical blank
#define SVM_SVTYPE_MAIN 5 // the frame loop, through adxm_exec_main
#define SVM_SVTYPE_MWIDLE 6 // ADXM's idle thread
#define SVM_SVTYPE_USRIDLE 7
#define SVM_SVTYPE_MAX 8 // the types

#define SVM_SVR_MAX 6 // the servers of a type
#define SVM_BDR_MAX 12 // the borders that SVM_SetCbBdr takes
#define SVM_ERROR_TEXT_LEN 128 // an error's text, with its terminator

// a server. it returns nonzero while it has more to do
typedef int (*SvmServerFunc)(void *obj);
typedef void (*SvmCallbackFunc)(void *obj);
// sets *flag to 1, and returns 1 if it was 0, or else 0
typedef int (*SvmTestAndSetFunc)(int *flag);

// what the lock, the unlock or a border calls
typedef struct SvmCallback {
    SvmCallbackFunc func; // or null
    void *obj;
} SvmCallback;

typedef struct SvmErrorCallback {
    MW_ERRFN func; // or null
    void *obj;
} SvmErrorCallback;

typedef struct SvmServer {
    SvmServerFunc func; // null while the id is free
    void *obj;
    const char *name; // nothing reads it
} SvmServer;

#ifdef __cplusplus
extern "C" {
#endif

// start and end SVM. the calls nest. the first SVM_Init drops the functions of
// the lock, the unlock and SVM_TestAndSet, so set them after it. the last
// SVM_Finish drops them and the error function. servers and borders stay
void SVM_Init(void);
void SVM_Finish(void);

// take and release SVM's lock. the pairs nest. both do nothing until
// ADXM_SetupThrd gives them their functions
void SVM_Lock(void);
void SVM_Unlock(void);
// set what SVM_Lock and SVM_Unlock call
void SVM_SetCbLock(SvmCallbackFunc func, void *obj);
void SVM_SetCbUnlock(SvmCallbackFunc func, void *obj);
// install the SVM_TestAndSet callback and return 1. if already set, keep the
// existing callback and return 0
int SVM_SetCbTestAndSet(SvmTestAndSetFunc func);
// set *flag to 1, and return 1 if it was 0, or 0 if it was 1 already. only one
// of the threads that call it at once gets the 1. that thread must clear *flag
// when it is done
int SVM_TestAndSet(int *flag);

// have SVM call func, with obj, among the servers of svtype. name may be null.
// it returns the server's id, or -1 after a report when the type has no id
// free
int SVM_SetCbSvr(int svtype, SvmServerFunc func, void *obj, const char *name);
// the same at id, below SVM_SVR_MAX. a server there is reported and replaced
void SVM_SetCbSvrId(int svtype, int id, SvmServerFunc func, void *obj,
                    const char *name);
// remove the server at id. it may still be running when the call returns,
// except for an SVM_SVTYPE_VSYNC server. the ADXM thread runs that type under
// the SVM lock
void SVM_DelCbSvr(int svtype, int id);

// call each server of a type once, in the order of their ids. it returns
// nonzero while one has more to do
int SVM_ExecSvrType0(void);
int SVM_ExecSvrType1(void);
int SVM_ExecSvrVsync(void);
int SVM_ExecSvrType3(void);
int SVM_ExecSvrFs(void);
int SVM_ExecSvrMain(void);
int SVM_ExecSvrMwIdle(void);
int SVM_ExecSvrUsrIdle(void);

// a border marks the end of one pass through a server group. its number equals
// the group type and must be below SVM_BDR_MAX. no bounds check enforces that
// limit

// set what SVM_GotoSvrBorder calls for a border
void SVM_SetCbBdr(int border, SvmCallbackFunc func, void *obj);
// wait for a border through the callback registered by SVM_SetCbBdr. only
// SVM_SVTYPE_MWIDLE has a callback. ADXM_SetupThrd installs it to report a
// timeout if the idle thread takes too long. other types return immediately
void SVM_GotoSvrBorder(int border);

// have func hear each error, with obj. a null func ends the reports
void SVM_EntryErrFunc(MW_ERRFN func, void *obj);
// report msg, cut to SVM_ERROR_TEXT_LEN - 1 characters
void SVM_CallErr1(const char *msg);
// report an error, formatted as printf does it. the text must fit in
// SVM_ERROR_TEXT_LEN bytes, which nothing tests
void SVM_CallErrFmt(const char *format, ...);

#ifdef __cplusplus
}
#endif

#endif
