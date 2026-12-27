// ADXB's pool of decoders. a decoder reads a stream's header in whichever
// format it is, handles the keys an encrypted stream asks for, and runs ADX's
// blocks through an ADXPD expander

#include <cri_adxt.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include "adx/adx_header.h"
#include "adx/adxb.h"
#include "adx/adxerr.h"
#include "adx/adxpd.h"
#include "adx/adxb/text.inc"

// adxb_ahx_keys_func receives the keys requested by the AHX header
typedef struct AdxbAhxKeys {
    short unk_00; // set to 0. nothing reads it
    short keys[3];
} AdxbAhxKeys;
typedef void (*AdxbAhxKeysFunc)(void *ahx, AdxbAhxKeys *keys);

#define KEY_PRIME_COUNT 1024

// the primes the keys are made from, in ascending order
const short adxb_key_primes[KEY_PRIME_COUNT] = {
#include "adx/adxb/adxb_key_primes.inc"
};

// the version text of a library that names itself SKG. nothing reads it
char *skg_build = SKG_BUILD_TEXT;

// the ADXB_Init calls, or 1 once adxb_make_keys has run without one
int adxb_init_cnt = 0;

// told each AHX stream's keys. nothing sets it
AdxbAhxKeysFunc adxb_ahx_keys_func = 0;

// the keys a decoder takes when its own are all 0. nothing sets them
short adxb_def_key0 = 0;
short adxb_def_key1 = 0;
short adxb_def_key2 = 0;

int adxb_err_off = 0;

ADXB_OBJ adxb_obj[ADXB_OBJ_MAX];

int ADXB_GetLpEndPos(ADXB_OBJ *adxb)
{
    return adxb->lp_end_pos;
}

int ADXB_GetStat(ADXB_OBJ *adxb)
{
    return adxb->stat;
}

int adxb_get_err_off(void)
{
    return adxb_err_off;
}

// a decoder's default ADXB_GETWR and ADXB_ADDWR fill pcmbuf from its start
static short *adxb_DefGetWr(void *obj, int *wpos, int *nroom, int *nleft)
{
    ADXB_OBJ *adxb = obj;
    *wpos = adxb->wpos;
    *nroom = adxb->pcmbsize - adxb->wpos;
    *nleft = adxb->total - adxb->nsmpl;
    return adxb->pcmbuf;
}

static void adxb_DefAddWr(void *obj, int dtlen, int nsmpl)
{
    ADXB_OBJ *adxb = obj;
    adxb->wpos += nsmpl;
    adxb->nsmpl += nsmpl;
}

void ADXB_Destroy(ADXB_OBJ *adxb)
{
    ADXPD_OBJ *xpd;
    if (adxb != 0) {
        // @hack redundant: adxb->xpd and used cleared, which memset clears,
        // and the local that keeps xpd for the call
        xpd = adxb->xpd;
        adxb->xpd = 0;
        ADXPD_Destroy(xpd);
        memset(adxb, 0, sizeof(ADXB_OBJ));
        adxb->used = 0;
    }
}

// prime seeds for the three keys
#define KEY0_SEED 0x4a1d
#define KEY1_SEED 0x53ff
#define KEY2_SEED 0x5dc1

// make the three keys of the length characters at text, and return 0. a null
// text of no characters makes keys of 0
int adxb_make_keys(char *text, int length, short *key0, short *key1,
                   short *key2)
{
    short k0;
    short k1;
    short k2;
    int i;
    if (adxb_init_cnt == 0) {
        adxb_init_cnt = 1;
    }
    *key0 = 0;
    *key1 = 0;
    *key2 = 0;
    if (text == 0 && length <= 0) {
        return 0;
    }
    k0 = KEY0_SEED;
    for (i = 0; i < length; i++) {
        k0 = adxb_key_primes[adxb_key_primes[text[i] - CHAR_MIN] * k0 %
                             KEY_PRIME_COUNT];
    }
    k1 = KEY1_SEED;
    for (i = 0; i < length; i++) {
        k1 = adxb_key_primes[adxb_key_primes[text[i] - CHAR_MIN] * k1 %
                             KEY_PRIME_COUNT];
    }
    k2 = KEY2_SEED;
    for (i = 0; i < length; i++) {
        k2 = adxb_key_primes[adxb_key_primes[text[i] - CHAR_MIN] * k2 %
                             KEY_PRIME_COUNT];
    }
    *key0 = k0;
    *key1 = k1;
    *key2 = k2;
    return 0;
}

