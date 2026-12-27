// MWRNA writes samples from the joint to the sound port and counts them on a
// later pass once the port accepts them. if playback continues with transfers
// disabled, the renderer pads the remaining buffer with silence

#include <limits.h>
#include <math.h>
#include <sj.h>
#include <stdlib.h>
#include <string.h>
#include "adx/mwerr.h"
#include "adx/mwrna.h"
#include "adx/mwsnd.h"
#include "adx/rnadmy.h"
#include "adx/sj.h"
#include "adx/mwrna/text.inc"

// writes run in whole blocks of a channel's samples, and rdpos moves by them
#define BLOCK_BYTES 32
#define SILENCE_BYTES 2048 // the most silence in a write, for one channel

// @hack type: return a bit wrapped in MwRnaBit instead of a plain int
typedef struct MwRnaBit {
    int on;
} MwRnaBit;

const char *const volatile mwg_rna_build = MWRNA_BUILD_TEXT;

int mwg_rna_init_cnt = 0;

// sound interface and context selected by mwRnaSetupSnd. a null interface
// defaults to MWSND
MwRnaSndInterface *mwg_sndlib_vtbl = 0;
void *mwg_sndlib_obj = 0;

// 1 while the server runs a renderer, or mwRnaDestroy keeps it from running
int mwg_rna_exec_flag = 0;

int mwg_rna_play_off = 0; // 1 keeps the ports from playing. nothing sets it

MwRnaClockFunc mwg_rna_clock = 0;

// consecutive polls with a write still pending, counted separately for the
// last wait and the server loop. neither counter is read
int mwg_rna_wait_cnt = 0;
int mwg_rna_not_end_cnt = 0;

// silence, for 4-bit samples in mwg_rna_zero_adpcm, and for others in
// mwg_rna_zero. a write starts at the first block boundary past the start
char mwg_rna_zero[SILENCE_BYTES + BLOCK_BYTES];
char mwg_rna_zero_adpcm[SILENCE_BYTES + BLOCK_BYTES];

MWRNA_OBJ mwg_rna_obj[MWRNA_OBJ_MAX];

int mwg_rna_tcnt[2]; // only ever set to 0. nothing reads them

static __inline MwRnaBit mwrna_transferring(MWRNA_OBJ *rna)
{
    MwRnaBit bit;
    bit.on = (rna->stat & MWRNA_SW_TRANS) != 0;
    return bit;
}

static __inline MwRnaBit mwrna_playing(MWRNA_OBJ *rna)
{
    MwRnaBit bit;
    bit.on = (rna->stat & MWRNA_SW_PLAY) != 0;
    return bit;
}

#define SILENCE_4BIT 0x80 // a byte of silence in 4-bit samples

static void mwrna_clear(void)
{
    memset(mwg_rna_obj, 0, sizeof(mwg_rna_obj));
    memset(mwg_rna_zero, 0, sizeof(mwg_rna_zero));
    // @bug logic: this leaves the buffer's last block zero, which isn't silence
    // in 4-bit samples. a write of SILENCE_BYTES ends inside it
    memset(mwg_rna_zero_adpcm, SILENCE_4BIT, SILENCE_BYTES);
}

static void mwlRnaAddFlshPos(MWRNA_OBJ *rna)
{
    rna->flshpos = (rna->flshpos + rna->flshnsmpl) % rna->bufsize;
    rna->nflsh += rna->flshnsmpl;
    rna->flshnsmpl = 0;
}

int mwRnaDiscardData(MWRNA_OBJ *rna, int nsmpl)
{
    return 0;
}

void mwRnaInit(void)
{
    // @hack redundant: two reads of mwg_rna_build, which nothing uses, and
    // the volatile that keeps them
    mwg_rna_build;
    mwg_rna_build;
    if (mwg_rna_init_cnt == 0) {
        mwrna_init_hook();
        mwrna_clear();
        if (mwg_sndlib_vtbl == 0) {
            mwg_sndlib_vtbl = mwsnd_get_interface();
        }
        mwg_sndlib_vtbl->init(mwg_sndlib_obj);
        mwRnaErrEntryFunc(0, 0);
    }
    mwg_rna_init_cnt++;
}

