// the ADXT server advances all players. most public calls acquire the ADX lock
// before calling a static implementation

#include <cri_adxf.h>
#include <cri_adxt.h>
#include <cri_lsc.h>
#include <sj.h>
#include <string.h>
#include <winbase.h>
#include "adx/adx_crs.h"
#include "adx/adx_header.h"
#include "adx/adxamp.h"
#include "adx/adxerr.h"
#include "adx/adxpd.h"
#include "adx/adxrna.h"
#include "adx/adxsjd.h"
#include "adx/adxstm.h"
#include "adx/adxt.h"
#include "adx/mwerr.h"
#include "adx/mwrna.h"
#include "adx/sj.h"
#include "adx/adxt/text.inc"
#include "adx/adxt/values.inc"

#define PCM_BPS 16 // the bits of a sample put out

// what the server is doing: nothing, or a step of its pass
#define EXEC_STAT_IDLE 0
#define EXEC_STAT_SJD 1 // the decoders
#define EXEC_STAT_HNDL 2 // the players
#define EXEC_STAT_RNA 3 // the renderers
#define EXEC_STAT_HELD 0xff // adxt_Destroy holds it off

typedef void (*AdxtHookFunc)(ADX_TALK *adxt);

extern int adxt_svrfreq;

static int adxt_GetStat(ADX_TALK *adxt)
{
    if (adxt == 0) {
        ADXERR_CallErrFunc1(GET_STAT_NULL_TEXT);
        return -1;
    }
    return adxt->stat;
}

static int adxt_GetNumSmpl(ADX_TALK *adxt)
{
    if (adxt == 0) {
        ADXERR_CallErrFunc1(GET_NUM_SMPL_NULL_TEXT);
        return -1;
    }
    if (adxt->stat >= ADXT_STAT_PREP) {
        return ADXSJD_GetTotalNumSmpl(adxt->sjd);
    }
    return 0;
}

static int adxt_GetSfreq(ADX_TALK *adxt)
{
    if (adxt == 0) {
        ADXERR_CallErrFunc1(GET_SFREQ_NULL_TEXT);
        return -1;
    }
    if (adxt->stat >= ADXT_STAT_PREP) {
        return ADXSJD_GetSfreq(adxt->sjd);
    }
    return 0;
}

static int adxt_GetNumChan(ADX_TALK *adxt)
{
    if (adxt == 0) {
        ADXERR_CallErrFunc1(GET_NUM_CHAN_NULL_TEXT);
        return -1;
    }
    if (adxt->stat >= ADXT_STAT_PREP) {
        return ADXSJD_GetNumChan(adxt->sjd);
    }
    return 0;
}

static int adxt_GetOutPan(ADX_TALK *adxt, int ch)
{
    if (adxt == 0) {
        ADXERR_CallErrFunc1(GET_OUT_PAN_NULL_TEXT);
        return 0;
    }
    return adxt->outpan[ch];
}

static int adxt_GetOutVol(ADX_TALK *adxt)
{
    if (adxt == 0) {
        ADXERR_CallErrFunc1(GET_OUT_VOL_NULL_TEXT);
        return 0;
    }
    return adxt->outvol;
}

static void adxt_SetLnkSw(ADX_TALK *adxt, int sw)
{
    adxt->lnkflg = sw;
    if (adxt->sjd != 0) {
        ADXSJD_SetLnkSw(adxt->sjd, sw);
    }
}

static void adxt_SetSvrFreq(ADX_TALK *adxt, int freq)
{
    if (adxt == 0) {
        ADXERR_CallErrFunc1(SET_SVR_FREQ_NULL_TEXT);
        return;
    }
    adxt->svrfreq = freq;
    adxt_svrfreq = freq;
}

static int adxt_GetErrCode(ADX_TALK *adxt)
{
    if (adxt == 0) {
        ADXERR_CallErrFunc1(GET_ERR_CODE_NULL_TEXT);
        return ADXT_ERR_SHRTBUF;
    }
    return adxt->ercode;
}

static void adxt_ClearErrCode(ADX_TALK *adxt)
{
    if (adxt == 0) {
        ADXERR_CallErrFunc1(CLEAR_ERR_CODE_NULL_TEXT);
        return;
    }
    adxt->ercode = ADXT_ERR_OK;
    adxt->edecpos = 0;
    adxt->edeccnt = 0;
    adxt->eshrtcnt = 0;
}

