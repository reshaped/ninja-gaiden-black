// incremental ADX decoding from a stream joint

#include <limits.h>
#include <sj.h>
#include <string.h>
#include "adx/adx_header.h"
#include "adx/adxb.h"
#include "adx/adxerr.h"
#include "adx/adxsjd.h"
#include "adx/sj.h"
#include "adx/adxsjd/text.inc"

// @hack type: declare adxsjd_init_cnt as volatile int instead of int
volatile int adxsjd_init_cnt = 0;

ADXSJD_OBJ adxsjd_obj[ADXSJD_OBJ_MAX];

int ADXSJD_GetStat(ADXSJD_OBJ *sjd)
{
    return sjd->stat;
}

void ADXSJD_Init(void)
{
    if (adxsjd_init_cnt == 0) {
        ADXB_Init();
        memset(adxsjd_obj, 0, sizeof(adxsjd_obj));
    }
    adxsjd_init_cnt++;
}

void ADXSJD_Finish(void)
{
    if (--adxsjd_init_cnt == 0) {
        memset(adxsjd_obj, 0, sizeof(adxsjd_obj));
    }
}

void ADXSJD_Destroy(ADXSJD_OBJ *sjd)
{
    ADXB_OBJ *adxb;
    if (sjd != 0) {
        if (sjd->adxb != 0) {
            adxb = sjd->adxb;
            sjd->adxb = 0;
            ADXB_Destroy(adxb);
        }
        sj_lock();
        memset(sjd, 0, sizeof(*sjd));
        sj_unlock();
    }
}

void ADXSJD_SetInSj(ADXSJD_OBJ *sjd, SJ_OBJ *sji)
{
    sjd->sji = sji;
    ADXB_SetAhxInSj(sjd->adxb, sji);
    ADXB_SetExtInSj(sjd->adxb, sji);
}

void ADXSJD_SetMaxDecSmpl(ADXSJD_OBJ *sjd, int nsmpl)
{
    sjd->maxdecsmpl = nsmpl;
    ADXB_SetAhxDecSmpl(sjd->adxb, nsmpl);
    ADXB_SetExtDecSmpl(sjd->adxb, nsmpl);
}

void ADXSJD_TermSupply(ADXSJD_OBJ *sjd)
{
    ADXB_AhxTermSupply(sjd->adxb);
    ADXB_ExtTermSupply(sjd->adxb);
}

void ADXSJD_Start(ADXSJD_OBJ *sjd)
{
    sjd->hdrlen = 0;
    sjd->decnsmpl = 0;
    sjd->decdtlen = 0;
    sjd->decpos = 0;
    sjd->maxdecsmpl = INT_MAX;
    sjd->trapnsmpl = ADXSJD_NO_TRAP;
    sjd->trapcnt = 0;
    sjd->trapdtlen = 0;
    sjd->endonempty = 0;
    sjd->slnt = 0;
    sjd->dscd = 0;
    sjd->stat = ADXSJD_STAT_DECINFO;
}

void ADXSJD_Stop(ADXSJD_OBJ *sjd)
{
    ADXB_Stop(sjd->adxb);
    sjd->stat = ADXSJD_STAT_STOP;
}

#define HDR_MAX_LEN 0xc800 // the most bytes of sji the header is read from
#define HDR_MIN_LEN 16 // the bytes of the fields every ADX header has