void mwRnaSetupSnd(MwRnaSndInterface *sndif, void *obj)
{
    if (mwg_rna_init_cnt != 0) {
        return;
    }
    if (obj == 0) {
        mwg_sndlib_vtbl = &rnadmy_interface;
        mwg_sndlib_obj = obj;
        mwg_rna_clock = rnadmy_clock;
    } else {
        mwg_sndlib_vtbl = sndif;
        mwg_sndlib_obj = obj;
    }
}

#define DEFAULT_START_SAMPLES 8192
#define DEFAULT_FX_LEVEL (-45)

static void mwlRnaSetInitMember(MWRNA_OBJ *rna)
{
    rna->stat = 0;
    rna->ovrflw = 0;
    rna->copying = 0;
    rna->flush = 0;
    rna->ndata = 0;
    rna->wrpos = 0;
    rna->rdpos = 0;
    rna->stopsmpl = DEFAULT_START_SAMPLES;
    rna->startsmpl = DEFAULT_START_SAMPLES;
    rna->nplay = 0;
    rna->outvol = 0;
    rna->unk_8c = 0;
    rna->fxch = 0;
    rna->fxlev = DEFAULT_FX_LEVEL;
    rna->semi = 0;
    rna->fine = 0;
    rna->coff = 0;
    rna->q = 0;
    rna->unk_a8 = 0;
    rna->hold = 0;
    rna->pause = 0;
    rna->unk_ac = 0;
}

static MWRNA_OBJ *mwlRnaAlloc(void)
{
    MWRNA_OBJ *rna = 0;
    int i;
    for (i = 0; i < MWRNA_OBJ_MAX; i++) {
        if (mwg_rna_obj[i].used == 0) {
            rna = &mwg_rna_obj[i];
            break;
        }
    }
    return rna;
}

void mwRnaStop(MWRNA_OBJ *rna)
{
    rna->snd->vtbl->rewind(rna->snd, 0);
}

// return 1 once the port has taken the last write to channels 0 and 1, and only
// once for each write
static int mwlRnaIsCopyEnd(MWRNA_OBJ *rna)
{
    int done[MWRNA_MAX_NCH];
    int result;
    int i;
    if (rna->trnsing == 0) {
        return 0;
    }
    result = 1;
    done[0] = done[1] = 1;
    for (i = 0; i < rna->nch; i++) {
        if (rna->snd->vtbl->get_trns_stat(rna->snd, i) != 1) {
            done[i] = 0;
        }
    }
    if (done[0] == 0 || done[1] == 0) {
        result = 0;
    }
    if (result != 0) {
        rna->trnsing = 0;
    }
    return result;
}

static void mwlRnaAddWrPos(MWRNA_OBJ *rna)
{
    int state;
    int i;
    mwrna_lock(&state);
    for (i = 0; i < rna->nch; i++) {
        if (rna->sj[i] == 0) {
            mwRnaErrCallFunc(ADD_WR_POS_NULL_SJ_TEXT);
        }
    }
    rna->wrpos = (rna->wrpos + rna->trnsnsmpl) % rna->bufsize;
    rna->ndata += rna->trnsnsmpl;
    rna->ntotal += rna->trnsnsmpl;
    rna->trnsnsmpl = 0;
    mwrna_unlock(&state);
}

#define WAIT_POLLS 200

// wait for the port to take the last write, but give up after WAIT_POLLS
static void mwlRnaWaitTransEnd(MWRNA_OBJ *rna)
{
    int i;
    mwg_rna_wait_cnt = 0;
    for (i = 0; i < WAIT_POLLS; i++) {
        if (mwlRnaIsCopyEnd(rna) == 1) {
            break;
        }
        mwg_rna_wait_cnt++;
    }
}