// the rate and the block that ADXB_SetDefFmt gives a stream
#define DEF_SFREQ 48000
#define DEF_BLKLEN 0x7f
#define DEF_BLKSMPL 0x400

void ADXB_SetDefFmt(ADXB_OBJ *adxb)
{
    adxb->unk_02 = 1;
    adxb->sfreq = DEF_SFREQ;
    adxb->nch = 2;
    adxb->bps = 16;
    adxb->total = INT_MAX;
    adxb->blklen = DEF_BLKLEN;
    adxb->blksmpl = DEF_BLKSMPL;
    adxb->format = adxb->def_format;
    adxb->dec_nch = 2;
    adxb->dec_blklen = DEF_BLKLEN;
    adxb->dec_blksmpl = adxb->blksmpl;
    adxb->dec_pcmbuf = adxb->pcmbuf;
    adxb->dec_pcmbsize = adxb->pcmbsize;
    adxb->dec_pcmbdist = adxb->pcmbdist;
    adxb->wpos = 0;
    adxb->cof = 0;
    adxb->nloop = 0;
    adxb->lp_type = 0;
    adxb->lp_ins_nsmpl = 0;
    adxb->lp_start_pos = 0;
    adxb->lp_start_ofst = 0;
    adxb->lp_end_pos = 0;
    adxb->lp_end_ofst = 0;
    adxb->nsmpl = 0;
}

void ADXB_EntryGetWrFunc(ADXB_OBJ *adxb, ADXB_GETWR func, void *obj)
{
    adxb->get_wr = func;
    adxb->get_obj = obj;
}

short *ADXB_GetPcmBuf(ADXB_OBJ *adxb)
{
    return adxb->pcmbuf;
}

int ADXB_GetFormat(ADXB_OBJ *adxb)
{
    return adxb->format;
}

int ADXB_GetSfreq(ADXB_OBJ *adxb)
{
    return adxb->sfreq;
}

int ADXB_GetNumChan(ADXB_OBJ *adxb)
{
    if (adxb == 0) {
        ADXERR_CallErrFunc1(GET_NUM_CHAN_NULL_TEXT);
        return -1;
    }
    return adxb->nch;
}

int ADXB_GetOutBps(ADXB_OBJ *adxb)
{
    // @hack redundant: the ADX test, since the last line returns 16 anyway
    if (adxb->format == ADXB_FORMAT_ADX) {
        return 16;
    }
    // @bug logic: ADXB writes 16-bit samples but ADXT sends the original 4- or
    // 8-bit depth to the renderer. MWSND divides by zero when reading position
    // at 4 bits and counts each sample as one byte at 8 bits
    if (adxb->format == ADXB_FORMAT_SPSD) {
        if (adxb->pcm_encoding == ADXB_PCM4) {
            return 4;
        }
        if (adxb->pcm_encoding == ADXB_PCM8) {
            return 8;
        }
        return 16;
    }
    if (adxb->format == ADXB_FORMAT_WAV) {
        return adxb->pcm_encoding == ADXB_PCM4 ? 4 : 16;
    }
    return 16;
}

int ADXB_GetTotalNumSmpl(ADXB_OBJ *adxb)
{
    return adxb->total;
}

int ADXB_GetNumLoop(ADXB_OBJ *adxb)
{
    return adxb->nloop;
}

int ADXB_GetLpStartPos(ADXB_OBJ *adxb)
{
    return adxb->lp_start_pos;
}

int ADXB_GetLpStartOfst(ADXB_OBJ *adxb)
{
    if (adxb == 0) {
        return 0;
    }
    return adxb->lp_start_ofst;
}

int ADXB_GetLpEndOfst(ADXB_OBJ *adxb)
{
    return adxb->lp_end_ofst;
}

int ADXB_GetAinfLen(ADXB_OBJ *adxb)
{
    return adxb->ainf_len;
}

short ADXB_GetDefOutVol(ADXB_OBJ *adxb)
{
    return adxb->def_outvol;
}

short ADXB_GetDefPan(ADXB_OBJ *adxb, int ch)
{
    return adxb->def_pan[ch];
}

