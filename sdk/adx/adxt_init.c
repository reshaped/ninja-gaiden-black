// Xbox ADX setup, ADXT startup and shutdown, and playback from AFS partitions

#include <cri_adxf.h>
#include <cri_adxt.h>
#include <cri_lsc.h>
#include <sj.h>
#include <string.h>
#include <winbase.h>
#include "adx/adx_crs.h"
#include "adx/adxerr.h"
#include "adx/adxm.h"
#include "adx/adxrna.h"
#include "adx/adxsjd.h"
#include "adx/adxstm.h"
#include "adx/adxt.h"
#include "adx/cvfs.h"
#include "adx/mfci.h"
#include "adx/mwrna.h"
#include "adx/mwsnd.h"
#include "adx/sj.h"
#include "adx/svm.h"
#include "adx/wxci.h"
#include "adx/adxt_init/text.inc"
#include "adx/adxt_init/values.inc"

#define TSVR_ID 1 // adxt_exec_tsvr's, among SVM's vertical blank servers

const char adxt_build_text[73] = {
#include "adx/adxt_init/adxt_build_text.inc"
};

// nothing reads these three
char adxt_obj_mark[] = ADXT_OBJ_MARK_TEXT;
int adxt_vsync_svr_flag = VSYNC_SVR_ON;
const char *adxt_build = 0; // adxt_build_text, once ADXT_Init has run

int adxt_init_cnt = 0;
int adxt_main_thrd_id = 0; // adxt_exec_main_thrd's, from SVM
int adxt_center_pan = 0;
int adxt_fssvr_id = 0; // adxt_exec_fssvr's, from SVM
int adxt_vsync_cnt = 0;

static void adx_report_error(void *obj, const char *msg)
{
    ADXERR_CallErrFunc1(msg);
}

static void adx_report_file_error(void *obj, const char *msg, void *handle)
{
    ADXERR_CallErrFunc1(msg);
}

void adx_setup_file_system(const char **params)
{
    // @hack redundant: a call of adxxb_get_version whose text nothing reads
    adxxb_get_version();
    cvFsEntryErrFunc(adx_report_file_error, 0);
    cvFsAddDev(MFCI_DEVICE_TEXT, mfCiGetInterface, 0);
    wxCiInit();
    cvFsAddDev(WXCI_DEVICE_TEXT, wxCiGetInterface, 0);
    cvFsSetDefDev(WXCI_DEVICE_TEXT);
    // @hack spelling: call wxCiSetRootDir in each arm instead of calling it
    // once with params != 0 ? *params : 0
    if (params != 0) {
        wxCiSetRootDir(*params);
    } else {
        wxCiSetRootDir(0);
    }
    adx_fic_enter();
}

void adx_shutdown_file_system(void)
{
    adx_fic_leave();
    cvFsFinish();
    wxCiFinish();
}

void adx_setup_sound(void *obj)
{
    mwRnaSetupSnd(0, obj);
}

// ADXT's servers. a 0 tells SVM that nothing is left to do
static int adxt_exec_main_thrd(void *obj)
{
    adxt_exec_lsc_svr();
    return 0;
}

static int adxt_exec_tsvr(void *obj)
{
    ADXT_ExecServer();
    return 0;
}

static int adxt_exec_fssvr(void *obj)
{
    ADXT_ExecFsSvr();
    return 0;
}