// write the same count of samples from each joint to its channel: what the
// first two both have, held to the buffer's room and its end. it returns the
// count
static int mwlRnaStartTrans(MWRNA_OBJ *rna)
{
    SJCK chunks[MWRNA_MAX_NCH];
    int block;
    int room;
    int count;
    int written = 0;
    int i;
    block = BLOCK_BYTES / rna->bps * CHAR_BIT;
    room = (rna->bufsize - rna->ndata) / block * block;
    for (i = 0; i < rna->nch; i++) {
        if (rna->sj[i] == 0) {
            mwRnaErrCallFunc(START_TRANS_NULL_SJ_TEXT);
        }
        rna->sj[i]->vtbl->GetChunk(rna->sj[i], SJ_LIN_DATA,
                                   rna->bps * room / CHAR_BIT, &chunks[i]);
    }
    // @hack spelling: both branches convert bytes to samples
    if (rna->nch == 1) {
        count = chunks[0].len / rna->bps * CHAR_BIT;
    } else {
        count = min(chunks[0].len, chunks[1].len) / rna->bps * CHAR_BIT;
    }
    count = min(count, room);
    count = min(count, rna->bufsize - rna->wrpos);
    count = count / block * block;
    if (count <= 0) {
        for (i = 0; i < rna->nch; i++) {
            if (rna->sj[i] == 0) {
                mwRnaErrCallFunc(START_TRANS_NULL_SJ_TEXT);
            }
            rna->sj[i]->vtbl->UngetChunk(rna->sj[i], SJ_LIN_DATA, &chunks[i]);
        }
        return 0;
    }
    for (i = 0; i < rna->nch; i++) {
        SJCK first;
        SJCK rest;
        int position = rna->wrpos;
        mwg_rna_tcnt[0] = 0;
        rna->snd->vtbl->trns(rna->snd, i, position, chunks[i].data, count);
        rna->trnsing = 1;
        mwg_rna_tcnt[1] = 0;
        SJ_SplitChunk(&chunks[i], rna->bps * count / CHAR_BIT, &first, &rest);
        rna->sj[i]->vtbl->PutChunk(rna->sj[i], SJ_LIN_FREE, &first);
        rna->sj[i]->vtbl->UngetChunk(rna->sj[i], SJ_LIN_DATA, &rest);
        written = count;
    }
    rna->trnsnsmpl = written;
    return written;
}

#define BPS_4BIT 4

// write up to SILENCE_BYTES of silence to each channel after the data, held to
// the buffer's room and its end. it returns the samples written
static int mwlRnaInsrtSlntDat(MWRNA_OBJ *rna)
{
    int block;
    int room;
    int count;
    int written = 0;
    char *silence;
    int i;
    block = BLOCK_BYTES / rna->bps * CHAR_BIT;
    room = (rna->bufsize - rna->nflsh - rna->ndata) / block * block;
    count = min(room, rna->bufsize - rna->flshpos);
    count = min(count, SILENCE_BYTES / rna->bps * CHAR_BIT);
    count = count / block * block;
    if (count <= 0) {
        return 0;
    }
    if (rna->bps == BPS_4BIT) {
        silence = mwg_rna_zero_adpcm;
    } else {
        silence = mwg_rna_zero;
    }
#ifdef NGB_ARM64
    silence = (char *)(((unsigned long)silence + BLOCK_BYTES) &
                       ~(unsigned long)(BLOCK_BYTES - 1));
#else
    silence = (char *)(((int)silence + BLOCK_BYTES) & ~(BLOCK_BYTES - 1));
#endif
    for (i = 0; i < rna->nch; i++) {
        rna->snd->vtbl->trns(rna->snd, i, rna->flshpos, silence, count);
        rna->trnsing = 1;
        written = count;
    }
    rna->flshnsmpl = written;
    return written;
}

static void mwrna_update_snd(MWRNA_OBJ *rna)
{
    if (rna->play_req != rna->play_cur) {
        if (rna->play_req == 1) {
            if (mwg_rna_play_off != 1) {
                rna->snd->vtbl->play(rna->snd);
            }
        } else {
            rna->snd->vtbl->stop(rna->snd);
            rna->restart = 0;
        }
        rna->play_cur = rna->play_req;
    } else if (rna->play_cur == 1 && rna->restart == 1) {
        rna->snd->vtbl->stop(rna->snd);
        if (mwg_rna_play_off != 1) {
            rna->snd->vtbl->play(rna->snd);
        }
        rna->restart = 0;
    }
    if (rna->vol_req != rna->vol_cur) {
        rna->snd->vtbl->set_vol(rna->snd, rna->vol_req);
        rna->vol_cur = rna->vol_req;
    }
    if (rna->sfreq_req != rna->sfreq_cur) {
        rna->snd->vtbl->set_ex_prm(rna->snd, MW_SB_EX_PRM_SFREQ, rna->sfreq_req,
                                   0);
        rna->sfreq_cur = rna->sfreq_req;
    }
}

