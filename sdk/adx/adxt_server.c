// per-player playback state from header parsing to end of stream. traps let a
// player loop or continue into the next stream

#include <cri_adxt.h>
#include <cri_lsc.h>
#include <limits.h>
#include <sj.h>
#include <string.h>
#include "adx/adx_crs.h"
#include "adx/adx_header.h"
#include "adx/adxamp.h"
#include "adx/adxb.h"
#include "adx/adxerr.h"
#include "adx/adxrna.h"
#include "adx/adxsjd.h"
#include "adx/adxstm.h"
#include "adx/adxt.h"
#include "adx/adxt_server/text.inc"

// told of a player's format once its header is read
typedef void (*AdxtFormatFunc)(ADX_TALK *adxt, int sfreq, int nch, int total);

AdxtFormatFunc adxt_format_func = 0; // nothing sets it

// what the server last saw of a player near its end. nothing reads them
int adxt_last_sjo_ndata; // an output's data, in bytes
int adxt_last_nch;
int adxt_last_rna_ndata; // the renderer's data, in samples

// at the loop end, discard the rest of the last sector and reset the decoder to
// the loop start. adxt_eos_entry has already rewound the stream
void adxt_trap_entry(void *obj)
{
    ADX_TALK *adxt = obj;
    ADXSJD_OBJ *sjd = adxt->sjd;
    SJ_OBJ *sj = adxt->sji;
    SJCK ck;
    int start_pos = ADXSJD_GetLpStartPos(sjd);
    int start_ofst = ADXSJD_GetLpStartOfst(sjd);
    int end_pos = ADXSJD_GetLpEndPos(sjd);
    if ((adxt->pmode == ADXT_PMODE_MEM || adxt->pmode == ADXT_PMODE_SJ) &&
        adxt->lpflg == 0) {
        ADXSJD_SetTrapNumSmpl(adxt->sjd, ADXSJD_NO_TRAP);
        return;
    }
    sj->vtbl->GetChunk(sj, SJ_LIN_DATA, adxt->lp_skiplen, &ck);
    if (ck.len < adxt->lp_skiplen) {
        ADXERR_CallErrFunc1(TRAP_SHORT_TEXT);
    }
    sj->vtbl->PutChunk(sj, SJ_LIN_FREE, &ck);
    ADXSJD_SetTrapCnt(sjd, 0);
    adxt->trpnsmpl = end_pos - start_pos;
    ADXSJD_SetTrapNumSmpl(sjd, adxt->trpnsmpl);
    ADXSJD_SetTrapDtLen(sjd, start_ofst);
    ADXSJD_SetDecPos(sjd, start_pos);
    if (adxt->pmode == ADXT_PMODE_MEM) {
        sj->vtbl->Reset(sj);
        sj->vtbl->GetChunk(sj, SJ_LIN_DATA, start_ofst, &ck);
        sj->vtbl->PutChunk(sj, SJ_LIN_FREE, &ck);
    }
    ADXSJD_RestoreSnapshot(sjd);
    adxt->lpcnt++;
}

// after reading the final loop sector, return to the first sector of the loop.
// if lpflg is clear, keep reading past the loop
void adxt_eos_entry(void *obj)
{
    ADX_TALK *adxt = obj;
    ADXSJD_OBJ *sjd = adxt->sjd;
    ADXSTM_OBJ *stm = adxt->stm;
    int start_ofst;
    if (stm != 0 && sjd != 0) {
        start_ofst = ADXSJD_GetLpStartOfst(sjd);
        if (adxt->lpflg == 0) {
            if (ADXSJD_GetDecDtLen(adxt->sjd) >= adxt->trap_clear_decdtlen) {
                ADXSJD_SetTrapNumSmpl(adxt->sjd, ADXSJD_NO_TRAP);
            }
            ADXSTM_SetEos(adxt->stm, ADXT_NO_LIMIT);
        } else {
            ADXSTM_Seek(stm, start_ofst / ADXSTM_SCT_SIZE);
        }
    }
}