// drop the zeros before the header, and read it. while the read finds no whole
// header, the bytes go back to sji for the next step to try again
static void adxsjd_decode_prep(ADXSJD_OBJ *sjd)
{
    SJ_OBJ *sj = sjd->sji;
    ADXB_OBJ *adxb = sjd->adxb;
    SJCK ck;
    SJCK part;
    int nzero;
    int hdrlen;
    int format;
    sj->vtbl->GetChunk(sj, SJ_LIN_DATA, HDR_MAX_LEN, &ck);
    for (nzero = 0; nzero < ck.len; nzero++) {
        if (ck.data[nzero] != 0) {
            break;
        }
    }
    if (nzero % 2 == 1) {
        sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &ck);
        if (adxb_get_err_off() == 0) {
            ADXERR_CallErrFunc2(ALIGNMENT_CODE_TEXT, ALIGNMENT_TEXT);
        }
        sjd->stat = ADXSJD_STAT_ERROR;
        return;
    }
    SJ_SplitChunk(&ck, nzero, &part, &ck);
    sj->vtbl->PutChunk(sj, SJ_LIN_FREE, &part);
    if (ck.len < HDR_MIN_LEN) {
        sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &ck);
        return;
    }
    hdrlen = ADXB_DecodeHeader(adxb, (char *)ck.data, ck.len);
    if (hdrlen == 0 || hdrlen > ck.len) {
        sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &ck);
        return;
    }
    if (hdrlen < 0) {
        if (adxb->def_format != 0) {
            ADXB_SetDefFmt(adxb);
            hdrlen = 0;
        } else {
            sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &ck);
            if (adxb_get_err_off() == 0) {
                ADXERR_CallErrFunc2(FORMAT_CODE_TEXT, FORMAT_TEXT);
            }
            sjd->stat = ADXSJD_STAT_ERROR;
            return;
        }
    }
    sjd->hdrlen = hdrlen;
    if (ADXB_GetFormat(adxb) == ADXB_FORMAT_AU) {
        sjd->endonempty = 1;
    }
    if (ADXB_GetFormat(adxb) == ADXB_FORMAT_SPSD) {
        memcpy(sjd->spsd, ck.data,
               ck.len < ADXSJD_SPSD_LEN ? ck.len : ADXSJD_SPSD_LEN);
    }
    // leave the headers in sji for the AHX and ADXB_FORMAT_EXT decoders to read
    format = ADXB_GetFormat(adxb);
    if (format == ADXB_FORMAT_AHX || format == ADXB_FORMAT_0B ||
        format == ADXB_FORMAT_0C || format == ADXB_FORMAT_EXT ||
        format == ADXB_FORMAT_0F) {
        sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &ck);
    } else {
        SJ_SplitChunk(&ck, hdrlen, &ck, &part);
        sj->vtbl->PutChunk(sj, SJ_LIN_FREE, &ck);
        sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &part);
    }
    sjd->stat = ADXSJD_STAT_DECODE;
}

#define RUN_MAX_LEN 0x4000 // the most bytes a run fills of each output
// nleft with no trap set. leave room below INT_MAX for ADXB to add one block of
// samples
#define NO_TRAP_LEFT 0x1fffffff

// give ADXB its next run's room, as ADXB_GETWR says
static short *adxsjd_get_wr(void *obj, int *wpos, int *nroom, int *nleft)
{
    ADXSJD_OBJ *sjd = obj;
    SJ_OBJ *rbf = sjd->sjo[0];
    unsigned char *buf;
    int i;
    int nsmpl;
    for (i = 0; i < ADXB_GetNumChan(sjd->adxb); i++) {
        sjd->sjo[i]->vtbl->GetChunk(sjd->sjo[i], SJ_LIN_FREE, RUN_MAX_LEN,
                                    &sjd->ock[i]);
    }
    buf = SJRBF_GetBufPtr(rbf);
    *wpos = (sjd->ock[0].data - buf) / ADXSJD_SAMPLE_BYTES;
    nsmpl = sjd->ock[0].len / ADXSJD_SAMPLE_BYTES;
    if (nsmpl >= sjd->maxdecsmpl) {
        nsmpl = sjd->maxdecsmpl;
    }
    *nroom = nsmpl;
    if (sjd->trapnsmpl >= 0) {
        *nleft = sjd->trapnsmpl - sjd->trapcnt;
    } else {
        *nleft = NO_TRAP_LEFT;
    }
    return ADXB_GetPcmBuf(sjd->adxb);
}