int mwRnaGetNumData(MWRNA_OBJ *rna)
{
    if (rna == 0) {
        mwRnaErrCallFunc(NULL_RNA_TEXT);
        return -1;
    }
    return rna->ndata;
}

void mwRnaSetNumChan(MWRNA_OBJ *rna, int nch)
{
    if (rna == 0) {
        mwRnaErrCallFunc(NULL_RNA_TEXT);
        return;
    }
    if (nch > rna->maxnch) {
        mwRnaErrCallFunc(SET_NUM_CHAN_NCH_TEXT);
        return;
    }
    rna->nch = nch;
    // @hack type: cast nch to char for set_num_chan instead of passing the int
    rna->snd->vtbl->set_num_chan(rna->snd, (char)nch);
}

void mwRnaSetBitPerSmpl(MWRNA_OBJ *rna, int bps)
{
    int bytes;
    if (rna == 0) {
        mwRnaErrCallFunc(NULL_RNA_TEXT);
        return;
    }
    bytes = rna->bufsize * rna->bps / CHAR_BIT;
    rna->bufsize = bytes / bps * CHAR_BIT;
    rna->snd->vtbl->set_bit_per_smpl(rna->snd, bps);
    rna->bps = bps;
}

#define MIN_VOLUME (-999) // in tenths of a decibel

void mwRnaSetOutVol(MWRNA_OBJ *rna, int vol)
{
    if (rna == 0) {
        mwRnaErrCallFunc(NULL_RNA_TEXT);
        return;
    }
    if (vol >= 0) {
        vol = 0;
    } else if (vol <= MIN_VOLUME) {
        vol = MIN_VOLUME;
    }
    rna->vol_req = vol;
    rna->outvol = vol;
}

void mwRnaSetOutPan(MWRNA_OBJ *rna, int ch, int pan)
{
    if (rna == 0) {
        mwRnaErrCallFunc(NULL_RNA_TEXT);
        return;
    }
    if (ch < 0 || ch >= rna->nch) {
        return;
    }
    if (pan < MWRNA_PAN_LEFT) {
        pan = MWRNA_PAN_LEFT;
    } else if (pan > MWRNA_PAN_RIGHT) {
        pan = MWRNA_PAN_RIGHT;
    }
    rna->snd->vtbl->set_pan(rna->snd, ch, pan);
    rna->outpan[ch] = pan;
}

void mwRnaGetPitch(MWRNA_OBJ *rna, int *semi, int *fine)
{
    if (rna == 0) {
        mwRnaErrCallFunc(NULL_RNA_TEXT);
        *semi = -1;
        *fine = -1;
        return;
    }
    *semi = rna->semi;
    *fine = rna->fine;
}

void mwRnaEntryErrFunc(MW_ERRFN func, void *obj)
{
    mwRnaErrEntryFunc(func, obj);
}

#define SEMITONE_CENTS 100
#define OCTAVE_CENTS 1200

int mwRnaCalcSfreq(MWRNA_OBJ *rna, int semi, int fine)
{
    double sfreq;
    if (rna == 0) {
        mwRnaErrCallFunc(NULL_RNA_TEXT);
        return 0;
    }
    sfreq = pow(2.0, (rna->semi * SEMITONE_CENTS + rna->fine) /
                         (double)OCTAVE_CENTS) *
            rna->sfreq;
    if (sfreq > INT_MAX) {
        mwRnaErrCallFunc(CALC_SFREQ_TOO_HIGH_TEXT);
        return INT_MAX;
    }
    return (int)sfreq;
}