static void adxt_SetWaitPlayStart(ADX_TALK *adxt, int flg)
{
    if (adxt == 0) {
        ADXERR_CallErrFunc1(SET_WAIT_PLAY_START_NULL_TEXT);
        return;
    }
    adxt->pstwait_flag = flg;
}

// the end sector of a stream until the server has read the data's header
int adxt_eos_sct = PREP_RDSCT;
int unread_4182bc = UNREAD_INITIAL;
int adxt_time_mode = ADXT_TMODE_SFREQ; // nothing sets another mode
int adxt_exec_stat = EXEC_STAT_IDLE; // an EXEC_STAT_
int adxt_def_svrfreq = 0; // a new player's svrfreq
int adxt_svrfreq = 0; // the svrfreq last set. nothing reads it

// called before a player is destroyed, and as it stops. nothing sets them
AdxtHookFunc adxt_destroy_first_func = 0;
AdxtHookFunc adxt_destroy_second_func = 0;
AdxtHookFunc adxt_stop_func = 0;

ADX_TALK adxt_obj[ADXT_MAX_OBJ];

// the milliseconds the renderer's time is ahead of the vertical blanks', where
// the time is counted in blanks
float adxt_diff_av;
// vertical blanks per second. never initialized explicitly
int adxt_time_unit;

void adxt_start_sj(ADX_TALK *adxt, SJ_OBJ *sj)
{
    int i;
    for (i = 0; i < adxt->maxnch; i++) {
        adxt->sjo[i]->vtbl->Reset(adxt->sjo[i]);
    }
    ADXSJD_SetInSj(adxt->sjd, sj);
    adxt->sji = sj;
    ADXSJD_Start(adxt->sjd);
    adxt->stat = ADXT_STAT_DECINFO;
    adxt->lpcnt = 0;
    adxt->pstready_flag = 0;
    adxt->lesct = ADXT_NO_LIMIT;
    adxt->trpnsmpl = ADXT_NO_TRAP;
    adxt->tvofst = 0;
    adxt->lnk_nsmpl = 0;
    adxt->svcnt = adxt_vsync_cnt;
    adxt->trap_clear_decdtlen = 0;
    if (adxt->amp != 0) {
        ADXAMP_Start(adxt->amp);
    }
}

void adxt_start_stm(ADX_TALK *adxt, const char *fname, void *dir, int ofst,
                    int nsct)
{
    ADXSTM_SetBufSize(adxt->stm, adxt->minsct * ADXSTM_SCT_SIZE,
                      adxt->maxsct * ADXSTM_SCT_SIZE);
    ADXSTM_SetEos(adxt->stm, adxt_eos_sct);
    ADXSTM_EntryEosFunc(adxt->stm, 0, 0);
    ADXSTM_Seek(adxt->stm, 0);
    ADXSTM_StopNw(adxt->stm);
    ADXSTM_ReleaseFileNw(adxt->stm);
    ADXSTM_BindFileNw(adxt->stm, fname, dir, ofst, nsct);
    ADXSTM_Start(adxt->stm);
    adxt_start_sj(adxt, adxt->sjf);
}

static void adxt_StopWithoutLsc(ADX_TALK *adxt)
{
    SJ_OBJ *sj;
    sj_lock();
    ADXRNA_Stop(adxt->rna);
    ADXRNA_SetTransSw(adxt->rna, 0);
    ADXRNA_SetPlaySw(adxt->rna, 0);
    ADXSJD_Stop(adxt->sjd);
    if (adxt->pmode == ADXT_PMODE_MEM) {
        sj = adxt->sji;
        if (sj != 0) {
            // @hack redundant: clearing sji, which the store below repeats
            adxt->sji = 0;
            sj->vtbl->Destroy(sj);
        }
    }
    if (adxt->amp != 0) {
        ADXAMP_Stop(adxt->amp);
    }
    adxt->sji = 0;
    adxt->stat = ADXT_STAT_STOP;
    adxt->open_req = 0;
    sj_unlock();
}

static void adxt_Stop(ADX_TALK *adxt)
{
    if (adxt == 0) {
        ADXERR_CallErrFunc1(STOP_NULL_TEXT);
        return;
    }
    if (adxt_stop_func != 0) {
        ADXSJD_Stop(adxt->sjd);
        adxt_stop_func(adxt);
    }
    if (adxt->stm != 0) {
        ADXSTM_ReleaseFileNw(adxt->stm);
    }
    if (adxt->pmode == ADXT_PMODE_SLFILE) {
        LSC_Stop(adxt->lsc);
        if (adxt->sji != 0) {
            adxt->sji->vtbl->Reset(adxt->sji);
        }
    }
    adxt_StopWithoutLsc(adxt);
}

