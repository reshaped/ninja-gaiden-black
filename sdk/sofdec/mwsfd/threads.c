// SVM scheduling for MWSFD servers

#include "adx/svm.h"
#include "sofdec/mwsfd/library.h"

// each server's place in its type, or -1 for none free. nothing reads them
int mwsfd_svr_idle_id = 0;

int mwsfd_svr_vsync_id = 0;

int mwsfd_svr_main_id = 0;

int unread_45fe38 = 0;

void mwsfd_svr_init(void)
{
    SVM_Init();
    unread_45fe38 = 0;
    mwsfd_svr_vsync_id = 0;
    mwsfd_svr_idle_id = 0;
    mwsfd_svr_main_id = 0;
}

void mwsfd_svr_set_vsync_proc(int id, SvmServerFunc proc, void *object,
                              const char *name)
{
    SVM_SetCbSvrId(SVM_SVTYPE_VSYNC, id, proc, object, name);
    mwsfd_svr_vsync_id = id;
}

void mwsfd_svr_set_idle_proc(SvmServerFunc proc, void *object, const char *name)
{
    mwsfd_svr_idle_id = SVM_SetCbSvr(SVM_SVTYPE_MWIDLE, proc, object, name);
}

void mwsfd_svr_set_main_proc(SvmServerFunc proc, void *object, const char *name)
{
    mwsfd_svr_main_id = SVM_SetCbSvr(SVM_SVTYPE_MAIN, proc, object, name);
}

void mwsfd_svr_goto_idle_border(void)
{
    SVM_GotoSvrBorder(SVM_SVTYPE_MWIDLE);
}
