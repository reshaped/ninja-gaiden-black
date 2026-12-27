// LSC controller operations under the ADX lock and server updates for all
// controllers

#include <cri_lsc.h>
#include <limits.h>
#include <sj.h>
#include <string.h>
#include "adx/adx_crs.h"
#include "adx/adxstm.h"
#include "adx/lsc.h"
#include "adx/sj.h"
#include "adx/lsc/text.inc"

static void lsc_reset_streams(LSC_OBJ *lsc)
{
    ADXCRS_Lock();
    if (lsc->stat == LSC_STAT_STOP) {
        lsc->wpos = 0;
        lsc->rpos = 0;
        lsc->nstm = 0;
    }
    ADXCRS_Unlock();
}

static int lsc_GetStat(LSC_OBJ *lsc)
{
    if (lsc == 0) {
        LSC_CallErrFunc(GET_STAT_NULL_TEXT);
        return -1;
    }
    return lsc->stat;
}

static int lsc_GetNumStm(LSC_OBJ *lsc)
{
    if (lsc == 0) {
        LSC_CallErrFunc(GET_NUM_STM_NULL_TEXT);
        return -1;
    }
    return lsc->nstm;
}

static void lsc_SetFlowLimit(LSC_OBJ *lsc, int min)
{
    if (lsc == 0) {
        LSC_CallErrFunc(SET_FLOW_LIMIT_NULL_TEXT);
        return;
    }
    if (min < 0 || min > lsc->bsize) {
        LSC_CallErrFunc(SET_FLOW_LIMIT_MIN_TEXT, min);
        return;
    }
    lsc->bufmin = min;
}

static void lsc_Destroy(LSC_OBJ *lsc)
{
    if (lsc != 0) {
        LSC_Stop(lsc);
        // @hack redundant: used cleared before the memset that clears it
        lsc->used = 0;
        memset(lsc, 0, sizeof(*lsc));
    }
}

LSC_STATFN lsc_stat_func = 0;

void *lsc_stat_obj1 = 0;

void *lsc_stat_obj2 = 0;

LSC_OBJ lsc_obj[LSC_OBJ_MAX];

// the first free controller, or null. the caller sets its used
static LSC_OBJ *lsc_Alloc(void)
{
    LSC_OBJ *lsc = 0;
    int i;
    for (i = 0; i < LSC_OBJ_MAX; i++) {
        if (lsc_obj[i].used == 0) {
            lsc = &lsc_obj[i];
            break;
        }
    }
    return lsc;
}

#define FLOW_LIMIT_TENTHS 8 // initial bufmin in tenths of bsize

static LSC_OBJ *lsc_Create(SJ_OBJ *sj)
{
    LSC_OBJ *lsc;
    int state;
    int i;
    if (sj == 0) {
        LSC_CallErrFunc(CREATE_NULL_SJ_TEXT);
        return 0;
    }
    lsc_lock(&state);
    lsc = lsc_Alloc();
    if (lsc == 0) {
        LSC_CallErrFunc(CREATE_NO_OBJ_TEXT);
    } else {
        lsc->sj = sj;
        lsc->stat = LSC_STAT_STOP;
        lsc->bsize = sj->vtbl->GetNumData(sj, SJ_LIN_DATA) +
                     sj->vtbl->GetNumData(sj, SJ_LIN_FREE);
        lsc->bufmin = lsc->bsize * FLOW_LIMIT_TENTHS / 10;
        for (i = 0; i < LSC_STM_MAX; i++) {
            lsc->sinfo[i].stat = LSC_STM_STAT_WAIT;
        }
        lsc->used = 1;
    }
    lsc_unlock(&state);
    return lsc;
}