void ADXT_Init(void)
{
    adxt_build = adxt_build_text;
    if (adxt_init_cnt == 0) {
        mwsnd_enter();
        sj_lock();
        SJUNI_Init();
        SJRBF_Init();
        SJMEM_Init();
        ADXERR_Init();
        ADXSTM_Init();
        ADXSJD_Init();
        ADXF_Init();
        ADXRNA_Init();
        LSC_Init();
        SVM_Init();
        ADXRNA_EntryErrFunc(adx_report_error, 0);
        LSC_EntryErrFunc(adx_report_error, 0);
        memset(adxt_obj, 0, sizeof(adxt_obj));
        SVM_SetCbSvrId(SVM_SVTYPE_VSYNC, TSVR_ID, adxt_exec_tsvr, 0,
                       EXEC_TSVR_NAME_TEXT);
        adxt_fssvr_id = SVM_SetCbSvr(SVM_SVTYPE_FS, adxt_exec_fssvr, 0,
                                     EXEC_FSSVR_NAME_TEXT);
        adxt_main_thrd_id = SVM_SetCbSvr(SVM_SVTYPE_MAIN, adxt_exec_main_thrd,
                                         0, EXEC_MAIN_THRD_NAME_TEXT);
        adxt_vsync_cnt = 0;
        adxt_center_pan = 0;
        ADXT_SetDefSvrFreq(ADXT_DEF_SVRFREQ);
        sj_unlock();
    }
    adxt_init_cnt++;
}

void ADXT_Finish(void)
{
    int i;
    if (--adxt_init_cnt != 0) {
        return;
    }
    ADXT_DestroyAll();
    ADXRNA_Finish();
    ADXF_Finish();
    ADXSTM_Finish();
    LSC_Finish();
    sj_lock();
    SVM_DelCbSvr(SVM_SVTYPE_VSYNC, TSVR_ID);
    SVM_DelCbSvr(SVM_SVTYPE_FS, adxt_fssvr_id);
    SVM_DelCbSvr(SVM_SVTYPE_MAIN, adxt_main_thrd_id);
    SVM_Finish();
    ADXSJD_Finish();
    ADXERR_Init();
    SJMEM_Finish();
    SJRBF_Finish();
    SJUNI_Finish();
    sj_unlock();
    mwsnd_leave();
    for (i = 0; i < ADXT_MAX_OBJ; i++) {
        ADX_TALK *adxt = &adxt_obj[i];
        // @bug logic: a player the game left in use is never reported, since
        // ADXT_DestroyAll above has freed it
        if (adxt->used != 0) {
            SVM_CallErr1(FINISH_ACTIVE_TEXT);
            ADXT_Destroy(adxt);
        }
    }
}

static void adxt_StartAfs(ADX_TALK *adxt, int ptid, int flid)
{
    void *dir;
    int ofst;
    int fnsct;
    char ids[16];
    if (adxt == 0) {
        ADXERR_CallErrFunc1(START_AFS_NULL_TEXT);
        return;
    }
    ADXT_Stop(adxt);
    if (ADXF_GetFnameRangeEx(ptid, flid, adxt->afs_fname, &dir, &ofst,
                             &fnsct) != ADXF_ERR_OK) {
        return;
    }
    // @hack redundant: ADXT_Create gives every player a stream
    if (adxt->stm == 0) {
        ADXERR_ItoA2(ptid, flid, ids, sizeof(ids));
        ADXERR_CallErrFunc2(START_AFS_NULL_STM_TEXT, ids);
        adxt->ercode = ADXT_ERR_SHRTBUF;
        adxt->stat = ADXT_STAT_ERROR;
        return;
    }
    adxt->fname = adxt->afs_fname;
    adxt->dir = dir;
    adxt->ofst = ofst;
    adxt->fnsct = fnsct;
    adxt->stat = ADXT_STAT_DECINFO;
    adxt->open_req = 1;
    adxt->pmode = ADXT_PMODE_AFS;
    ADXT_SetLnkSw(adxt, 0);
}

void ADXT_StartAfs(ADX_TALK *adxt, int ptid, int flid)
{
    ADXCRS_Lock();
    adxt_StartAfs(adxt, ptid, flid);
    ADXCRS_Unlock();
}

static void *adx_create_thread(void *attributes, unsigned long stack_size,
                               LPTHREAD_START_ROUTINE start, void *parameter,
                               unsigned long flags, unsigned long *id)
{
    return CreateThread(attributes, stack_size, start, parameter, flags, id);
}

void adx_setup_threads(AdxmThreadPriorities *prio)
{
    adxm_create_thread = adx_create_thread;
    ADXM_SetupThrd(prio);
}