void adxt_set_outpan(ADX_TALK *adxt)
{
    if (ADXSJD_GetNumChan(adxt->sjd) == 1) {
        ADXT_SetOutPan(adxt, 0, adxt->outpan[0]);
    } else {
        ADXT_SetOutPan(adxt, 0, adxt->outpan[0]);
        ADXT_SetOutPan(adxt, 1, adxt->outpan[1]);
    }
}

// at the end of non-looping data, continue linking at the next header after the
// footer or stop linking if no header follows. the data can span two chunks if
// the sji ring wraps
void adxt_nlp_trap_entry(void *obj)
{
    ADX_TALK *adxt = obj;
    ADXSJD_OBJ *sjd = adxt->sjd;
    SJ_OBJ *sj = adxt->sji;
    if (adxt->lnkflg != 0) {
        short ofst_first;
        short ofst_second = 0;
        int missed_first;
        SJCK first;
        SJCK second;
        SJCK rest_first;
        SJCK rest_second;
        // @hack redundant: an initializer the footer's length replaces
        int skip = 0;
        int missed_second;
        int skip_second;
        sj->vtbl->GetChunk(sj, SJ_LIN_DATA, INT_MAX, &first);
        sj->vtbl->GetChunk(sj, SJ_LIN_DATA, INT_MAX, &second);
        if (ADX_DecodeFooter(first.data, first.len, &ofst_first) != 0) {
            ADXT_SetLnkSw(adxt, 0);
            sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &second);
            sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &first);
            return;
        }
        skip = ofst_first;
        missed_first =
            ADX_ScanInfoCode(first.data + skip, first.len - skip, &ofst_first);
        if (missed_first == 0) {
            missed_second = -1;
        } else {
            missed_second =
                ADX_ScanInfoCode(second.data, second.len, &ofst_second);
        }
        skip += ofst_first;
        skip_second = ofst_second;
        if (missed_first != 0 && missed_second != 0) {
            sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &second);
            sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &first);
            ADXT_SetLnkSw(adxt, 0);
            return;
        }
        if (missed_first == 0) {
            sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &second);
            SJ_SplitChunk(&first, skip, &first, &rest_first);
            sj->vtbl->PutChunk(sj, SJ_LIN_FREE, &first);
            sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &rest_first);
        } else {
            sj->vtbl->PutChunk(sj, SJ_LIN_FREE, &first);
            SJ_SplitChunk(&second, skip_second, &second, &rest_second);
            sj->vtbl->PutChunk(sj, SJ_LIN_FREE, &second);
            sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &rest_second);
        }
        adxt->lnk_nsmpl += ADXSJD_GetDecNumSmpl(sjd);
        ADXSJD_Stop(sjd);
        ADXSJD_Start(sjd);
        ADXSJD_ExecHndl(sjd);
        if (ADXSJD_GetStat(sjd) != ADXSJD_STAT_DECODE) {
            ADXT_SetLnkSw(adxt, 0);
            return;
        }
        ADXSJD_SetMaxDecSmpl(sjd, adxt->maxdecsmpl);
        ADXSJD_SetTrapNumSmpl(sjd, ADXSJD_GetTotalNumSmpl(sjd));
        ADXSJD_SetTrapDtLen(sjd, 0);
        ADXSJD_SetTrapCnt(sjd, 0);
    }
}

#define PREP_PASSES 2 // decode ahead by this many server passes
#define PREP_MAX_NSMPL 0x4000 // the most samples decoded ahead

