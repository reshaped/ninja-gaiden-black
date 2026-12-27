// AIX player setup, server updates, speaker routing and teardown

#include <cri_adxt.h>
#include <cri_aixp.h>
#include <dsound.h>
#include <limits.h>
#include <sj.h>
#include <string.h>
#include "adx/adx_crs.h"
#include "adx/adxpd.h"
#include "adx/adxstm.h"
#include "adx/adxt.h"
#include "adx/aixd.h"
#include "adx/aixp.h"
#include "adx/sj.h"
#include "adx/svm.h"
#include "adx/aixp/text.inc"

// the work area of a player of ch channels: its output rings and no input ring,
// since it is started from a joint
#define PLAYER_WORK(ch)                                                        \
    (((ch) * (ADXT_OBUF_DIST * 2) + ADXT_WORK_ALIGN + ADXT_WORK_ALIGN - 1) &   \
     ~(ADXT_WORK_ALIGN - 1))

#define DEC_SVR_ID 0 // aixp_dec_svr's, among SVM's vertical blank servers

typedef struct AixpCreateArgs {
    int maxtrack;
    int maxnch;
    int mode; // an AIXP_MODE_
} AixpCreateArgs;

// @hack type: aixp_build is const char *const volatile, not const char *const,
// to keep AIXP_Init's read of it
const char *const volatile aixp_build = AIXP_BUILD_TEXT;

int aixp_init_cnt = 0;
int aixp_main_svr_id = 0; // from SVM
int aixp_exec_lock = 0; // 1 while a thread steps a player

Aixp aixp_obj[AIXP_OBJ_MAX];

// the main thread's server, which has nothing to do
int aixp_main_svr(void *obj)
{
    return 0;
}

static void aixp_set_speaker_volume(Aixp *aixp, int speaker, int vol)
{
    DSMIXBINS mixbins;
    DSMIXBINVOLUMEPAIR pairs[2];
    int track;
    if (aixp == 0) {
        AIXD_Error(SET_SPEAKER_VOLUME_NULL_TEXT);
        return;
    }
    vol *= 10; // from tenths of a decibel to DirectSound's hundredths
    if (vol > 0) {
        vol = 0;
    } else if (vol < DSBVOLUME_MIN) {
        vol = DSBVOLUME_MIN;
    }
    // @bug memory: the volume store precedes speaker validation. speaker 6
    // overwrites skip_players. speaker 7 overwrites the next player's used
    // flag, so zero volume can release an active player
    aixp->volume[speaker] = vol;
    switch (speaker) {
    case ADXT_SPEAKER_FL:
    case ADXT_SPEAKER_FR:
        pairs[0].dwMixBin = DSMIXBIN_FRONT_LEFT;
        pairs[0].lVolume = aixp->volume[ADXT_SPEAKER_FL];
        pairs[1].dwMixBin = DSMIXBIN_FRONT_RIGHT;
        pairs[1].lVolume = aixp->volume[ADXT_SPEAKER_FR];
        break;
    case ADXT_SPEAKER_BL:
    case ADXT_SPEAKER_BR:
        pairs[0].dwMixBin = DSMIXBIN_BACK_LEFT;
        pairs[0].lVolume = aixp->volume[ADXT_SPEAKER_BL];
        pairs[1].dwMixBin = DSMIXBIN_BACK_RIGHT;
        pairs[1].lVolume = aixp->volume[ADXT_SPEAKER_BR];
        break;
    case ADXT_SPEAKER_C:
    case ADXT_SPEAKER_LFE:
        pairs[0].dwMixBin = DSMIXBIN_FRONT_CENTER;
        pairs[0].lVolume = aixp->volume[ADXT_SPEAKER_C];
        pairs[1].dwMixBin = DSMIXBIN_LOW_FREQUENCY;
        pairs[1].lVolume = aixp->volume[ADXT_SPEAKER_LFE];
        break;
    default:
        AIXD_Error(SET_SPEAKER_VOLUME_SPEAKER_TEXT);
        return;
    }
    mixbins.dwMixBinCount = sizeof(pairs) / sizeof(pairs[0]);
    mixbins.lpMixBinVolumePairs = pairs;
    track = speaker / 2;
    if (aixp->mixbins_set[track] == 0) {
        adxxb_set_mix_bins(aixp->adxt[track], &mixbins);
        aixp->mixbins_set[track] = 1;
    } else {
        adxxb_set_mix_bin_volumes(aixp->adxt[track], &mixbins);
    }
}