#define IDLE_TSCALE 1 // time scale with no active playback

// the time played, counted in samples whatever the mode
static void adxt_GetTimeSfreq(ADX_TALK *adxt, int *ncount, int *tscale)
{
    if (adxt->stat == ADXT_STAT_PLAYING || adxt->stat == ADXT_STAT_DECEND) {
        ADXRNA_GetTime(adxt->rna, ncount, tscale);
    } else if (adxt->stat == ADXT_STAT_PLAYEND) {
        *ncount = ADXSJD_GetTotalNumSmpl(adxt->sjd);
        *tscale = ADXSJD_GetSfreq(adxt->sjd);
        *ncount *= PCM_BPS / ADXSJD_GetOutBps(adxt->sjd);
    } else {
        *ncount = 0;
        *tscale = IDLE_TSCALE;
    }
    *ncount += adxt->time_ofst;
}

#define VSYNC_UNITS 100 // the units of time in a vertical blank
// the milliseconds of drift past which the count of blanks starts again from
// the renderer's time
#define DRIFT_MAX 60.0F
#define MSEC 1000.0F // the milliseconds in a second
// add before truncating the total playback time to an integer
#define END_COUNT 1

static void adxt_GetTime(ADX_TALK *adxt, int *ncount, int *tscale)
{
    int n;
    int t;
    if (adxt == 0 || ncount == 0 || tscale == 0) {
        ADXERR_CallErrFunc1(GET_TIME_NULL_TEXT);
        return;
    }
    if (adxt_time_mode == ADXT_TMODE_SFREQ) {
        adxt_GetTimeSfreq(adxt, ncount, tscale);
        return;
    }
    adxt_diff_av = 0.0F;
    if (adxt->stat == ADXT_STAT_PLAYING || adxt->stat == ADXT_STAT_DECEND) {
        if (adxt->pause_flag == 0) {
            *ncount =
                (adxt_vsync_cnt - adxt->svcnt) * VSYNC_UNITS + adxt->tvofst;
        } else {
            *ncount = adxt->tvofst;
        }
        adxt_GetTimeSfreq(adxt, &n, &t);
        adxt_diff_av = ((float)n / t - (float)*ncount / adxt_time_unit) * MSEC;
        if (adxt_diff_av > DRIFT_MAX || adxt_diff_av < -DRIFT_MAX) {
            ADXRNA_GetTime(adxt->rna, &n, &t);
            adxt->tvofst = (float)n / t * adxt_time_unit;
            adxt->svcnt = adxt_vsync_cnt;
        }
    } else if (adxt->stat == ADXT_STAT_PLAYEND) {
        n = ADXSJD_GetTotalNumSmpl(adxt->sjd);
        t = ADXSJD_GetSfreq(adxt->sjd);
        n *= PCM_BPS / ADXSJD_GetOutBps(adxt->sjd);
        *ncount = (float)n / t * adxt_time_unit;
        *ncount += adxt->tvofst + END_COUNT;
    } else {
        *ncount = 0;
    }
    *ncount += adxt->time_ofst;
    *tscale = adxt_time_unit;
}

static void adxt_SetOutPan(ADX_TALK *adxt, int ch, int pan)
{
    int base;
    int out;
    if (adxt == 0) {
        ADXERR_CallErrFunc1(SET_OUT_PAN_NULL_TEXT);
        return;
    }
    if (adxt->hdrlvl_flg == 1) {
        base = ADXSJD_GetDefPan(adxt->sjd, ch);
        if (base == ADXT_PAN_AUTO) {
            base = ADXT_PAN_CENTER;
        }
    } else {
        base = ADXT_PAN_CENTER;
    }
    if (adxt_center_pan == 0) {
        if (pan == ADXT_PAN_AUTO) {
            out = base + (ADXSJD_GetNumChan(adxt->sjd) == 2
                              ? (ch == 0 ? ADXT_PAN_LEFT : ADXT_PAN_RIGHT)
                              : ADXT_PAN_CENTER);
        } else {
            out = base + pan;
        }
    } else {
        out = ADXT_PAN_CENTER;
    }
    // @bug memory: the store precedes channel validation. an invalid channel
    // overwrites fields near outpan. negative indices also go unreported
    adxt->outpan[ch] = pan;
    if (ch < adxt->maxnch) {
        ADXRNA_SetOutPan(adxt->rna, ch, out);
    } else {
        ADXERR_CallErrFunc1(SET_OUT_PAN_CH_TEXT);
    }
}