void ADXB_TakeSnapshot(ADXB_OBJ *adxb)
{
    ADXPD_GetDly(adxb->xpd, adxb->snap_dly0, adxb->snap_dly1);
    ADXPD_GetExtPrm(adxb->xpd, &adxb->snap_key[0], &adxb->snap_key[1],
                    &adxb->snap_key[2]);
}

void ADXB_RestoreSnapshot(ADXB_OBJ *adxb)
{
    ADXPD_SetDly(adxb->xpd, adxb->snap_dly0, adxb->snap_dly1);
    ADXPD_SetExtPrm(adxb->xpd, adxb->snap_key[0], adxb->snap_key[1],
                    adxb->snap_key[2]);
}

#define KEYS_VERSION 4 // the first version whose flags ask for keys
// width of the hexadecimal sample count in TOTAL_FORMAT_TEXT
#define TOTAL_DIGITS 8

// get the keys a header's version and flags ask for, or 0 for none
// @hack redundant: the result, always 0, and both callers' tests of it
static int adxb_get_keys(ADXB_OBJ *adxb, unsigned char ver, unsigned char flags,
                         int total, short *key0, short *key1, short *key2)
{
    char text[16];
    if (ver >= KEYS_VERSION) {
        if (flags >= ADX_KEYS_FROM_TOTAL) {
            sprintf(text, TOTAL_FORMAT_TEXT, total);
            adxb_make_keys(text, TOTAL_DIGITS, key0, key1, key2);
            return 0;
        }
        if (flags >= ADX_KEYS_OWN) {
            if (adxb->key[0] == 0 && adxb->key[1] == 0 && adxb->key[2] == 0) {
                adxb->key[0] = adxb_def_key0;
                adxb->key[1] = adxb_def_key1;
                adxb->key[2] = adxb_def_key2;
            }
            *key0 = adxb->key[0];
            *key1 = adxb->key[1];
            *key2 = adxb->key[2];
            return 0;
        }
    }
    *key0 = 0;
    *key1 = 0;
    *key2 = 0;
    return 0;
}

void ADXB_EntryData(ADXB_OBJ *adxb, unsigned char *ibuf, int ibuflen)
{
    adxb->unk_74 = 0;
    // @hack spelling: set ibuf in each arm instead of once before them
    // @bug arithmetic: nothing checks the divisors. an ADX header with blklen 0
    // faults here, as does a PCM header with bps under 8 or nch 0
    if (adxb->format == ADXB_FORMAT_ADX) {
        adxb->ibuf = ibuf;
        adxb->nblk = ibuflen / adxb->blklen;
    } else {
        adxb->ibuf = ibuf;
        adxb->nblk = ibuflen / (adxb->bps / CHAR_BIT * adxb->nch);
    }
    adxb->dec.nsmpl = 0;
    adxb->dec.dtlen = 0;
    adxb->unk_ec = 0;
    adxb->dec_dtlen_told = 0;
}

void ADXB_Start(ADXB_OBJ *adxb)
{
    if (adxb->stat == ADXB_STAT_STOP) {
        adxb->stat = ADXB_STAT_PREP;
    }
}

void ADXB_Stop(ADXB_OBJ *adxb)
{
    ADXPD_Stop(adxb->xpd);
    adxb->stat = ADXB_STAT_STOP;
}

void ADXB_EndDecode(ADXB_OBJ *adxb)
{
    if (adxb->stat == ADXB_STAT_END) {
        ADXPD_Reset(adxb->xpd);
        adxb->wpos = 0;
        adxb->stat = ADXB_STAT_STOP;
    }
}

int ADXB_GetDecDtLen(ADXB_OBJ *adxb)
{
    return adxb->dec.dtlen;
}

int ADXB_GetDecNumSmpl(ADXB_OBJ *adxb)
{
    return adxb->dec.nsmpl;
}