// output samples up to the stream end and return unused input and output space
void adxsjd_decexec_end(ADXSJD_OBJ *sjd)
{
    SJ_OBJ *sj = sjd->sji;
    ADXB_OBJ *adxb = sjd->adxb;
    int total = ADXB_GetTotalNumSmpl(adxb);
    int dtlen = ADXB_GetDecDtLen(adxb);
    int nsmpl = ADXB_GetDecNumSmpl(adxb);
    SJCK ck;
    SJCK rest;
    int i;
    if (nsmpl >= total - sjd->decpos) {
        nsmpl = total - sjd->decpos;
    }
    SJ_SplitChunk(&sjd->ick, dtlen, &ck, &rest);
    sj->vtbl->PutChunk(sj, SJ_LIN_FREE, &ck);
    sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &rest);
    for (i = 0; i < ADXB_GetNumChan(sjd->adxb); i++) {
        SJ_SplitChunk(&sjd->ock[i], nsmpl * ADXSJD_SAMPLE_BYTES, &ck, &rest);
        if (sjd->fltfunc != 0) {
            sjd->fltfunc(sjd->fltobj, i, ck.data, ck.len);
        }
        sjd->sjo[i]->vtbl->PutChunk(sjd->sjo[i], SJ_LIN_DATA, &ck);
        sjd->sjo[i]->vtbl->UngetChunk(sjd->sjo[i], SJ_LIN_FREE, &rest);
    }
    sjd->decnsmpl += nsmpl;
    sjd->decdtlen += dtlen;
    sjd->decpos += nsmpl;
    sjd->trapcnt += nsmpl;
    sjd->trapdtlen += dtlen;
    ADXB_EndDecode(adxb);
}

// add as much of slnt to each output as all have room for in one chunk
static void adxsjd_insert_silence(ADXSJD_OBJ *sjd)
{
    int nbyte = sjd->slnt * ADXSJD_SAMPLE_BYTES;
    SJCK ck;
    int i;
    int nsmpl;
    for (i = 0; i < sjd->maxnch; i++) {
        sjd->sjo[i]->vtbl->GetChunk(sjd->sjo[i], SJ_LIN_FREE, INT_MAX, &ck);
        if (nbyte >= ck.len) {
            nbyte = ck.len;
        }
        sjd->sjo[i]->vtbl->UngetChunk(sjd->sjo[i], SJ_LIN_FREE, &ck);
    }
    nsmpl = nbyte / ADXSJD_SAMPLE_BYTES;
    nbyte = nsmpl * ADXSJD_SAMPLE_BYTES;
    if (nbyte > 0) {
        for (i = 0; i < sjd->maxnch; i++) {
            sjd->sjo[i]->vtbl->GetChunk(sjd->sjo[i], SJ_LIN_FREE, nbyte, &ck);
            memset(ck.data, 0, nbyte);
            sjd->sjo[i]->vtbl->PutChunk(sjd->sjo[i], SJ_LIN_DATA, &ck);
        }
        sjd->slnt -= nsmpl;
    }
}

// drop as much of dscd from each output as all of them hold in one chunk
static void adxsjd_discard(ADXSJD_OBJ *sjd)
{
    int nbyte = sjd->dscd * ADXSJD_SAMPLE_BYTES;
    SJCK ck;
    int i;
    int nsmpl;
    for (i = 0; i < sjd->maxnch; i++) {
        sjd->sjo[i]->vtbl->GetChunk(sjd->sjo[i], SJ_LIN_DATA, INT_MAX, &ck);
        if (nbyte >= ck.len) {
            nbyte = ck.len;
        }
        sjd->sjo[i]->vtbl->UngetChunk(sjd->sjo[i], SJ_LIN_DATA, &ck);
    }
    nsmpl = nbyte / ADXSJD_SAMPLE_BYTES;
    nbyte = nsmpl * ADXSJD_SAMPLE_BYTES;
    if (nbyte > 0) {
        for (i = 0; i < sjd->maxnch; i++) {
            sjd->sjo[i]->vtbl->GetChunk(sjd->sjo[i], SJ_LIN_DATA, nbyte, &ck);
            sjd->sjo[i]->vtbl->PutChunk(sjd->sjo[i], SJ_LIN_FREE, &ck);
        }
        sjd->dscd -= nsmpl;
    }
}