// the tracks' bytes a second, or 0 while the player is stopped or has failed
static int aixp_GetByteRate(Aixp *aixp)
{
    Aixd *aixd;
    int rate;
    int ntrack;
    int sfreq;
    int nch;
    int i;
    if (aixp == 0) {
        AIXD_Error(GET_BYTE_RATE_NULL_TEXT);
        return -1;
    }
    if (aixp->stat < AIXP_STAT_PREP || aixp->stat > AIXP_STAT_PLAYEND) {
        return 0;
    }
    aixd = aixp->aixd;
    ntrack = AIXD_GetNumTracks(aixd);
    rate = 0;
    for (i = 0; i < ntrack; i++) {
        sfreq = AIXD_GetSfreq(aixd, i);
        nch = AIXD_GetNumChan(aixd, i);
        rate += nch * sfreq * ADXPD_BLOCK_BYTES / ADXPD_BLOCK_SAMPLES;
    }
    return rate;
}

// the stream has read a segment: read the next. while lpsw is 1, the segment
// before lp_end is followed by lp_start
void aixp_on_stream_end(void *obj)
{
    Aixp *aixp = obj;
    int segment;
    int ofst;
    int size;
    if (aixp->started != 1 && aixp->stat != AIXP_STAT_PLAYING) {
        return;
    }
    aixp->segment++;
    if (aixp->lpsw == 1 && aixp->segment >= aixp->lp_end) {
        aixp->segment = aixp->lp_start;
    }
    if (aixp->follow_seg != 1) {
        return;
    }
    if (aixp->segment >= AIXD_GetNumSegments(aixp->aixd)) {
        return;
    }
    sj_lock();
    segment = aixp->segment;
    switch (AIXD_IsAdx(aixp->aixd)) {
    case 0:
        AIXD_GetSegment(aixp->aixd, segment, &ofst, &size);
        ADXSTM_Seek(aixp->stm, ofst / ADXSTM_SCT_SIZE);
        ADXSTM_SetEos(aixp->stm, (ofst + size) / ADXSTM_SCT_SIZE);
        ADXSTM_Start(aixp->stm);
        break;
    case 1:
        ADXSTM_Seek(aixp->stm, 0);
        ADXSTM_SetEos(aixp->stm, ADXSTM_EOS_RANGE_END);
        ADXSTM_Start(aixp->stm);
        break;
    }
    sj_unlock();
}

#define HEADER_SCT (AIXD_HEADER_BYTES / ADXSTM_SCT_SIZE)

static void aixp_start_stream(Aixp *aixp)
{
    int i;
    ADXSTM_ReleaseFileNw(aixp->stm);
    aixp->sj->vtbl->Reset(aixp->sj);
    for (i = 0; i < aixp->maxtrack; i++) {
        aixp->sjo[i]->vtbl->Reset(aixp->sjo[i]);
    }
    ADXSTM_BindFileNw(aixp->stm, aixp->fname, aixp->dir, aixp->ofst,
                      aixp->fnsct);
    ADXSTM_SetBufSize(aixp->stm, aixp->ibuflen / 2, INT_MAX);
    ADXSTM_Seek(aixp->stm, 0);
    ADXSTM_SetEos(aixp->stm, HEADER_SCT);
    ADXSTM_Start(aixp->stm);
    AIXD_SetPause(aixp->aixd, 1);
    AIXD_Start(aixp->aixd);
}

static int aixp_create_players(Aixp *aixp, unsigned char *work, int worksize)
{
    unsigned char *at;
    unsigned char *player;
    int rest;
    int size;
    int i;
    at = (unsigned char *)(((int)work + ADXT_WORK_ALIGN - 1) &
                           ~(ADXT_WORK_ALIGN - 1));
    rest = worksize - (at - work);
    if (aixp->mode == AIXP_MODE_MONO) {
        size = PLAYER_WORK(1);
    } else {
        size = PLAYER_WORK(aixp->maxnch);
    }
    for (i = 0; i < aixp->maxtrack; i++) {
        player = at;
        at += size;
        rest -= size;
        if (rest < 0) {
            return -1;
        }
        // @hack spelling: each branch checks for a null player immediately
        // after creation
        if (aixp->mode == AIXP_MODE_MONO) {
            aixp->adxt[i] = adxt_create_mono(player, size);
            if (aixp->adxt[i] == 0) {
                return -1;
            }
        } else {
            aixp->adxt[i] = ADXT_Create(aixp->maxnch, player, size);
            if (aixp->adxt[i] == 0) {
                return -1;
            }
        }
    }
    return 0;
}