// start the expander on as many blocks of each channel as the input, the
// room and nleft allow. the block that reaches nleft runs padding samples
// past it, and the room is stretched to take them. a block may start before
// the buffer's end and run past it, for adxb_end_run to wrap
void ADXB_EvokeDecode(ADXB_OBJ *adxb)
{
    AdxbWr *wr = &adxb->wr;
    // @bug arithmetic: nothing tests nch, and a header's 0 faults here
    int blocks = adxb->nblk / adxb->dec_nch;
    int blksmpl = adxb->dec_blksmpl;
    int wpos = wr->wpos;
    int room = wr->nroom;
    int left = wr->nleft;
    int pcmbsize = adxb->dec_pcmbsize;
    // @bug arithmetic: blksmpl is an unchecked divisor. ADX_DecodeInfo returns
    // zero samples per block when bps is zero or exceeds the available sample
    // bits
    int left_blocks = (left + blksmpl - 1) / blksmpl;
    int padding = blksmpl - (left + blksmpl - 1) % blksmpl - 1;
    int ring_blocks = (pcmbsize - wpos + blksmpl - 1) / blksmpl;
    short *obuf;
    ADXPD_OBJ *xpd;
    // @hack redundant: ring_blocks grows only when left_blocks is already
    // smaller, so the minimum stays the same
    if (left_blocks < ring_blocks &&
        ring_blocks * blksmpl - padding + wpos < pcmbsize) {
        ring_blocks++;
    }
    if (left < room) {
        room += padding;
    }
    if (blocks > room / blksmpl) {
        blocks = room / blksmpl;
    }
    if (blocks > left_blocks) {
        blocks = left_blocks;
    }
    if (blocks > ring_blocks) {
        blocks = ring_blocks;
    }
    xpd = adxb->xpd;
    if (adxb->dec_nch == 2) {
        obuf = adxb->dec_pcmbuf + adxb->wr.wpos;
        ADXPD_EntrySte(xpd, adxb->ibuf, blocks * 2, obuf,
                       obuf + adxb->dec_pcmbdist);
        ADXPD_Start(xpd);
    } else {
        obuf = adxb->dec_pcmbuf + adxb->wr.wpos;
        ADXPD_EntryMono(xpd, adxb->ibuf, blocks, obuf, 0);
        ADXPD_Start(xpd);
    }
}

static void adxb_copy_samples(short *to, short *from, int nsmpl)
{
    int i;
    for (i = 0; i < nsmpl; i++) {
        *to++ = *from++;
    }
}

// copy the nsmpl samples each channel wrote past pcmbsize to its start
void ADXB_CopyExtraBufSte(short *pcmbuf, int pcmbsize, int pcmbdist, int nsmpl)
{
    adxb_copy_samples(pcmbuf, pcmbuf + pcmbsize, nsmpl);
    adxb_copy_samples(pcmbuf + pcmbdist, pcmbuf + pcmbsize + pcmbdist, nsmpl);
}

// set dec to the counts of what the expander run decoded, and copy any output
// past the buffer end to the buffer start. the block that reaches nleft counts
// only up to it
void adxb_end_run(ADXB_OBJ *adxb)
{
    int blklen = adxb->dec_blklen;
    int blksmpl = adxb->dec_blksmpl;
    int left = adxb->wr.nleft;
    short *pcmbuf = adxb->dec_pcmbuf;
    int wpos = adxb->wr.wpos;
    int pcmbsize = adxb->pcmbsize;
    int pcmbdist = adxb->pcmbdist;
    int nblk = ADXPD_GetNumBlk(adxb->xpd);
    int nsmpl = nblk * blksmpl / adxb->dec_nch;
    int left_blocks = (left + blksmpl - 1) / blksmpl;
    int padding = blksmpl - (left + blksmpl - 1) % blksmpl - 1;
    AdxbDecoded *dec = &adxb->dec;
    if (left_blocks * adxb->dec_nch <= nblk) {
        nsmpl -= padding;
    }
    dec->nsmpl = nsmpl;
    dec->dtlen = nblk * blklen;
    wpos += nsmpl;
    if (wpos >= pcmbsize) {
        wpos -= pcmbsize;
        if (adxb->dec_nch == 2) {
            ADXB_CopyExtraBufSte(pcmbuf, pcmbsize, pcmbdist, wpos);
        } else {
            adxb_copy_samples(pcmbuf, pcmbuf + pcmbsize, wpos);
        }
    }
}

void ADXB_ExecOneAdx(ADXB_OBJ *adxb)
{
    if (adxb->stat == ADXB_STAT_PREP &&
        ADXPD_GetStat(adxb->xpd) == ADXPD_STAT_STOP) {
        adxb->get_wr(adxb->get_obj, &adxb->wr.wpos, &adxb->wr.nroom,
                     &adxb->wr.nleft);
        ADXB_EvokeDecode(adxb);
        adxb->stat = ADXB_STAT_EXEC;
    }
    if (adxb->stat == ADXB_STAT_EXEC) {
        ADXPD_ExecHndl(adxb->xpd);
        if (ADXPD_GetStat(adxb->xpd) == ADXPD_STAT_END) {
            adxb_end_run(adxb);
            ADXPD_Reset(adxb->xpd);
            adxb->add_wr(adxb->add_obj, adxb->dec.dtlen, adxb->dec.nsmpl);
            adxb->stat = ADXB_STAT_END;
        }
    }
}