int ADXSJD_GetDecDtLen(ADXSJD_OBJ *sjd)
{
    return sjd->decdtlen;
}

int ADXSJD_GetDecNumSmpl(ADXSJD_OBJ *sjd)
{
    return sjd->decnsmpl;
}

void ADXSJD_SetDecPos(ADXSJD_OBJ *sjd, int pos)
{
    sjd->decpos = pos;
}

void ADXSJD_SetLnkSw(ADXSJD_OBJ *sjd, int sw)
{
    sjd->lnksw = sw;
}

void ADXSJD_EntryTrapFunc(ADXSJD_OBJ *sjd, AdxsjdTrapFunc func, void *obj)
{
    sjd->trapfunc = func;
    sjd->trapobj = obj;
}

void ADXSJD_SetTrapNumSmpl(ADXSJD_OBJ *sjd, int nsmpl)
{
    sjd->trapnsmpl = nsmpl;
}

void ADXSJD_SetTrapCnt(ADXSJD_OBJ *sjd, int cnt)
{
    sjd->trapcnt = cnt;
}

void ADXSJD_SetTrapDtLen(ADXSJD_OBJ *sjd, int len)
{
    sjd->trapdtlen = len;
}

int ADXSJD_GetFormat(ADXSJD_OBJ *sjd)
{
    return ADXB_GetFormat(sjd->adxb);
}

int ADXSJD_GetSfreq(ADXSJD_OBJ *sjd)
{
    return ADXB_GetSfreq(sjd->adxb);
}

int ADXSJD_GetNumChan(ADXSJD_OBJ *sjd)
{
    return ADXB_GetNumChan(sjd->adxb);
}

int ADXSJD_GetOutBps(ADXSJD_OBJ *sjd)
{
    return ADXB_GetOutBps(sjd->adxb);
}

int ADXSJD_GetBlkSmpl(ADXSJD_OBJ *sjd)
{
    return ADXB_GetBlkSmpl(sjd->adxb);
}

int ADXSJD_GetTotalNumSmpl(ADXSJD_OBJ *sjd)
{
    return ADXB_GetTotalNumSmpl(sjd->adxb);
}

int ADXSJD_GetNumLoop(ADXSJD_OBJ *sjd)
{
    return ADXB_GetNumLoop(sjd->adxb);
}

int ADXSJD_GetLpStartPos(ADXSJD_OBJ *sjd)
{
    return ADXB_GetLpStartPos(sjd->adxb);
}

int ADXSJD_GetLpStartOfst(ADXSJD_OBJ *sjd)
{
    if (sjd == 0) {
        return 0;
    }
    return ADXB_GetLpStartOfst(sjd->adxb);
}

int ADXSJD_GetLpEndPos(ADXSJD_OBJ *sjd)
{
    return ADXB_GetLpEndPos(sjd->adxb);
}

int ADXSJD_GetLpEndOfst(ADXSJD_OBJ *sjd)
{
    return ADXB_GetLpEndOfst(sjd->adxb);
}

short ADXSJD_GetDefOutVol(ADXSJD_OBJ *sjd)
{
    if (ADXB_GetAinfLen(sjd->adxb) > 0 &&
        (sjd->stat == ADXSJD_STAT_DECODE || sjd->stat == ADXSJD_STAT_DECEND)) {
        return ADXB_GetDefOutVol(sjd->adxb);
    }
    return 0;
}

short ADXSJD_GetDefPan(ADXSJD_OBJ *sjd, int ch)
{
    if (ADXB_GetAinfLen(sjd->adxb) > 0 &&
        (sjd->stat == ADXSJD_STAT_DECODE || sjd->stat == ADXSJD_STAT_DECEND)) {
        return ADXB_GetDefPan(sjd->adxb, ch);
    }
    return ADXT_PAN_AUTO;
}

void *ADXSJD_GetSpsdInfo(ADXSJD_OBJ *sjd)
{
    return sjd->spsd;
}

void ADXSJD_TakeSnapshot(ADXSJD_OBJ *sjd)
{
    ADXB_TakeSnapshot(sjd->adxb);
}