static void aixp_destroy_players(Aixp *aixp)
{
    ADX_TALK *adxt;
    int i;
    for (i = 0; i < aixp->maxtrack; i++) {
        if (aixp->adxt[i] != 0) {
            adxt = aixp->adxt[i];
            aixp->adxt[i] = 0;
            ADXT_Destroy(adxt);
        }
    }
}

static void aixp_stop_players(Aixp *aixp)
{
    int i;
    if (aixp->skip_players == 0) {
        for (i = 0; i < aixp->maxtrack; i++) {
            // @bug logic: if AIXP_Create fails before every track has a player,
            // ADXT_Stop reports each null entry in aixp->adxt
            ADXT_Stop(aixp->adxt[i]);
        }
    }
}

static void aixp_pause_players(Aixp *aixp, int sw)
{
    int i;
    if (aixp->skip_players == 0) {
        for (i = 0; i < aixp->maxtrack; i++) {
            if (aixp->adxt[i] != 0) {
                ADXT_Pause(aixp->adxt[i], sw);
            }
        }
    }
}

static void aixp_start_players(Aixp *aixp)
{
    int ntrack;
    int i;
    if (aixp->skip_players == 0) {
        ntrack = AIXD_GetNumTracks(aixp->aixd);
        for (i = 0; i < ntrack; i++) {
            ADXT_StartSj(aixp->adxt[i], aixp->sjo[i]);
        }
    }
}

static void aixp_set_players_link(Aixp *aixp, int sw)
{
    int ntrack;
    int i;
    if (aixp->skip_players == 0) {
        // @bug memory: nothing holds the file's tracks to maxtrack, and
        // ADXT_SetLnkSw writes through the null player of a track past it
        ntrack = AIXD_GetNumTracks(aixp->aixd);
        for (i = 0; i < ntrack; i++) {
            ADXT_SetLnkSw(aixp->adxt[i], sw);
        }
    }
}

// 1 once every track's player plays. one that has failed fails aixp
static int aixp_poll_players(Aixp *aixp)
{
    int ntrack;
    int stat;
    int i;
    if (aixp->skip_players == 0) {
        ntrack = AIXD_GetNumTracks(aixp->aixd);
        for (i = 0; i < ntrack; i++) {
            stat = ADXT_GetStat(aixp->adxt[i]);
            if (stat == ADXT_STAT_ERROR) {
                aixp->stat = AIXP_STAT_ERROR;
                break;
            }
            if (stat != ADXT_STAT_PLAYING) {
                break;
            }
        }
        if (i == ntrack) {
            return 1;
        }
    }
    return 0;
}

// 1 once aixd has ended and each track's player has played out or is stopped
static int aixp_players_ended(Aixp *aixp)
{
    int stat;
    int i;
    if (AIXD_GetStat(aixp->aixd) == AIXD_STAT_END && aixp->skip_players == 0) {
        for (i = 0; i < aixp->maxtrack; i++) {
            stat = ADXT_GetStat(aixp->adxt[i]);
            if (stat != ADXT_STAT_PLAYEND && stat != ADXT_STAT_STOP) {
                break;
            }
        }
        if (i == aixp->maxtrack) {
            return 1;
        }
    }
    return 0;
}

void AIXP_SetSpeakerVolume(Aixp *aixp, int speaker, int vol)
{
    ADXCRS_Lock();
    aixp_set_speaker_volume(aixp, speaker, vol);
    ADXCRS_Unlock();
}

static void aixp_stop(Aixp *aixp)
{
    SJ_OBJ *sj;
    if (aixp == 0) {
        AIXD_Error(STOP_NULL_TEXT);
        return;
    }
    aixp_stop_players(aixp);
    if (aixp->stm != 0) {
        ADXSTM_StopNw(aixp->stm);
    }
    sj_lock();
    if (aixp->aixd != 0) {
        AIXD_Stop(aixp->aixd);
    }
    if (aixp->pmode == ADXT_PMODE_MEM) {
        sj = aixp->sj;
        // @hack redundant: clearing aixp->sj, which the store below repeats
        aixp->sj = 0;
        if (sj != 0) {
            sj->vtbl->Destroy(sj);
        }
    }
    aixp->sj = 0;
    aixp->stat = AIXP_STAT_STOP;
    aixp->started = 0;
    sj_unlock();
}