void ADXB_Init(void)
{
    ADXPD_Init();
    adxb_init_cnt++;
    memset(adxb_obj, 0, sizeof(adxb_obj));
    adxb_err_off = 0;
}

ADXB_OBJ *ADXB_Create(int maxnch, short *pcmbuf, int pcmbsize, int pcmbdist)
{
    ADXB_OBJ *adxb;
    int i;
    for (i = 0; i < ADXB_OBJ_MAX; i++) {
        if (adxb_obj[i].used == 0) {
            break;
        }
    }
    if (i == ADXB_OBJ_MAX) {
        return 0;
    }
    adxb = &adxb_obj[i];
    memset(adxb, 0, sizeof(ADXB_OBJ));
    adxb->used = 1;
    adxb->xpd = ADXPD_Create();
    if (adxb->xpd == 0) {
        ADXB_Destroy(adxb);
        return 0;
    }
    adxb->maxnch = maxnch;
    adxb->pcmbuf = pcmbuf;
    adxb->pcmbsize = pcmbsize;
    adxb->pcmbdist = pcmbdist;
    adxb->def_pan[0] = ADXT_PAN_AUTO;
    adxb->def_pan[1] = ADXT_PAN_AUTO;
    adxb->get_wr = adxb_DefGetWr;
    adxb->get_obj = adxb;
    adxb->add_wr = adxb_DefAddWr;
    adxb->add_obj = adxb;
    // @hack redundant: these three clears, which the memset above has made
    adxb->ainf_len = 0;
    adxb->def_outvol = 0;
    memset(adxb->ainf_id, 0, sizeof(adxb->ainf_id));
    return adxb;
}

// the last of ADX's encodings. an encoding past it is AHX's
#define ADX_ENC_LAST 4
// the bytes of an AHX block of one channel
#define AHX_BLKLEN 0xc0

int ADXB_DecodeHeaderAdx(ADXB_OBJ *adxb, char *hdr, int size)
{
    short hdrlen;
    unsigned char ver;
    unsigned char flags;
    short key0;
    short key1;
    short key2;
    short dly0[2];
    short dly1[2];
    AdxbAhxKeys ahx;
    adxb->unk_02 = 1;
    if (ADX_DecodeInfo(hdr, size, &hdrlen, &adxb->enc, &adxb->bps,
                       &adxb->blklen, &adxb->nch, &adxb->sfreq, &adxb->total,
                       &adxb->blksmpl) < 0) {
        return 0;
    }
    if (adxb->enc > ADX_ENC_LAST) {
        if (adxb->ahx == 0) {
            ADXERR_CallErrFunc2(NO_AHX_CODE_TEXT, NO_AHX_TEXT);
            return -1;
        }
        adxb->blklen = adxb->nch * AHX_BLKLEN;
        adxb->bps = 8;
        adxb->blksmpl = ADXB_AHX_BLKSMPL;
        adxb->format = ADXB_FORMAT_AHX;
        adxb->cof = 0;
        adxb->nloop = 0;
        adxb->lp_type = 0;
        adxb->lp_ins_nsmpl = 0;
        adxb->lp_start_pos = 0;
        adxb->lp_start_ofst = 0;
        adxb->lp_end_pos = 0;
        adxb->lp_end_ofst = 0;
        adxb->nsmpl = 0;
        if (ADX_DecodeInfoExVer(hdr, size, &ver, &flags) < 0) {
            return 0;
        }
        ahx.unk_00 = 0;
        if (adxb_get_keys(adxb, ver, flags, adxb->total, &ahx.keys[0],
                          &ahx.keys[1], &ahx.keys[2]) < 0) {
            return -1;
        }
        if (adxb_ahx_keys_func != 0) {
            adxb_ahx_keys_func(adxb->ahx, &ahx);
        }
    } else {
        if (ADX_DecodeInfoExVer(hdr, size, &ver, &flags) < 0) {
            return 0;
        }
        if (adxb_get_keys(adxb, ver, flags, adxb->total, &key0, &key1, &key2) <
            0) {
            return -1;
        }
        ADXPD_SetExtPrm(adxb->xpd, key0, key1, key2);
        if (ADX_DecodeInfoExADPCM2(hdr, size, &adxb->cof) < 0) {
            return 0;
        }
        if (ADX_DecodeInfoExIdly(hdr, size, dly0, dly1) < 0) {
            return 0;
        }
        ADXPD_SetCoef(adxb->xpd, adxb->sfreq, adxb->cof);
        ADXPD_SetDly(adxb->xpd, dly0, dly1);
        ADX_DecodeInfoExLoop(hdr, size, &adxb->lp_ins_nsmpl, &adxb->nloop,
                             &adxb->lp_type, &adxb->lp_start_pos,
                             &adxb->lp_start_ofst, &adxb->lp_end_pos,
                             &adxb->lp_end_ofst);
        ADX_DecodeInfoAinf(hdr, size, &adxb->ainf_len, adxb->ainf_id,
                           &adxb->def_outvol, adxb->def_pan);
        adxb->format = ADXB_FORMAT_ADX;
    }
    adxb->dec_nch = adxb->nch;
    adxb->dec_blklen = adxb->blklen;
    adxb->dec_blksmpl = adxb->blksmpl;
    adxb->dec_pcmbuf = adxb->pcmbuf;
    adxb->dec_pcmbsize = adxb->pcmbsize;
    adxb->dec_pcmbdist = adxb->pcmbdist;
    adxb->wpos = 0;
    return hdrlen;
}