static void adxt_SetOutVol(ADX_TALK *adxt, int vol)
{
    if (adxt == 0) {
        ADXERR_CallErrFunc1(SET_OUT_VOL_NULL_TEXT);
        return;
    }
    adxt->outvol = vol;
    ADXRNA_SetOutVol(adxt->rna,
                     adxt->outvol + (adxt->hdrlvl_flg == 1
                                         ? ADXSJD_GetDefOutVol(adxt->sjd)
                                         : 0));
}

static void adxt_exec_server(void)
{
    ADX_TALK *adxt;
    int i;
    sj_lock();
    if (adxt_exec_stat != EXEC_STAT_IDLE) {
        sj_unlock();
        return;
    }
    adxt_exec_stat = EXEC_STAT_SJD;
    sj_unlock();
    ADXSJD_ExecServer();
    adxt_exec_stat = EXEC_STAT_HNDL;
    for (i = 0; i < ADXT_MAX_OBJ; i++) {
        adxt = &adxt_obj[i];
        if (adxt->used == 1) {
            ADXT_ExecHndl(adxt);
        }
    }
    adxt_exec_stat = EXEC_STAT_RNA;
    ADXRNA_ExecServer();
    adxt_exec_stat = EXEC_STAT_IDLE;
}

static void adxt_Pause(ADX_TALK *adxt, int sw)
{
    int stat;
    int ncount;
    int tscale;
    int mode;
    if (adxt == 0) {
        ADXERR_CallErrFunc1(PAUSE_NULL_TEXT);
        return;
    }
    // @hack spelling: read adxt->stat into stat before the sw ==
    // adxt->pause_flag test instead of after it
    stat = adxt->stat;
    if (sw == adxt->pause_flag) {
        return;
    }
    sj_lock();
    adxt->pause_flag = sw;
    if (stat == ADXT_STAT_PLAYING || stat == ADXT_STAT_DECEND) {
        if (sw == 1) {
            ADXRNA_SetPlaySw(adxt->rna, 0);
        } else {
            ADXRNA_SetPlaySw(adxt->rna, 1);
            adxt->svcnt = adxt_vsync_cnt;
        }
        mode = adxt_time_mode;
        adxt_time_mode = ADXT_TMODE_SFREQ;
        adxt_GetTime(adxt, &ncount, &tscale);
        adxt_time_mode = mode;
        adxt->tvofst = (float)ncount / tscale * adxt_time_unit;
    }
    sj_unlock();
}

static void adxt_SetTranspose(ADX_TALK *adxt, int transps, int detune)
{
    ADXSJD_OBJ *sjd = adxt->sjd;
    int sfreq;
    int block_samples;
    mwRnaSetPitch(adxt->rna, transps, detune);
    sfreq = mwRnaCalcSfreq(adxt->rna, transps, detune);
    if (ADXSJD_GetStat(sjd) == ADXSJD_STAT_DECODE) {
        if (ADXSJD_GetNumLoop(sjd) > 0) {
            adxt->maxdecsmpl = sfreq / adxt->svrfreq * ADXT_LOOPED_PASSES;
        } else {
            adxt->maxdecsmpl = sfreq / adxt->svrfreq * ADXT_LOOPED_PASSES / 2;
        }
        block_samples = ADXSJD_GetBlkSmpl(sjd) * ADXT_LIMIT_BLOCKS;
        adxt->maxdecsmpl =
            (adxt->maxdecsmpl + block_samples) / block_samples * block_samples;
        ADXSJD_SetMaxDecSmpl(sjd, adxt->maxdecsmpl);
    }
}

void ADXT_EntryErrFunc(MW_ERRFN func, void *obj)
{
    ADXERR_EntryErrFunc(func, obj);
}

int ADXT_IsHeader(char *adr, int siz, int *hdrsiz)
{
    short hdrlen;
    char enc;
    char bps;
    char blklen;
    char nch;
    int sfreq;
    int total;
    int blksmpl;
    if (siz < ADX_MARK_LEN) {
        return 0;
    }
    if (ADX_BE16(adr) != ADX_MARK) {
        return 0;
    }
    if (ADX_DecodeInfo(adr, siz, &hdrlen, &enc, &bps, &blklen, &nch, &sfreq,
                       &total, &blksmpl) < 0) {
        return 0;
    }
    *hdrsiz = hdrlen;
    return 1;
}