static void aixp_set_buffer_levels(Aixp *aixp)
{
    int rate;
    if (aixp->bufsec != 0.0F) {
        rate = aixp_GetByteRate(aixp);
        ADXSTM_SetBufSize(aixp->stm, (int)(rate * aixp->bufsec), aixp->ibuflen);
    } else {
        ADXSTM_SetBufSize(aixp->stm, aixp->ibuflen / 2, aixp->ibuflen);
    }
}

void AIXP_SetLpSw(Aixp *aixp, int sw)
{
    ADXCRS_Lock();
    if (aixp == 0) {
        AIXD_Error(SET_LP_SW_NULL_TEXT);
    } else {
        aixp->lpsw = sw;
    }
    ADXCRS_Unlock();
}

static void aixp_exec(Aixp *aixp)
{
    Aixd *aixd;
    int stat;
    int segment;
    int ofst;
    int size;
    int i;
    aixd = aixp->aixd;
    if (aixp->stat == AIXP_STAT_PREP) {
        // the tracks' players are paused as they start, so that they can play
        // on together once every one of them is ready
        aixp_pause_players(aixp, 1);
        if (aixp->started == 0) {
            if (aixp->pmode == ADXT_PMODE_FNAME ||
                aixp->pmode == ADXT_PMODE_AFS) {
                stat = ADXSTM_GetStat(aixp->stm);
                sj_lock();
                if (aixp->start_req == 1 && stat != ADXSTM_STAT_READING) {
                    aixp->start_req = 0;
                    sj_unlock();
                    aixp_start_stream(aixp);
                } else {
                    sj_unlock();
                }
                if (AIXD_GetStat(aixd) == AIXD_STAT_EXEC) {
                    // @hack redundant: a call of AIXD_GetNumTracks whose
                    // result nothing reads
                    AIXD_GetNumTracks(aixd);
                    switch (AIXD_IsAdx(aixd)) {
                    case 0:
                        segment = aixp->first_segment;
                        aixp->segment = segment;
                        if (segment < 0 ||
                            segment >= AIXD_GetNumSegments(aixp->aixd)) {
                            aixp->stat = AIXP_STAT_PLAYEND;
                            return;
                        }
                        AIXD_GetSegment(aixd, segment, &ofst, &size);
                        ADXSTM_Seek(aixp->stm, ofst / ADXSTM_SCT_SIZE);
                        ADXSTM_SetEos(aixp->stm,
                                      (ofst + size) / ADXSTM_SCT_SIZE);
                        AIXD_SetPause(aixd, 0);
                        if (aixp->lpsw == 1 || aixp->follow_seg == 1) {
                            AIXD_SetLoop(aixd, 1);
                        }
                        aixp_set_players_link(aixp, 1);
                        aixp_start_players(aixp);
                        break;
                    case 1:
                        ADXSTM_SetEos(aixp->stm, ADXSTM_EOS_RANGE_END);
                        AIXD_SetPause(aixd, 0);
                        if (aixp->lpsw == 1 || aixp->follow_seg == 1) {
                            AIXD_SetLoop(aixd, 1);
                        }
                        if (aixp->adxt[0] != 0) {
                            ADXT_SetLnkSw(aixp->adxt[0], 1);
                            ADXT_StartSj(aixp->adxt[0], aixp->sjo[0]);
                        } else {
                            AIXD_Error(EXEC_NO_ADX_PLAYER_TEXT);
                            aixp->stat = AIXP_STAT_ERROR;
                        }
                        break;
                    }
                    aixp->started = 1;
                }
            } else {
                stat = AIXD_GetStat(aixd);
                if (stat == AIXD_STAT_STOP) {
                    for (i = 0; i < aixp->maxtrack; i++) {
                        aixp->sjo[i]->vtbl->Reset(aixp->sjo[i]);
                    }
                    if (aixp->lpsw == 1 || aixp->follow_seg == 1) {
                        AIXD_SetLoop(aixd, 1);
                    }
                    AIXD_Start(aixd);
                } else if (stat == AIXD_STAT_EXEC) {
                    aixp_start_players(aixp);
                    aixp->started = 1;
                }
            }
        } else {
            switch (AIXD_IsAdx(aixd)) {
            case 0:
                if (aixp_poll_players(aixp) == 1) {
                    sj_lock();
                    if (aixp->paused == 0) {
                        aixp_pause_players(aixp, 0);
                    }
                    aixp_set_buffer_levels(aixp);
                    aixp->stat = AIXP_STAT_PLAYING;
                    aixp->started = 0;
                    sj_unlock();
                }
                break;
            case 1:
                // @bug logic: nothing resumes the player that each
                // AIXP_STAT_PREP step above has paused, so an ADX file never
                // plays
                aixp->stat = AIXP_STAT_PLAYING;
                break;
            }
        }
    }
    if (aixp->stat == AIXP_STAT_PLAYING) {
        switch (AIXD_IsAdx(aixd)) {
        case 0:
            // @hack redundant: a test of aixd that aixp_players_ended makes
            if (AIXD_GetStat(aixd) == AIXD_STAT_END &&
                aixp_players_ended(aixp) == 1) {
                aixp->stat = AIXP_STAT_PLAYEND;
            }
            break;
        case 1:
            if (ADXSTM_GetStat(aixp->stm) != ADXSTM_STAT_READING) {
                stat = ADXT_GetStat(aixp->adxt[0]);
                if (stat == ADXT_STAT_PLAYEND || stat == ADXT_STAT_STOP) {
                    aixp->stat = AIXP_STAT_PLAYEND;
                }
            }
            break;
        }
    }
    sj_lock();
    if (aixp->stm != 0 && ADXSTM_GetStat(aixp->stm) == ADXSTM_STAT_ERROR) {
        aixp->stat = AIXP_STAT_ERROR;
    }
    sj_unlock();
}