int ADXB_DecodeHeader(ADXB_OBJ *adxb, char *hdr, int size)
{
    adxb->ainf_len = 0;
    adxb->def_outvol = 0;
    adxb->def_pan[0] = ADXT_PAN_AUTO;
    adxb->def_pan[1] = ADXT_PAN_AUTO;
    memset(adxb->ainf_id, 0, sizeof(adxb->ainf_id));
    if (ADX_BE16(hdr) == ADX_MARK) {
        return ADXB_DecodeHeaderAdx(adxb, hdr, size);
    }
    if (ADXB_CheckSpsd(hdr)) {
        return ADXB_DecodeHeaderSpsd(adxb, hdr, size);
    }
    if (ADXB_CheckWav(hdr)) {
        return ADXB_DecodeHeaderWav(adxb, hdr, size);
    }
    if (ADXB_CheckAiff(hdr)) {
        return ADXB_DecodeHeaderAiff(adxb, hdr, size);
    }
    if (ADXB_CheckAu(hdr)) {
        return ADXB_DecodeHeaderAu(adxb, hdr, size);
    }
    return adxb_decode_header_ext(adxb, hdr, size);
}

void ADXB_ExecHndl(ADXB_OBJ *adxb)
{
    if (adxb->format == ADXB_FORMAT_ADX) {
        ADXB_ExecOneAdx(adxb);
    } else if (adxb->format == ADXB_FORMAT_AHX) {
        adxb_exec_ahx(adxb);
    } else if (adxb->format == ADXB_FORMAT_SPSD) {
        ADXB_ExecOneWav16(adxb);
    } else if (adxb->format == ADXB_FORMAT_AIFF) {
        ADXB_ExecOneAiff(adxb);
    } else if (adxb->format == ADXB_FORMAT_AU) {
        ADXB_ExecOneAu(adxb);
    } else if (adxb->format == ADXB_FORMAT_WAV) {
        ADXB_ExecOneWav(adxb);
    } else if (adxb->format == ADXB_FORMAT_EXT) {
        adxb_exec_ext(adxb);
    }
    if (adxb->dec_func != 0) {
        AdxbDecoded told;
        int dtlen;
        told.dtlen = adxb->dec.dtlen - adxb->dec_dtlen_told;
        told.nsmpl = adxb->dec.nsmpl;
        dtlen = told.dtlen;
        if (dtlen < 0) {
            dtlen += INT_MAX;
        }
        adxb->dec_func(adxb->dec_obj, dtlen,
                       adxb->nch * told.nsmpl * sizeof(short));
        adxb->dec_dtlen_told = adxb->dec.dtlen;
    }
}

int ADXB_GetBlkSmpl(ADXB_OBJ *adxb)
{
    return adxb->blksmpl;
}