void ADXSJD_RestoreSnapshot(ADXSJD_OBJ *sjd)
{
    ADXB_RestoreSnapshot(sjd->adxb);
}

ADXSJD_OBJ *ADXSJD_Create(SJ_OBJ *sji, int maxnch, SJ_OBJ **sjo)
{
    ADXSJD_OBJ *sjd;
    SJ_OBJ *rbf = sjo[0];
    unsigned char *buf;
    int pcmbsize;
    int xsmpl;
    int i;
    for (i = 0; i < ADXSJD_OBJ_MAX; i++) {
        if (adxsjd_obj[i].used == 0) {
            break;
        }
    }
    if (i == ADXSJD_OBJ_MAX) {
        return 0;
    }
    sjd = &adxsjd_obj[i];
    buf = SJRBF_GetBufPtr(rbf);
    pcmbsize = SJRBF_GetBufSize(rbf) / ADXSJD_SAMPLE_BYTES;
    xsmpl = SJRBF_GetXtrSize(rbf) / ADXSJD_SAMPLE_BYTES;
    sjd->adxb = ADXB_Create(maxnch, (short *)buf, pcmbsize, pcmbsize + xsmpl);
    if (sjd->adxb == 0) {
        return 0;
    }
    ADXB_EntryGetWrFunc(sjd->adxb, adxsjd_get_wr, sjd);
    sjd->sji = sji;
    sjd->maxnch = maxnch;
    for (i = 0; i < maxnch; i++) {
        sjd->sjo[i] = sjo[i];
    }
    sjd->stat = ADXSJD_STAT_STOP;
    sjd->hdrlen = 0;
    sjd->decnsmpl = 0;
    sjd->decdtlen = 0;
    sjd->decpos = 0;
    sjd->maxdecsmpl = INT_MAX;
    sjd->trapnsmpl = ADXSJD_NO_TRAP;
    sjd->trapcnt = 0;
    sjd->trapdtlen = 0;
    sjd->endonempty = 0;
    sjd->slnt = 0;
    sjd->dscd = 0;
    sjd->trapfunc = 0;
    sjd->trapobj = 0;
    sjd->fltfunc = 0;
    sjd->fltobj = 0;
    sjd->used = 1;
    return sjd;
}

// start a run, once channel 0's output has room for a block. the decoder ends
// instead at an ADX footer, at the stream's last sample or, for AU, once sji is
// empty
void adxsjd_decexec_start(ADXSJD_OBJ *sjd)
{
    ADXB_OBJ *adxb = sjd->adxb;
    SJ_OBJ *sj = sjd->sji;
    SJCK rest;
    int len;
    int i;
    int blksmpl;
    if (sjd->trapnsmpl >= 0 && sjd->trapcnt >= sjd->trapnsmpl &&
        sjd->trapfunc != 0) {
        sjd->trapfunc(sjd->trapobj);
    }
    if (sjd->endonempty == 1) {
        if (sj->vtbl->GetNumData(sj, SJ_LIN_DATA) == 0) {
            sjd->stat = ADXSJD_STAT_DECEND;
            return;
        }
    }
    sj->vtbl->GetChunk(sj, SJ_LIN_DATA, INT_MAX, &sjd->ick);
    if (ADXB_GetFormat(adxb) == ADXB_FORMAT_ADX &&
        sjd->ick.len >= ADX_PREFIX_LEN &&
        (unsigned short)ADX_SWAP16(*(unsigned short *)sjd->ick.data) ==
            ADX_END_MARK) {
        short ftrlen;
        sjd->stat = ADXSJD_STAT_DECEND;
        // @bug logic: ADX_DecodeFooter fails if ick holds fewer than 16 bytes.
        // the failure path never returns ick to sji, leaving those bytes off
        // both lines until reset
        if (ADX_DecodeFooter((char *)sjd->ick.data, sjd->ick.len, &ftrlen) ==
            0) {
            if (ftrlen > sjd->ick.len) {
                sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &sjd->ick);
                return;
            }
            SJ_SplitChunk(&sjd->ick, ftrlen, &sjd->ick, &rest);
            sj->vtbl->PutChunk(sj, SJ_LIN_FREE, &sjd->ick);
            sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &rest);
        }
        if (sjd->lnksw != 0) {
            sj->vtbl->GetChunk(sj, SJ_LIN_DATA, INT_MAX, &sjd->ick);
            while (sjd->ick.len != 0) {
                len = sjd->ick.len;
                for (i = 0; i < sjd->ick.len; i++) {
                    if (sjd->ick.data[i] != 0) {
                        break;
                    }
                }
                SJ_SplitChunk(&sjd->ick, i, &sjd->ick, &rest);
                sj->vtbl->PutChunk(sj, SJ_LIN_FREE, &sjd->ick);
                sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &rest);
                if (i < len) {
                    return;
                }
                sj->vtbl->GetChunk(sj, SJ_LIN_DATA, INT_MAX, &sjd->ick);
            }
        }
        return;
    }
    if (sjd->decpos >= ADXB_GetTotalNumSmpl(sjd->adxb)) {
        sjd->stat = ADXSJD_STAT_DECEND;
        sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &sjd->ick);
        return;
    }
    blksmpl = ADXB_GetBlkSmpl(sjd->adxb);
    if (sjd->sjo[0]->vtbl->GetNumData(sjd->sjo[0], SJ_LIN_FREE) /
            ADXSJD_SAMPLE_BYTES <
        blksmpl) {
        sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &sjd->ick);
        return;
    }
    // the decoders of these two formats read sji themselves
    if (ADXB_GetFormat(adxb) == ADXB_FORMAT_AHX) {
        sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &sjd->ick);
    }
    if (ADXB_GetFormat(adxb) == ADXB_FORMAT_EXT) {
        sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &sjd->ick);
    }
    ADXB_EntryData(adxb, sjd->ick.data, sjd->ick.len);
    ADXB_Start(adxb);
}