int ADXT_IsEndcode(char *adr, int siz, int *endsiz)
{
    if (siz < ADX_MARK_LEN) {
        return 0;
    }
    if (ADX_BE16(adr) != ADX_END_MARK) {
        return 0;
    }
    *endsiz = siz;
    return 1;
}

static int adxt_InsertSilence(ADX_TALK *adxt, int nch, int nsmpl)
{
    SJ_OBJ *sj = adxt->sji;
    SJCK ck;
    SJCK rest;
    int blksize;
    int nbyte;
    int len;
    int total;
    if (sj == 0) {
        return 0;
    }
    blksize = nch * ADXPD_BLOCK_BYTES;
    nbyte = nsmpl / ADXPD_BLOCK_SAMPLES * blksize;
    sj->vtbl->GetChunk(sj, SJ_LIN_FREE, nbyte, &ck);
    len = ck.len / blksize * blksize;
    memset(ck.data, 0, len);
    SJ_SplitChunk(&ck, len, &ck, &rest);
    sj->vtbl->PutChunk(sj, SJ_LIN_DATA, &ck);
    sj->vtbl->UngetChunk(sj, SJ_LIN_FREE, &rest);
    total = len;
    sj->vtbl->GetChunk(sj, SJ_LIN_FREE, nbyte - len, &ck);
    len = ck.len / blksize * blksize;
    memset(ck.data, 0, len);
    SJ_SplitChunk(&ck, len, &ck, &rest);
    sj->vtbl->PutChunk(sj, SJ_LIN_DATA, &ck);
    sj->vtbl->UngetChunk(sj, SJ_LIN_FREE, &rest);
    total += len;
    return total / blksize * ADXPD_BLOCK_SAMPLES;
}

#define DESTROY_SLEEP_MS 1 // a wait's sleep, while a server pass runs

void adxt_Destroy(ADX_TALK *adxt)
{
    SJ_OBJ *sj;
    int i;
    if (adxt == 0) {
        ADXERR_CallErrFunc1(DESTROY_NULL_TEXT);
        return;
    }
    for (;;) {
        sj_lock();
        if (adxt_exec_stat == EXEC_STAT_IDLE) {
            adxt_exec_stat = EXEC_STAT_HELD;
        }
        sj_unlock();
        if (adxt_exec_stat == EXEC_STAT_HELD) {
            break;
        }
        Sleep(DESTROY_SLEEP_MS);
    }
    if (adxt_destroy_first_func != 0) {
        adxt_destroy_first_func(adxt);
    }
    if (adxt_destroy_second_func != 0) {
        adxt_destroy_second_func(adxt);
    }
    if (adxt->used == 1) {
        adxt_Stop(adxt);
    }
    if (adxt->rna != 0) {
        MWRNA_OBJ *rna = adxt->rna;
        adxt->rna = 0;
        ADXRNA_Destroy(rna);
    }
    if (adxt->sjd != 0) {
        ADXSJD_OBJ *sjd = adxt->sjd;
        adxt->sjd = 0;
        ADXSJD_Destroy(sjd);
    }
    if (adxt->stm != 0) {
        ADXSTM_OBJ *stm = adxt->stm;
        adxt->stm = 0;
        ADXSTM_EntryEosFunc(stm, 0, 0);
        ADXSTM_Destroy(stm);
    }
    if (adxt->lsc != 0) {
        LSC_OBJ *lsc = adxt->lsc;
        adxt->lsc = 0;
        LSC_Destroy(lsc);
    }
    sj_lock();
    if (adxt->sjf != 0) {
        sj = adxt->sjf;
        adxt->sjf = 0;
        sj->vtbl->Destroy(sj);
    }
    for (i = 0; i < adxt->maxnch; i++) {
        if (adxt->sjo[i] != 0) {
            sj = adxt->sjo[i];
            adxt->sjo[i] = 0;
            sj->vtbl->Destroy(sj);
        }
        if (adxt->ampsji[i] != 0) {
            sj = adxt->ampsji[i];
            adxt->ampsji[i] = 0;
            sj->vtbl->Destroy(sj);
        }
        if (adxt->ampsjo[i] != 0) {
            sj = adxt->ampsjo[i];
            adxt->ampsjo[i] = 0;
            sj->vtbl->Destroy(sj);
        }
    }
    if (adxt->amp != 0) {
        ADXAMP_OBJ *amp = adxt->amp;
        adxt->amp = 0;
        ADXAMP_Destroy(amp);
    }
    memset(adxt, 0, sizeof(ADX_TALK));
    // @hack redundant: the store to used, which the memset has made
    adxt->used = 0;
    sj_unlock();
    adxt_exec_stat = EXEC_STAT_IDLE;
}