// advance rdpos and subtract played samples from ndata. if playback overtakes
// the data during transfer, resume writing at rdpos
static void mwlRnaAddRdPos(MWRNA_OBJ *rna)
{
    int state;
    int old = rna->rdpos;
    int position = rna->snd->vtbl->get_play_pos(rna->snd, 0);
    int block = BLOCK_BYTES / rna->bps * CHAR_BIT;
    int played;
    int data;
    mwrna_lock(&state);
    position = position / block * block;
    rna->rdpos = position;
    played = position - old;
    if (played < 0) {
        played += rna->bufsize;
    }
    // a step of more than 15/16 of the buffer is a position that went back a
    // little, so it counts as none, unless the port is at the buffer's start
    if (played > rna->bufsize - (rna->bufsize >> 4) && position != 0) {
        rna->rdpos = old;
        played = 0;
    }
    data = rna->ndata - played;
    if (data < 0) {
        data = 0;
        // @bug logic: when data wraps, the result is one buffer length too
        // small and becomes negative. only the unused nplay field receives it
        played = rna->wrpos - old;
        if (mwrna_transferring(rna).on != 0) {
            rna->wrpos = rna->rdpos;
            rna->ovrflw = 1;
        }
    }
    rna->ndata = data;
    rna->nplay += played;
    mwrna_unlock(&state);
}

void mwRnaSetTransSw(MWRNA_OBJ *rna, int sw)
{
    int state;
    if (rna == 0) {
        mwRnaErrCallFunc(NULL_RNA_TEXT);
        return;
    }
    rna->hold = 1;
    if (rna->copying == 1) {
        mwlRnaWaitTransEnd(rna);
        if (mwrna_transferring(rna).on != 0) {
            mwlRnaAddWrPos(rna);
        } else {
            mwlRnaAddFlshPos(rna);
        }
        rna->copying = 0;
    }
    mwrna_lock(&state);
    rna->hold = 0;
    if (sw == 0) {
        if (mwrna_transferring(rna).on != 0) {
            rna->flshpos = rna->wrpos;
            rna->flshnsmpl = 0;
            rna->nflsh = 0;
            rna->stat &= MWRNA_SW_PLAY | MWRNA_SW_AUTO;
        }
    } else if (sw == 1) {
        if (mwrna_transferring(rna).on == 0) {
            rna->wrpos = 0;
            rna->rdpos = 0;
            rna->ndata = 0;
            rna->flush = 0;
            rna->trnsing = 0;
            rna->nplay = 0;
            rna->ntotal = 0;
            rna->trnsnsmpl = 0;
            rna->ovrflw = 0;
            rna->flshpos = 0;
            rna->nflsh = 0;
            rna->stat |= MWRNA_SW_TRANS;
        }
    }
    mwrna_unlock(&state);
}

void mwRnaSetPlaySw(MWRNA_OBJ *rna, int sw)
{
    int state;
    if (rna == 0) {
        mwRnaErrCallFunc(NULL_RNA_TEXT);
        return;
    }
    mwrna_lock(&state);
    rna->play_req = sw;
    if (sw == 0) {
        if (mwrna_playing(rna).on != 0) {
            rna->stat &= MWRNA_SW_TRANS | MWRNA_SW_AUTO;
            rna->restart = 1;
        }
    } else if (sw == 1) {
        if (mwrna_playing(rna).on == 0) {
            rna->stat |= MWRNA_SW_PLAY;
        }
    }
    mwrna_unlock(&state);
}

#define NO_AUTO_PLAY INT_MAX // a stopsmpl that ndata never reaches