static void adxsjd_decode_exec(ADXSJD_OBJ *sjd)
{
    ADXB_OBJ *adxb = sjd->adxb;
    int total;
    int dtlen;
    int nsmpl;
    if (ADXB_GetStat(adxb) == ADXB_STAT_STOP) {
        adxsjd_decexec_start(sjd);
    }
    ADXB_ExecHndl(adxb);
    if (ADXB_GetStat(adxb) == ADXB_STAT_END) {
        adxsjd_decexec_end(sjd);
    }
    if (adxb->format == ADXB_FORMAT_AHX || adxb->format == ADXB_FORMAT_EXT ||
        adxb->format == ADXB_FORMAT_0B || adxb->format == ADXB_FORMAT_0C ||
        adxb->format == ADXB_FORMAT_0F) {
        // @hack redundant: adxb read again, though the local holds it
        adxb = sjd->adxb;
        total = ADXB_GetTotalNumSmpl(adxb);
        dtlen = ADXB_GetDecDtLen(adxb);
        nsmpl = ADXB_GetDecNumSmpl(adxb);
        if (nsmpl >= total - sjd->decpos) {
            nsmpl = total - sjd->decpos;
        }
        sjd->decnsmpl += nsmpl;
        sjd->decdtlen += dtlen;
        sjd->decpos += nsmpl;
    }
}

void ADXSJD_ExecHndl(ADXSJD_OBJ *sjd)
{
    if (sjd->slnt > 0) {
        sj_lock();
        adxsjd_insert_silence(sjd);
        sj_unlock();
    }
    if (sjd->stat == ADXSJD_STAT_DECODE) {
        adxsjd_decode_exec(sjd);
    } else if (sjd->stat == ADXSJD_STAT_DECINFO) {
        adxsjd_decode_prep(sjd);
    }
    if (sjd->dscd > 0) {
        sj_lock();
        adxsjd_discard(sjd);
        sj_unlock();
    }
}

void ADXSJD_ExecServer(void)
{
    int i;
    for (i = 0; i < ADXSJD_OBJ_MAX; i++) {
        if (adxsjd_obj[i].used == 1) {
            ADXSJD_ExecHndl(&adxsjd_obj[i]);
        }
    }
}