static void adxt_StartSj(ADX_TALK *adxt, SJ_OBJ *sj)
{
    if (adxt == 0 || sj == 0) {
        ADXERR_CallErrFunc1(START_SJ_NULL_TEXT);
        return;
    }
    adxt_Stop(adxt);
    sj_lock();
    adxt_start_sj(adxt, sj);
    adxt->pmode = ADXT_PMODE_SJ;
    adxt_SetLnkSw(adxt, 1);
    sj_unlock();
}

void ADXT_Stop(ADX_TALK *adxt)
{
    ADXCRS_Lock();
    adxt_Stop(adxt);
    ADXCRS_Unlock();
}

int ADXT_GetStat(ADX_TALK *adxt)
{
    int stat;
    ADXCRS_Lock();
    stat = adxt_GetStat(adxt);
    ADXCRS_Unlock();
    return stat;
}

void ADXT_GetTime(ADX_TALK *adxt, int *ncount, int *tscale)
{
    ADXCRS_Lock();
    adxt_GetTime(adxt, ncount, tscale);
    ADXCRS_Unlock();
}

int ADXT_GetNumSmpl(ADX_TALK *adxt)
{
    int nsmpl;
    ADXCRS_Lock();
    nsmpl = adxt_GetNumSmpl(adxt);
    ADXCRS_Unlock();
    return nsmpl;
}

int ADXT_GetSfreq(ADX_TALK *adxt)
{
    int sfreq;
    ADXCRS_Lock();
    sfreq = adxt_GetSfreq(adxt);
    ADXCRS_Unlock();
    return sfreq;
}

int ADXT_GetNumChan(ADX_TALK *adxt)
{
    int nch;
    ADXCRS_Lock();
    nch = adxt_GetNumChan(adxt);
    ADXCRS_Unlock();
    return nch;
}

void ADXT_SetOutPan(ADX_TALK *adxt, int ch, int pan)
{
    ADXCRS_Lock();
    adxt_SetOutPan(adxt, ch, pan);
    ADXCRS_Unlock();
}

int ADXT_GetOutPan(ADX_TALK *adxt, int ch)
{
    int pan;
    ADXCRS_Lock();
    pan = adxt_GetOutPan(adxt, ch);
    ADXCRS_Unlock();
    return pan;
}

void ADXT_SetOutVol(ADX_TALK *adxt, int vol)
{
    ADXCRS_Lock();
    adxt_SetOutVol(adxt, vol);
    ADXCRS_Unlock();
}

int ADXT_GetOutVol(ADX_TALK *adxt)
{
    int vol;
    ADXCRS_Lock();
    vol = adxt_GetOutVol(adxt);
    ADXCRS_Unlock();
    return vol;
}

void ADXT_SetDefSvrFreq(int freq)
{
    ADXCRS_Lock();
    adxt_def_svrfreq = freq;
    adxt_svrfreq = freq;
    ADXCRS_Unlock();
}

void ADXT_SetSvrFreq(ADX_TALK *adxt, int freq)
{
    ADXCRS_Lock();
    adxt_SetSvrFreq(adxt, freq);
    ADXCRS_Unlock();
}

void ADXT_SetAutoRcvr(ADX_TALK *adxt, int rmode)
{
    ADXCRS_Lock();
    adxt->autorcvr = rmode;
    ADXCRS_Unlock();
}

void ADXT_ExecServer(void)
{
    ADXCRS_Lock();
    adxt_exec_server();
    ADXCRS_Unlock();
}

int ADXT_GetErrCode(ADX_TALK *adxt)
{
    int ercode;
    ADXCRS_Lock();
    ercode = adxt_GetErrCode(adxt);
    ADXCRS_Unlock();
    return ercode;
}

void ADXT_ClearErrCode(ADX_TALK *adxt)
{
    ADXCRS_Lock();
    adxt_ClearErrCode(adxt);
    ADXCRS_Unlock();
}

void ADXT_SetWaitPlayStart(ADX_TALK *adxt, int flg)
{
    ADXCRS_Lock();
    adxt_SetWaitPlayStart(adxt, flg);
    ADXCRS_Unlock();
}