static void mwlRnaExecSvrHndl(MWRNA_OBJ *rna)
{
    int state;
    if (rna->hold == 1) {
        return;
    }
    mwrna_lock(&state);
    if (mwg_rna_exec_flag == 1) {
        mwrna_unlock(&state);
        return;
    }
    mwg_rna_exec_flag = 1;
    mwrna_unlock(&state);
    if (mwrna_transferring(rna).on != 0 && rna->copying == 1) {
        if (mwlRnaIsCopyEnd(rna) == 1) {
            mwlRnaAddWrPos(rna);
            rna->copying = 0;
            mwg_rna_not_end_cnt = 0;
        } else {
            mwg_rna_not_end_cnt++;
        }
    }
    if (rna->flush == 1 && rna->copying == 0) {
        if (rna->sj[0]->vtbl->GetNumData(rna->sj[0], SJ_LIN_DATA) <
            BLOCK_BYTES) {
            mwRnaSetTransSw(rna, 0);
            rna->flush = 0;
        }
    }
    if (mwrna_playing(rna).on != 0) {
        mwlRnaAddRdPos(rna);
    }
    if (mwrna_transferring(rna).on != 0) {
        if (rna->copying == 0 && mwlRnaStartTrans(rna) > 0) {
            rna->copying = 1;
        }
    } else if (mwrna_playing(rna).on != 0 && rna->nflsh < rna->bufsize) {
        if (rna->copying == 1 && mwlRnaIsCopyEnd(rna) == 1) {
            mwlRnaAddFlshPos(rna);
            rna->copying = 0;
        }
        if (rna->copying == 0 && mwlRnaInsrtSlntDat(rna) > 0) {
            rna->copying = 1;
        }
    }
    if (rna->stat == (MWRNA_SW_AUTO | MWRNA_SW_TRANS) &&
        rna->ndata >= rna->stopsmpl && rna->pause == 0) {
        mwRnaSetPlaySw(rna, 1);
        rna->stopsmpl = NO_AUTO_PLAY;
    }
    if (rna->stat == (MWRNA_SW_AUTO | MWRNA_SW_PLAY) && rna->ndata == 0) {
        mwRnaSetPlaySw(rna, 0);
    }
    mwrna_update_snd(rna);
    mwg_rna_exec_flag = 0;
}

void mwRnaExecServer(void)
{
    MWRNA_OBJ *rna;
    int i;
    for (i = 0, rna = mwg_rna_obj; i < MWRNA_OBJ_MAX; i++, rna++) {
        if (rna->used == 1) {
            mwlRnaExecSvrHndl(rna);
        }
    }
}

void mwRnaGetTime(MWRNA_OBJ *rna, int *ncount, int *tscale)
{
    if (rna == 0) {
        mwRnaErrCallFunc(NULL_RNA_TEXT);
        return;
    }
    *ncount = rna->ntotal - rna->ndata;
    *tscale = rna->sfreq;
}

void mwRnaSetSfreq(MWRNA_OBJ *rna, int sfreq)
{
    if (rna == 0) {
        mwRnaErrCallFunc(NULL_RNA_TEXT);
        return;
    }
    rna->sfreq = sfreq;
    rna->sfreq_req = mwRnaCalcSfreq(rna, rna->semi, rna->fine);
}

void mwRnaSetPitch(MWRNA_OBJ *rna, int semi, int fine)
{
    if (rna == 0) {
        mwRnaErrCallFunc(NULL_RNA_TEXT);
        return;
    }
    rna->semi = semi;
    rna->fine = fine;
    rna->sfreq_req = mwRnaCalcSfreq(rna, semi, fine);
}

void mwRnaSetStmHdInfo(MWRNA_OBJ *rna, void *hdinfo, int *res)
{
    int unused;
    int fxch;
    int fxlev;
    int coff;
    int q;
    int pan[MWRNA_MAX_NCH];
    int bps;
    int sfreq;
    int vol;
    if (rna == 0) {
        mwRnaErrCallFunc(NULL_RNA_TEXT);
        return;
    }
#ifdef NGB_ARM64
    // only SPSD data has a header to pass, and its address doesn't fit an int
    rna->snd->vtbl->set_ex_prm(rna->snd, MW_SB_EX_PRM_STM_HD,
                               (int)(unsigned long)hdinfo, 0);
#else
    rna->snd->vtbl->set_ex_prm(rna->snd, MW_SB_EX_PRM_STM_HD, (int)hdinfo, 0);
#endif
    rna->snd->vtbl->get_ex_prm(rna->snd, MW_SB_EX_PRM_STM_HD, res, &unused);
    if (*res > 0) {
        bps = rna->snd->vtbl->get_bit_per_smpl(rna->snd);
        sfreq = rna->snd->vtbl->get_sfreq(rna->snd);
        vol = rna->snd->vtbl->get_vol(rna->snd);
        pan[0] = rna->snd->vtbl->get_pan(rna->snd, 0);
        pan[1] = rna->snd->vtbl->get_pan(rna->snd, 1);
        rna->snd->vtbl->get_ex_prm(rna->snd, MW_SB_EX_PRM_FX, &fxch, &fxlev);
        rna->snd->vtbl->get_ex_prm(rna->snd, MW_SB_EX_PRM_FILTER, &coff, &q);
        mwRnaSetBitPerSmpl(rna, bps);
        mwRnaSetSfreq(rna, sfreq);
        rna->outvol = vol;
        rna->outpan[0] = pan[0];
        rna->outpan[1] = pan[1];
        rna->fxch = fxch;
        rna->fxlev = fxlev;
        rna->coff = coff;
        rna->q = q;
    }
}