static void aixp_destroy(Aixp *aixp)
{
    ADXSTM_OBJ *stm;
    SJ_OBJ *sj;
    Aixd *aixd;
    int i;
    if (aixp == 0) {
        AIXD_Error(DESTROY_NULL_TEXT);
        return;
    }
    aixp_stop(aixp);
    stm = aixp->stm;
    if (stm != 0) {
        aixp->stm = 0;
        ADXSTM_EntryEosFunc(stm, 0, 0);
        ADXSTM_Destroy(stm);
    }
    // @hack redundant: the test of adxt[0], which aixp_destroy_players makes
    if (aixp->adxt[0] != 0) {
        aixp_destroy_players(aixp);
    }
    sj_lock();
    for (i = 0; i < aixp->maxtrack; i++) {
        sj = aixp->sjo[i];
        if (sj != 0) {
            aixp->sjo[i] = 0;
            sj->vtbl->Destroy(sj);
        }
    }
    sj = aixp->sji;
    if (sj != 0) {
        aixp->sji = 0;
        sj->vtbl->Destroy(sj);
    }
    aixd = aixp->aixd;
    if (aixd != 0) {
        aixp->aixd = 0;
        AIXD_Destroy(aixd);
    }
    memset(aixp, 0, sizeof(Aixp));
    // @hack redundant: the store to used, which memset has just cleared
    aixp->used = 0;
    sj_unlock();
}

static void aixp_start_fname(Aixp *aixp, const char *fname, void *dir)
{
    // @hack redundant: an unused read of adxt_build_text's first four bytes
    *(const volatile unsigned int *)adxt_build_text;
    if (aixp == 0 || fname == 0) {
        AIXD_Error(START_FNAME_NULL_TEXT);
        return;
    }
    aixp_stop(aixp);
    sj_lock();
    aixp->fname = fname;
    aixp->dir = dir;
    aixp->ofst = 0;
    aixp->fnsct = ADXSTM_SCT_ALL;
    aixp->sj = aixp->sji;
    AIXD_SetInSj(aixp->aixd, aixp->sj);
    aixp->pmode = ADXT_PMODE_FNAME;
    aixp->start_req = 1;
    aixp->stat = AIXP_STAT_PREP;
    sj_unlock();
}

// assign one stereo track per speaker pair or one mono track per speaker
#define STEREO_TRACKS (ADXT_SPEAKER_C_LFE - ADXT_SPEAKER_FRONT + 1)
#define MONO_TRACKS (ADXT_SPEAKER_LFE + 1)