void ADXT_Pause(ADX_TALK *adxt, int sw)
{
    ADXCRS_Lock();
    adxt_Pause(adxt, sw);
    ADXCRS_Unlock();
}

void ADXT_SetTranspose(ADX_TALK *adxt, int transps, int detune)
{
    ADXCRS_Lock();
    adxt_SetTranspose(adxt, transps, detune);
    ADXCRS_Unlock();
}

void ADXT_GetTranspose(ADX_TALK *adxt, int *transps, int *detune)
{
    ADXCRS_Lock();
    mwRnaGetPitch(adxt->rna, transps, detune);
    ADXCRS_Unlock();
}

void ADXT_TermSupply(ADX_TALK *adxt)
{
    ADXCRS_Lock();
    ADXSJD_TermSupply(adxt->sjd);
    ADXCRS_Unlock();
}

static int adxt_DiscardSmpl(ADX_TALK *adxt, int nsmpl)
{
    int ndiscard;
    int ncount;
    int tscale;
    int mode;
    if (adxt->pause_flag == 0) {
        return 0;
    }
    ndiscard = ADXRNA_DiscardData(adxt->rna, nsmpl);
    ADXCRS_Unlock();
    adxt_exec_server();
    ADXCRS_Lock();
    mode = adxt_time_mode;
    adxt_time_mode = ADXT_TMODE_SFREQ;
    adxt_GetTime(adxt, &ncount, &tscale);
    adxt_time_mode = mode;
    adxt->tvofst = (float)ncount / tscale * adxt_time_unit;
    adxt->svcnt = adxt_vsync_cnt;
    return ndiscard;
}

void ADXT_SetTimeOfst(ADX_TALK *adxt, int ofst)
{
    ADXCRS_Lock();
    adxt->time_ofst = ofst;
    ADXCRS_Unlock();
}

void ADXT_SetLnkSw(ADX_TALK *adxt, int sw)
{
    ADXCRS_Lock();
    adxt_SetLnkSw(adxt, sw);
    ADXCRS_Unlock();
}

int ADXT_InsertSilence(ADX_TALK *adxt, int nch, int nsmpl)
{
    int ninsert;
    ADXCRS_Lock();
    ninsert = adxt_InsertSilence(adxt, nch, nsmpl);
    ADXCRS_Unlock();
    return ninsert;
}

