// the LSC server waits for the file at the front of the queue, reads it and
// removes it

#include <cri_lsc.h>
#include <string.h>
#include "adx/adxstm.h"
#include "adx/lsc.h"
#include "adx/lsc_server/text.inc"

void lsc_StatWait(LSC_OBJ *lsc)
{
    LSC_SINFO *sinfo = &lsc->sinfo[lsc->rpos];
    const char *fname;
    unsigned int len;
    unsigned int i;
    int sum;
    if (lsc->nstm <= 0) {
        return;
    }
    // @bug memory: nothing tests fp here, and these calls read through it. the
    // test in lsc_StatRead comes too late to report a null one
    ADXSTM_StopNw(lsc->fp);
    ADXSTM_ReleaseFileNw(lsc->fp);
    fname = sinfo->fname;
    len = strlen(fname);
    sum = 0;
    for (i = 0; i < len; i++) {
        sum += (unsigned char)fname[i];
    }
    if (sum != sinfo->fname_sum) {
        LSC_CallErrFunc(WAIT_NAME_CHANGED_TEXT, fname);
        // @bug logic: the file stays first in the queue, so each later step
        // reports it again and reads nothing
        return;
    }
    ADXSTM_BindFileNw(lsc->fp, fname, sinfo->dir, sinfo->ofst, sinfo->fsct);
    ADXSTM_SetEos(lsc->fp, sinfo->fsct);
    lsc->fsct = sinfo->fsct;
    sinfo->rdsct = 0;
    // @hack redundant: the 0 in rdflg, which the store of 1 below replaces
    lsc->rdflg = 0;
    ADXSTM_SetBufSize(lsc->fp, lsc->bufmin, lsc->bsize);
    ADXSTM_Seek(lsc->fp, 0);
    ADXSTM_Start(lsc->fp);
    lsc->rdflg = 1;
    sinfo->stat = LSC_STM_STAT_READ;
}

void lsc_StatRead(LSC_OBJ *lsc)
{
    LSC_SINFO *sinfo;
    if (lsc->fp == 0) {
        LSC_CallErrFunc(READ_NULL_FP_TEXT);
        return;
    }
    sinfo = &lsc->sinfo[lsc->rpos];
    switch (ADXSTM_GetStat(lsc->fp)) {
    case ADXSTM_STAT_READING:
        sinfo->rdsct = ADXSTM_Tell(lsc->fp);
        break;
    case ADXSTM_STAT_READEND:
        sinfo->rdsct = lsc->fsct;
        sinfo->stat = LSC_STM_STAT_END;
        break;
    case ADXSTM_STAT_ERROR:
        lsc->stat = LSC_STAT_ERR;
        break;
    }
}

void lsc_StatEnd(LSC_OBJ *lsc)
{
    LSC_SINFO *sinfo;
    const char *fname = 0;
    void *dir = 0;
    int ofst = 0;
    int fsct = 0;
    if (lsc->fp == 0) {
        return;
    }
    if (lsc->lpflg == 1) {
        sinfo = &lsc->sinfo[lsc->rpos];
        fname = sinfo->fname;
        dir = sinfo->dir;
        ofst = sinfo->ofst;
        fsct = sinfo->fsct;
    }
    lsc->nstm--;
    lsc->rpos = (lsc->rpos + 1) % LSC_STM_MAX;
    if (lsc->nstm <= 0) {
        LSC_CallStatFunc();
        lsc->stat = LSC_STAT_WAIT;
    }
    if (lsc->lpflg == 1) {
        LSC_EntryFileRange(lsc, fname, dir, ofst, fsct);
    }
}

void lsc_ExecHndl(LSC_OBJ *lsc)
{
    if (lsc->pause == 1 || lsc->stat != LSC_STAT_EXEC || lsc->nstm <= 0) {
        return;
    }
    if (lsc->sinfo[lsc->rpos].stat == LSC_STM_STAT_READ) {
        lsc_StatRead(lsc);
    }
    if (lsc->sinfo[lsc->rpos].stat == LSC_STM_STAT_END) {
        lsc_StatEnd(lsc);
    }
    if (lsc->sinfo[lsc->rpos].stat == LSC_STM_STAT_WAIT) {
        lsc_StatWait(lsc);
    }
}