static void aixp_start(Aixp *aixp, const char *fname, void *dir)
{
    int ntrack;
    int first;
    int nch;
    int i;
    if (aixp == 0 || fname == 0) {
        AIXD_Error(START_NULL_TEXT);
        return;
    }
    if (aixp->maxnch > 1) {
        ntrack =
            aixp->maxtrack < STEREO_TRACKS ? aixp->maxtrack : STEREO_TRACKS;
        first = ADXT_SPEAKER_FRONT;
        nch = 2;
    } else {
        ntrack = aixp->maxtrack < MONO_TRACKS ? aixp->maxtrack : MONO_TRACKS;
        first = ADXT_SPEAKER_FL;
        nch = 1;
    }
    for (i = 0; i < ntrack; i++) {
        // @bug memory: for mono tracks 3 to 5, the test reads past mixbins_set
        // into unk_278[0] to [2]. tracks 1 and 2 have stored 1 and 2 there, so
        // tracks 4 and 5 are never sent to their speakers
        if (aixp->mixbins_set[i] == 0) {
            if (nch == 2) {
                aixp->unk_278[i * 2] = i;
                aixp->unk_278[i * 2 + 1] = i + 1;
                aixp->volume[i * 2] = 0;
                aixp->volume[i * 2 + 1] = 0;
            } else {
                aixp->unk_278[i] = i;
                aixp->volume[i] = 0;
            }
            adxt_set_speakers(aixp->adxt[i], first + i);
            aixp->mixbins_set[i] = 1;
        }
    }
    aixp_start_fname(aixp, fname, dir);
}

static void aixp_exec_all(void)
{
    Aixp *aixp;
    int i;
    for (i = 0; i < AIXP_OBJ_MAX; i++) {
        aixp = &aixp_obj[i];
        if (aixp->used == 1 && SVM_TestAndSet(&aixp_exec_lock)) {
            aixp_exec(aixp);
            aixp_exec_lock = 0;
        }
    }
}

void AIXP_Finish(void)
{
    Aixp *aixp;
    int i;
    if (--aixp_init_cnt == 0) {
        for (i = 0; i < AIXP_OBJ_MAX; i++) {
            aixp = &aixp_obj[i];
            if (aixp->used == 1) {
                aixp_destroy(aixp);
            }
        }
        memset(aixp_obj, 0, sizeof(aixp_obj));
        SVM_DelCbSvr(SVM_SVTYPE_VSYNC, DEC_SVR_ID);
        SVM_DelCbSvr(SVM_SVTYPE_MAIN, aixp_main_svr_id);
        AIXD_Finish();
        ADXT_Finish();
        for (i = 0; i < AIXP_OBJ_MAX; i++) {
            aixp = &aixp_obj[i];
            // @bug logic: a player left in use is never reported, since the
            // memset above has cleared it
            if (aixp->used != 0) {
                SVM_CallErr1(FINISH_ACTIVE_TEXT);
                aixp_destroy(aixp);
            }
        }
    }
}

#define OBUF_SIZE 0x2000 // a track's ring
// the bytes past a track's ring and past the input ring, for the wrap
#define OBUF_XLEN 0x40
#define IBUF_XLEN 0x2000