static ADX_TALK *adxt_Create(int maxnch, void *work, int worksize)
{
#ifdef NGB_ARM64
    // an int would cut the work area's address short
    unsigned char *buf =
        (unsigned char *)(((unsigned long)work + ADXT_WORK_ALIGN - 1) &
                          ~(unsigned long)(ADXT_WORK_ALIGN - 1));
#else
    unsigned char *buf = (unsigned char *)(((int)work + ADXT_WORK_ALIGN - 1) &
                                           ~(ADXT_WORK_ALIGN - 1));
#endif
    int size = worksize - (buf - (unsigned char *)work);
    ADX_TALK *adxt;
    int obuf_bytes;
    int ibuflen;
    unsigned char *ibuf;
    int i;
    if (maxnch < 0 || work == 0 || worksize < 0) {
        ADXERR_CallErrFunc1(CREATE_PRM_TEXT);
        return 0;
    }
    for (i = 0; i < ADXT_MAX_OBJ; i++) {
        if (adxt_obj[i].used == 0) {
            break;
        }
    }
    if (i == ADXT_MAX_OBJ) {
        ADXERR_CallErrFunc1(CREATE_NO_HANDLE_TEXT);
        return 0;
    }
    adxt = &adxt_obj[i];
    memset(adxt, 0, sizeof(ADX_TALK));
    obuf_bytes = maxnch * ADXT_OBUF_DIST * sizeof(short);
    ibuf = buf + obuf_bytes;
    ibuflen = (size - obuf_bytes - ADXT_IBUF_XLEN - ADXF_FNAME_MAX) /
              ADXSTM_SCT_SIZE * ADXSTM_SCT_SIZE;
    adxt->obuf = buf;
    adxt->maxnch = maxnch;
    adxt->ibuf = ibuf;
    adxt->ibuflen = ibuflen;
    adxt->ibufxlen = ADXT_IBUF_XLEN;
    adxt->afs_fname = (char *)(ibuf + ibuflen + ADXT_IBUF_XLEN);
    adxt->obufsize = ADXT_OBUF_SIZE;
    adxt->obufdist = ADXT_OBUF_DIST;
    // @hack redundant: the store to sji, which the memset has made
    adxt->sji = 0;
    adxt->sjf = SJRBF_Create(ibuf, ibuflen, ADXT_IBUF_XLEN);
    if (adxt->sjf == 0) {
        adxt_Destroy(adxt);
        return 0;
    }
    adxt->stm = ADXSTM_Create(adxt->sjf, ADXSTM_POOL_RT);
    if (adxt->stm == 0) {
        adxt_Destroy(adxt);
        return 0;
    }
    for (i = 0; i < maxnch; i++) {
        adxt->sjo[i] =
            SJRBF_Create(adxt->obuf + adxt->obufdist * i * sizeof(short),
                         adxt->obufsize * sizeof(short),
                         (adxt->obufdist - adxt->obufsize) * sizeof(short));
        if (adxt->sjo[i] == 0) {
            adxt_Destroy(adxt);
            return 0;
        }
    }
    adxt->sjd = ADXSJD_Create(adxt->sjf, maxnch, adxt->sjo);
    if (adxt->sjd == 0) {
        adxt_Destroy(adxt);
        return 0;
    }
    adxt->rna = ADXRNA_Create(adxt->sjo, maxnch);
    if (adxt->rna == 0) {
        adxt_Destroy(adxt);
        return 0;
    }
    adxt->lsc = LSC_Create(adxt->sjf);
    if (adxt->lsc == 0) {
        adxt_Destroy(adxt);
        return 0;
    }
    LSC_SetStmHndl(adxt->lsc, adxt->stm);
    sj_lock();
    adxt->svrfreq = adxt_def_svrfreq;
    adxt->maxsct = adxt->ibuflen / ADXSTM_SCT_SIZE;
    adxt->minsct = adxt->maxsct * ADXT_RELOAD_SHARE;
    // @hack redundant: the store to outvol, which the memset has made
    adxt->outvol = 0;
    for (i = 0; i < maxnch; i++) {
        adxt->outpan[i] = ADXT_PAN_AUTO;
    }
    // @hack redundant: the store to outbalance, which the memset has made
    adxt->outbalance = 0;
    adxt->lpflg = 1;
    // @hack redundant: these three clears, which the memset has made
    adxt->trp = 0;
    adxt->wpos = 0;
    adxt->mofst = 0;
    // @hack redundant: adxt_ClearErrCode, whose clears the memset has made
    adxt_ClearErrCode(adxt);
    adxt->autorcvr = ADXT_RMODE_STOP;
    // @hack redundant: these two clears, which the memset has made
    adxt->pause_flag = 0;
    adxt->time_ofst = 0;
    adxt_SetLnkSw(adxt, 0);
    adxt->hdrlvl_flg = 1;
    adxt->used = 1;
    sj_unlock();
    return adxt;
}

void ADXT_Destroy(ADX_TALK *adxt)
{
    ADXCRS_Lock();
    adxt_Destroy(adxt);
    ADXCRS_Unlock();
}

void ADXT_DestroyAll(void)
{
    int i;
    ADXCRS_Lock();
    for (i = 0; i < ADXT_MAX_OBJ; i++) {
        ADX_TALK *adxt = &adxt_obj[i];
        if (adxt->used == 1) {
            adxt_Destroy(adxt);
        }
    }
    ADXCRS_Unlock();
}

void ADXT_StartSj(ADX_TALK *adxt, SJ_OBJ *sj)
{
    ADXCRS_Lock();
    adxt_StartSj(adxt, sj);
    ADXCRS_Unlock();
}

int ADXT_DiscardSmpl(ADX_TALK *adxt, int nsmpl)
{
    int ndiscard;
    ADXCRS_Lock();
    ndiscard = adxt_DiscardSmpl(adxt, nsmpl);
    ADXCRS_Unlock();
    return ndiscard;
}

ADX_TALK *ADXT_Create(int maxnch, void *work, int worksize)
{
    ADX_TALK *adxt;
    ADXCRS_Lock();
    adxt = adxt_Create(maxnch, work, worksize);
    ADXCRS_Unlock();
    return adxt;
}

ADX_TALK *adxt_create_mono(void *work, int worksize)
{
    ADX_TALK *adxt;
    ADXCRS_Lock();
    adxt = adxt_Create(1, work, worksize);
    ADXCRS_Unlock();
    return adxt;
}