// wait for enough samples to play. silence follows data too short for them
void adxt_stat_prep(ADX_TALK *adxt)
{
    SJCK ck;
    ADXSJD_OBJ *sjd = adxt->sjd;
    void *rna = adxt->rna;
    int ndata = ADXRNA_GetNumData(rna);
    int nroom = ADXRNA_GetNumRoom(rna);
    int nwant = adxt->maxdecsmpl * PREP_PASSES;
    int nch;
    int nbyte;
    int i;
    if (nwant >= PREP_MAX_NSMPL) {
        nwant = PREP_MAX_NSMPL;
    }
    if (ndata >= nwant || nroom <= ADXSJD_GetBlkSmpl(sjd) ||
        ADXSJD_GetStat(adxt->sjd) == ADXSJD_STAT_DECEND) {
        if (adxt->pstwait_flag == 0) {
            if (adxt->pause_flag == 0) {
                ADXRNA_SetPlaySw(rna, 1);
                adxt->tvofst = 0;
                adxt->svcnt = adxt_vsync_cnt;
            }
            adxt->stat = ADXT_STAT_PLAYING;
        }
        adxt->pstready_flag = 1;
    }
    if (ADXSJD_GetStat(adxt->sjd) == ADXSJD_STAT_DECEND) {
        nch = ADXT_GetNumChan(adxt);
        nbyte = adxt->maxdecsmpl * nch * ADXSJD_SAMPLE_BYTES;
        for (i = 0; i < nch; i++) {
            SJ_OBJ *sj = adxt->sjo[i];
            sj->vtbl->GetChunk(sj, SJ_LIN_FREE, nbyte, &ck);
            memset(ck.data, 0, ck.len);
            sj->vtbl->PutChunk(sj, SJ_LIN_DATA, &ck);
        }
    }
}

#define LOW_NDATA 0x40 // an output of fewer bytes counts as played out

void adxt_stat_playing(ADX_TALK *adxt)
{
    int nch;
    int i;
    if (adxt->lpflg == 0) {
        if (ADXSJD_GetDecDtLen(adxt->sjd) >= adxt->trap_clear_decdtlen) {
            ADXSJD_SetTrapNumSmpl(adxt->sjd, ADXSJD_NO_TRAP);
        }
    }
    if (ADXSJD_GetStat(adxt->sjd) == ADXSJD_STAT_DECEND) {
        nch = ADXSJD_GetNumChan(adxt->sjd);
        adxt_last_nch = nch;
        for (i = 0; i < nch; i++) {
            int ndata =
                adxt->sjo[i]->vtbl->GetNumData(adxt->sjo[i], SJ_LIN_DATA);
            adxt_last_sjo_ndata = ndata;
            if (ndata >= LOW_NDATA) {
                break;
            }
        }
        if (i == nch) {
            ADXRNA_SetTransSw(adxt->rna, 0);
            adxt->stat = ADXT_STAT_DECEND;
        }
    }
}

void adxt_stat_decend(ADX_TALK *adxt)
{
    adxt_last_rna_ndata = ADXRNA_GetNumData(adxt->rna);
    if (ADXRNA_GetNumData(adxt->rna) <= 0) {
        ADXRNA_SetPlaySw(adxt->rna, 0);
        adxt->stat = ADXT_STAT_PLAYEND;
    }
}

void adxt_ExecErrChk(ADX_TALK *adxt)
{
    if (adxt->stm != 0 && ADXSTM_GetStat(adxt->stm) == ADXSTM_STAT_ERROR) {
        adxt->ercode = ADXT_ERR_SHRTBUF;
        adxt->stat = ADXT_STAT_ERROR;
    }
    if (adxt->lsc != 0 && LSC_GetStat(adxt->lsc) == LSC_STAT_ERR) {
        adxt->ercode = ADXT_ERR_SHRTBUF;
        adxt->stat = ADXT_STAT_ERROR;
    }
}

void adxt_check_end_of_input(ADX_TALK *adxt)
{
    if (adxt->stm != 0 && ADXT_GetStat(adxt) != ADXT_STAT_STOP) {
        switch (adxt->pmode) {
        case ADXT_PMODE_FNAME:
        case ADXT_PMODE_AFS:
            if (ADXSTM_GetStat(adxt->stm) == ADXSTM_STAT_READEND) {
                ADXSJD_TermSupply(adxt->sjd);
            }
            break;
        case ADXT_PMODE_MEM:
            ADXSJD_TermSupply(adxt->sjd);
            break;
        }
    }
}