#define DEFAULT_BITS 16
#define DEFAULT_SFREQ 44100

MWRNA_OBJ *mwRnaCreate(SJ_OBJ **sj, int maxnch)
{
    int state;
    MWRNA_OBJ *rna;
    int i;
    if (maxnch < 1 || maxnch > MWRNA_MAX_NCH) {
        mwRnaErrCallFunc(CREATE_MAXNCH_TEXT);
        return 0;
    }
    if (sj == 0) {
        mwRnaErrCallFunc(CREATE_NULL_SJ_TEXT);
        return 0;
    }
    for (i = 0; i < maxnch; i++) {
        if (sj[i] == 0) {
            mwRnaErrCallFunc(CREATE_NULL_SJ_TEXT);
            return 0;
        }
    }
    rna = mwlRnaAlloc();
    if (rna == 0) {
        mwRnaErrCallFunc(CREATE_NO_RNA_TEXT);
        return 0;
    }
    rna->nch = maxnch;
    rna->maxnch = maxnch;
    for (i = 0; i < maxnch; i++) {
        rna->sj[i] = sj[i];
    }
    rna->snd = mwg_sndlib_vtbl->open_port(maxnch);
    if (rna->snd == 0) {
        mwRnaErrCallFunc(CREATE_NO_PORT_TEXT);
        return 0;
    }
    mwrna_lock(&state);
    mwlRnaSetInitMember(rna);
    mwRnaSetBitPerSmpl(rna, DEFAULT_BITS);
    mwRnaSetSfreq(rna, DEFAULT_SFREQ);
    mwRnaSetNumChan(rna, rna->nch);
    rna->bufsize = rna->snd->vtbl->get_buf_size(rna->snd);
    rna->used = 1;
    mwrna_unlock(&state);
    return rna;
}

void mwRnaDestroy(MWRNA_OBJ *rna)
{
    int state;
    int i;
    if (rna == 0) {
        mwRnaErrCallFunc(NULL_RNA_TEXT);
        return;
    }
    mwrna_lock(&state);
    if (rna->stat != 0) {
        // @hack spelling: end the loop with the stopped flag instead of break
        int stopped = 0;
        while (!stopped) {
            mwRnaStop(rna);
            if (rna->play_cur == 0) {
                stopped = 1;
            } else {
                mwRnaExecServer();
            }
        }
    }
    mwrna_unlock(&state);
    mwrna_lock(&state);
    while (mwg_rna_exec_flag != 0) {
        mwrna_unlock(&state);
        mwlRnaWaitTransEnd(rna);
        mwrna_lock(&state);
    }
    mwg_rna_exec_flag = 1;
    mwrna_unlock(&state);
    rna->used = 0;
    for (i = 0; i < rna->maxnch; i++) {
        rna->sj[i] = 0;
    }
    rna->snd->vtbl->close_port(rna->snd);
    memset(rna, 0, sizeof(*rna));
    mwg_rna_exec_flag = 0;
}

void mwRnaFinish(void)
{
    int i;
    if (--mwg_rna_init_cnt != 0) {
        return;
    }
    for (i = 0; i < MWRNA_OBJ_MAX; i++) {
        if (mwg_rna_obj[i].used == 1) {
            mwRnaStop(&mwg_rna_obj[i]);
        }
    }
    for (i = 0; i < MWRNA_OBJ_MAX; i++) {
        if (mwg_rna_obj[i].used == 1) {
            mwRnaDestroy(&mwg_rna_obj[i]);
        }
    }
    mwrna_clear();
    mwg_sndlib_vtbl->finish();
    mwrna_finish_hook();
}
