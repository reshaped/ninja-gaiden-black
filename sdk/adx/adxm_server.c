// adxm_exec_main runs once per frame. its mode selects which SVM servers run

#include "adx/adxm.h"
#include "adx/svm.h"
#include "adx/adxm_server/values.inc"

// the types whose servers a pass runs
#define SERVER_MODE_ALL 1 // every type, in order
#define SERVER_MODE_MAIN 2 // SVM_SVTYPE_MAIN alone
#define SERVER_MODE_IDLE 3 // the two idle types
// SERVER_MODE_MAIN while ADXM's threads are set up, or else SERVER_MODE_ALL
#define SERVER_MODE_THREADS (-1)

// every pass's mode. nothing sets it
int adxm_server_mode = ADXM_SERVER_MODE_INITIAL;

int adxm_run_servers(void)
{
    int mode = adxm_server_mode;
    if (mode == SERVER_MODE_THREADS) {
        mode = adxm_is_setup() == 1 ? SERVER_MODE_MAIN : SERVER_MODE_ALL;
    }
    switch (mode) {
    case SERVER_MODE_ALL:
        SVM_ExecSvrType0();
        SVM_ExecSvrType1();
        SVM_ExecSvrVsync();
        SVM_ExecSvrType3();
        SVM_ExecSvrFs();
        SVM_ExecSvrMain();
        SVM_ExecSvrMwIdle();
        SVM_ExecSvrUsrIdle();
        break;
    case SERVER_MODE_MAIN:
        SVM_ExecSvrMain();
        break;
    case SERVER_MODE_IDLE:
        SVM_ExecSvrMwIdle();
        SVM_ExecSvrUsrIdle();
        break;
    }
    return 0;
}