static Aixp *aixp_create(void *work, int worksize, AixpCreateArgs *args)
{
    unsigned char *at;
    int rest;
    int size;
    Aixp *aixp;
    int i;
    // @hack spelling: compute the aligned address from work before checking for
    // null. the test for work == 0 could come first
    at = (unsigned char *)(((int)work + ADXT_WORK_ALIGN - 1) &
                           ~(ADXT_WORK_ALIGN - 1));
    rest = worksize - (at - (unsigned char *)work);
    if (work == 0) {
        AIXD_Error(CREATE_NULL_TEXT);
        return 0;
    }
    for (i = 0; i < AIXP_OBJ_MAX; i++) {
        if (aixp_obj[i].used == 0) {
            break;
        }
    }
    if (i == AIXP_OBJ_MAX) {
        return 0;
    }
    aixp = &aixp_obj[i];
    memset(aixp, 0, sizeof(Aixp));
    aixp->maxtrack = args->maxtrack;
    aixp->maxnch = args->maxnch;
    aixp->mode = args->mode;
    aixp->obufsize = OBUF_SIZE;
    aixp->obufxlen = OBUF_XLEN;
    if (args->mode == AIXP_MODE_MONO) {
        size = args->maxtrack * PLAYER_WORK(1);
    } else {
        size = args->maxtrack * PLAYER_WORK(args->maxnch);
    }
    if (aixp_create_players(aixp, at, size) < 0) {
        goto failed;
    }
    at += size;
    rest -= size;
    if (rest < 0) {
        goto failed;
    }
    for (i = 0; i < aixp->maxtrack; i++) {
        aixp->obuf[i] = at;
        at += aixp->obufsize + aixp->obufxlen;
        rest -= aixp->obufsize + aixp->obufxlen;
        if (rest < 0) {
            goto failed;
        }
        aixp->sjo[i] =
            SJRBF_Create(aixp->obuf[i], aixp->obufsize, aixp->obufxlen);
        if (aixp->sjo[i] == 0) {
            goto failed;
        }
    }
    // @bug logic: nothing tests the room left for the input ring, and
    // SJRBF_Create takes an ibuflen of 0 or below unchecked
    aixp->ibuflen = (rest - IBUF_XLEN) / ADXSTM_SCT_SIZE * ADXSTM_SCT_SIZE;
    aixp->ibufxlen = IBUF_XLEN;
    aixp->ibuf = at;
    // @hack redundant: the store to sj, which memset has cleared
    aixp->sj = 0;
    aixp->sji = SJRBF_Create(aixp->ibuf, aixp->ibuflen, aixp->ibufxlen);
    if (aixp->sji == 0) {
        goto failed;
    }
    // @hack spelling: pass aixp->sj, which is null here, to AIXD_Create instead
    // of 0. AIXP_StartFname gives aixd its joint
    aixp->aixd = AIXD_Create(args->maxtrack, aixp->sj, aixp->sjo);
    if (aixp->aixd == 0) {
        goto failed;
    }
    aixp->stm = ADXSTM_Create(aixp->sji, ADXSTM_POOL_RT);
    if (aixp->stm == 0) {
        goto failed;
    }
    ADXSTM_EntryEosFunc(aixp->stm, aixp_on_stream_end, aixp);
    // @hack redundant: the stores of 0 to fields memset has cleared
    aixp->paused = 0;
    aixp->unk_1b8 = 0;
    aixp->first_segment = 0;
    aixp->segment = 0;
    aixp->lp_start = 0;
    aixp->bufsec = 0.0F;
    aixp->lpsw = 0;
    aixp->follow_seg = 1;
    aixp->lp_end = 1;
    aixp->used = 1;
    return aixp;
failed:
    aixp_destroy(aixp);
    return 0;
}

void AIXP_Destroy(Aixp *aixp)
{
    ADXCRS_Lock();
    aixp_destroy(aixp);
    ADXCRS_Unlock();
}

void AIXP_StartFname(Aixp *aixp, const char *fname, void *dir)
{
    ADXCRS_Lock();
    aixp_start(aixp, fname, dir);
    ADXCRS_Unlock();
}

void AIXP_ExecServer(void)
{
    ADXCRS_Lock();
    aixp_exec_all();
    ADXCRS_Unlock();
}

// the vertical blank server: step the players, then the demultiplexers
int aixp_dec_svr(void *obj)
{
    AIXP_ExecServer();
    AIXD_ExecServer();
    return 0;
}

void AIXP_Init(void)
{
    // @hack redundant: a read of aixp_build, which nothing uses
    aixp_build;
    if (aixp_init_cnt == 0) {
        ADXT_Init();
        AIXD_Init();
        memset(aixp_obj, 0, sizeof(aixp_obj));
        SVM_SetCbSvrId(SVM_SVTYPE_VSYNC, DEC_SVR_ID, aixp_dec_svr, 0,
                       DEC_SVR_NAME_TEXT);
        aixp_main_svr_id =
            SVM_SetCbSvr(SVM_SVTYPE_MAIN, aixp_main_svr, 0, MAIN_SVR_NAME_TEXT);
    }
    aixp_init_cnt++;
}

Aixp *AIXP_Create(int maxtrack, int maxnch, void *work, int worksize)
{
    AixpCreateArgs args;
    Aixp *aixp;
    ADXCRS_Lock();
    // @hack redundant: args cleared, though each of its fields is set below
    memset(&args, 0, sizeof(args));
    args.maxtrack = maxtrack;
    args.maxnch = maxnch;
    // @hack redundant: the store to mode, which memset has cleared
    args.mode = AIXP_MODE_MAXNCH;
    sj_lock();
    aixp = aixp_create(work, worksize, &args);
    sj_unlock();
    ADXCRS_Unlock();
    return aixp;
}