static int lsc_EntryFileRange(LSC_OBJ *lsc, const char *fname, void *dir,
                              int ofst, int nsct)
{
    LSC_SINFO *sinfo;
    int sid;
    int last;
    unsigned int i;
    unsigned int len;
    if (lsc == 0) {
        LSC_CallErrFunc(ENTRY_FILE_RANGE_NULL_TEXT);
        return -1;
    }
    if (lsc->nstm >= LSC_STM_MAX) {
        return -1;
    }
    if (fname == 0) {
        LSC_CallErrFunc(ENTRY_FILE_RANGE_FNAME_TEXT, fname);
        return -1;
    }
    last = lsc->sinfo[(lsc->wpos + LSC_STM_MAX - 1) % LSC_STM_MAX].sid;
    if (last == INT_MAX) {
        sid = 0;
    } else {
        sid = last + 1;
    }
    sinfo = &lsc->sinfo[lsc->wpos];
    sinfo->sid = sid;
    sinfo->fname = fname;
    len = strlen(fname);
    sinfo->fname_sum = 0;
    for (i = 0; i < len; i++) {
        sinfo->fname_sum += (unsigned char)fname[i];
    }
    sinfo->ofst = ofst;
    sinfo->fsct = nsct;
    sinfo->stat = LSC_STM_STAT_WAIT;
    sinfo->rdsct = 0;
    sinfo->dir = dir;
    lsc->nstm++;
    lsc->wpos = (lsc->wpos + 1) % LSC_STM_MAX;
    if (lsc->stat == LSC_STAT_WAIT) {
        lsc->stat = LSC_STAT_EXEC;
    }
    return sid;
}

void LSC_CallStatFunc(void)
{
    if (lsc_stat_func != 0) {
        lsc_stat_func(lsc_stat_obj1, lsc_stat_obj2);
    }
}

LSC_OBJ *LSC_Create(SJ_OBJ *sj)
{
    LSC_OBJ *lsc;
    ADXCRS_Lock();
    lsc = lsc_Create(sj);
    ADXCRS_Unlock();
    return lsc;
}

void LSC_SetStmHndl(LSC_OBJ *lsc, ADXSTM_OBJ *stm)
{
    ADXCRS_Lock();
    lsc->fp = stm;
    ADXCRS_Unlock();
}

int LSC_EntryFileRange(LSC_OBJ *lsc, const char *fname, void *dir, int ofst,
                       int nsct)
{
    int sid;
    ADXCRS_Lock();
    sid = lsc_EntryFileRange(lsc, fname, dir, ofst, nsct);
    ADXCRS_Unlock();
    return sid;
}

static void lsc_Stop(LSC_OBJ *lsc)
{
    if (lsc == 0) {
        LSC_CallErrFunc(STOP_NULL_TEXT);
        return;
    }
    if (lsc->stat == LSC_STAT_STOP) {
        return;
    }
    lsc->stat = LSC_STAT_STOP;
    if (lsc->fp != 0 && lsc->rdflg == 1) {
        ADXSTM_Stop(lsc->fp);
        lsc->rdflg = 0;
    }
    lsc->fsct = 0;
    lsc_reset_streams(lsc);
    lsc->errcnt = 0;
}

void LSC_ExecServer(void)
{
    int i;
    ADXCRS_Lock();
    for (i = 0; i < LSC_OBJ_MAX; i++) {
        if (lsc_obj[i].used == 1) {
            lsc_ExecHndl(&lsc_obj[i]);
        }
    }
    ADXCRS_Unlock();
}

int LSC_GetStat(LSC_OBJ *lsc)
{
    int stat;
    ADXCRS_Lock();
    stat = lsc_GetStat(lsc);
    ADXCRS_Unlock();
    return stat;
}

int LSC_GetNumStm(LSC_OBJ *lsc)
{
    int nstm;
    ADXCRS_Lock();
    nstm = lsc_GetNumStm(lsc);
    ADXCRS_Unlock();
    return nstm;
}

void LSC_SetFlowLimit(LSC_OBJ *lsc, int min)
{
    ADXCRS_Lock();
    lsc_SetFlowLimit(lsc, min);
    ADXCRS_Unlock();
}

void LSC_Stop(LSC_OBJ *lsc)
{
    ADXCRS_Lock();
    lsc_Stop(lsc);
    ADXCRS_Unlock();
}

void LSC_Destroy(LSC_OBJ *lsc)
{
    ADXCRS_Lock();
    lsc_Destroy(lsc);
    ADXCRS_Unlock();
}