// save the decoder state at the loop start and set the trap for the loop end
void adxt_loop_start_trap_entry(void *obj)
{
    ADX_TALK *adxt = obj;
    ADXSJD_OBJ *sjd = adxt->sjd;
    int start_pos = ADXSJD_GetLpStartPos(sjd);
    int start_ofst = ADXSJD_GetLpStartOfst(sjd);
    int end_pos = ADXSJD_GetLpEndPos(sjd);
    ADXSJD_TakeSnapshot(sjd);
    ADXSJD_SetTrapCnt(sjd, 0);
    adxt->trpnsmpl = end_pos - start_pos;
    ADXSJD_SetTrapNumSmpl(sjd, adxt->trpnsmpl);
    ADXSJD_SetTrapDtLen(sjd, start_ofst);
    ADXSJD_SetDecPos(sjd, start_pos);
    ADXSJD_EntryTrapFunc(sjd, adxt_trap_entry, adxt);
}

#define COUNTS_SIZE 16 // the bytes ADXERR_ItoA2 may write of text

// open the file asked for, then wait for its header and set the player up
void adxt_stat_decinfo(ADX_TALK *adxt)
{
    // @hack redundant: declare text[32] instead of text[COUNTS_SIZE]
    char text[32];
    int transps;
    int detune;
    int total;
    int sfreq;
    int nch;
    int nloop;
    int block_samples;
    int stat;
    ADXSJD_OBJ *sjd = adxt->sjd;
    // @hack redundant: stores ADXT_GetTranspose replaces
    transps = 0;
    detune = 0;
    if ((adxt->pmode == ADXT_PMODE_FNAME || adxt->pmode == ADXT_PMODE_AFS) &&
        adxt->open_req == 1) {
        if (ADXSTM_GetStat(adxt->stm) == ADXSTM_STAT_READING) {
            return;
        }
        if (adxt->sjf != 0) {
            adxt->sjf->vtbl->Reset(adxt->sjf);
        }
        adxt_start_stm(adxt, adxt->fname, adxt->dir, adxt->ofst, adxt->fnsct);
        adxt->open_req = 0;
    }
    stat = ADXSJD_GetStat(sjd);
    if (stat == ADXSJD_STAT_DECODE) {
        nch = ADXSJD_GetNumChan(sjd);
        if (nch > adxt->maxnch) {
            ADXERR_ItoA2(nch, adxt->maxnch, text, COUNTS_SIZE);
            ADXERR_CallErrFunc2(DECINFO_NCH_TEXT, text);
            ADXT_Stop(adxt);
            return;
        }
        sfreq = ADXSJD_GetSfreq(sjd);
        nloop = ADXSJD_GetNumLoop(sjd);
        if (nloop > 0) {
            adxt->maxdecsmpl = sfreq / adxt->svrfreq * ADXT_LOOPED_PASSES;
        } else {
            adxt->maxdecsmpl = sfreq / adxt->svrfreq * ADXT_LOOPED_PASSES / 2;
        }
        block_samples = ADXSJD_GetBlkSmpl(sjd) * ADXT_LIMIT_BLOCKS;
        // @bug arithmetic: an ADX header with a bps of 0 has blocks of no
        // samples, and the division by block_samples faults
        adxt->maxdecsmpl =
            (adxt->maxdecsmpl + block_samples) / block_samples * block_samples;
        ADXSJD_SetMaxDecSmpl(sjd, adxt->maxdecsmpl);
        if (nloop > 0) {
            if (adxt->pmode == ADXT_PMODE_MEM) {
                adxt->lp_skiplen = 0;
            } else {
                int end_ofst = ADXSJD_GetLpEndOfst(sjd);
                adxt->lp_skiplen =
                    (ADXSTM_SCT_SIZE - end_ofst % ADXSTM_SCT_SIZE) %
                    ADXSTM_SCT_SIZE;
                adxt->lesct =
                    (end_ofst + ADXSTM_SCT_SIZE - 1) / ADXSTM_SCT_SIZE;
                // @bug logic: a stream that has read up to lesct or past it by
                // now never ends a read there. adxt_eos_entry then never takes
                // it back to the loop's start
                ADXSTM_SetEos(adxt->stm, adxt->lesct);
                ADXSTM_EntryEosFunc(adxt->stm, adxt_eos_entry, adxt);
            }
            // @hack redundant: a call whose result nothing reads
            ADXSJD_GetLpEndPos(sjd);
            adxt->trpnsmpl = ADXSJD_GetLpStartPos(sjd);
            ADXSJD_SetTrapNumSmpl(sjd, adxt->trpnsmpl);
            ADXSJD_SetTrapDtLen(sjd, 0);
            ADXSJD_SetTrapCnt(sjd, 0);
            ADXSJD_EntryTrapFunc(sjd, adxt_loop_start_trap_entry, adxt);
        } else {
            if (adxt->stm != 0) {
                ADXSTM_SetEos(adxt->stm, ADXT_NO_LIMIT);
            }
            ADXSJD_SetTrapNumSmpl(sjd, ADXSJD_GetTotalNumSmpl(sjd));
            ADXSJD_SetTrapDtLen(sjd, 0);
            ADXSJD_SetTrapCnt(sjd, 0);
            ADXSJD_EntryTrapFunc(sjd, adxt_nlp_trap_entry, adxt);
        }
        sfreq = ADXSJD_GetSfreq(sjd);
        nch = ADXSJD_GetNumChan(sjd);
        total = ADXSJD_GetTotalNumSmpl(sjd);
        ADXRNA_SetBitPerSmpl(adxt->rna, ADXSJD_GetOutBps(sjd));
        ADXRNA_SetSfreq(adxt->rna, sfreq);
        ADXRNA_SetNumChan(adxt->rna, nch);
        ADXRNA_SetTotalNumSmpl(adxt->rna, total);
        ADXT_SetOutVol(adxt, adxt->outvol);
        ADXT_GetTranspose(adxt, &transps, &detune);
        if (transps != 0 || detune != 0) {
            ADXT_SetTranspose(adxt, transps, detune);
        }
        adxt_set_outpan(adxt);
        if (adxt->amp != 0) {
            ADXAMP_SetSfreq(adxt->amp, sfreq);
        }
        if (ADXSJD_GetFormat(sjd) == ADXB_FORMAT_SPSD) {
            ADXRNA_SetStmHdInfo(adxt->rna, ADXSJD_GetSpsdInfo(sjd));
        }
        ADXRNA_SetTransSw(adxt->rna, 1);
        if (adxt_format_func != 0) {
            adxt_format_func(adxt, sfreq, nch, total);
        }
        adxt->stat = ADXT_STAT_PREP;
    } else if (stat == ADXSJD_STAT_ERROR) {
        adxt->stat = ADXT_STAT_ERROR;
    }
}

static void adxt_ExecHndl(ADX_TALK *adxt)
{
    if (adxt == 0) {
        ADXERR_CallErrFunc1(EXEC_HNDL_NULL_TEXT);
        return;
    }
    if (adxt->stat == ADXT_STAT_PLAYING) {
        adxt_stat_playing(adxt);
    } else if (adxt->stat == ADXT_STAT_DECINFO) {
        adxt_stat_decinfo(adxt);
    } else if (adxt->stat == ADXT_STAT_PREP) {
        adxt_stat_prep(adxt);
    } else if (adxt->stat == ADXT_STAT_DECEND) {
        adxt_stat_decend(adxt);
    }
    adxt_check_end_of_input(adxt);
    adxt_ExecErrChk(adxt);
}

void ADXT_ExecHndl(ADX_TALK *adxt)
{
    ADXCRS_Lock();
    adxt_ExecHndl(adxt);
    ADXCRS_Unlock();
}
