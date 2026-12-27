// the audio track fills ADXT's ring buffer and supplies SFD_CLOCK_AUDIO. the
// seek path aligns audio with video but goes unused in this build

#include <cri_adxt.h>
#include <math.h>
#include <sj.h>
#include <stdlib.h>
#include <string.h>
#include "adx/adxpd.h"
#include "adx/cfg.h"
#include "sofdec/sfd/audio.h"
#include "sofdec/sfd/clock.h"
#include "sofdec/sfd/condition.h"
#include "sofdec/sfd/error.h"
#include "sofdec/sfd/header.h"
#include "sofdec/sfd/info.h"
#include "sofdec/sfd/library.h"
#include "sofdec/sfd/sfd.h"
#include "sofdec/sfd/stream.h"
#include "sofdec/sfd/track.h"
#include "sofdec/uty.h"

// first tool version with aligned audio after a seek. earlier versions require
// skipping leading zero blocks and finding an audio block boundary
#define ALIGNED_MUX_VERSION SFH_VERSION(1, 8)

int sfd_adxt_init(void);
int sfd_adxt_finish(void);
int sfd_adxt_exec(SfdHandle *sfd);
int sfd_adxt_create(SfdHandle *sfd);
int sfd_adxt_destroy(SfdHandle *sfd);
int sfd_adxt_start(SfdHandle *sfd);
int sfd_adxt_stop(SfdHandle *sfd);
int sfd_adxt_pause(SfdHandle *sfd, int kind);
int sfd_adxt_no_buffer(SfdHandle *sfd);
int sfd_adxt_seek(SfdHandle *sfd);

// return the information block's audio part. it is null without a block, or
// where the track ignores it
static __inline SfdInfoAudio *sfd_adxt_info(SfdHandle *sfd)
{
    SfdAdxtWork *work;
    if (sfd->info.info == 0) {
        return 0;
    }
    work = sfd->tracks[SFD_TRACK_AUDIO].work;
    if (work->ignores_info > 0) {
        return 0;
    }
    return &sfd->info.info->audio;
}

// pause the player and the audio clock, or run them on. before the track's
// start they stay paused
static __inline void sfd_adxt_set_pause(SfdHandle *sfd, int on)
{
    SfdAdxtWork *work = sfd->tracks[SFD_TRACK_AUDIO].work;
    if (on == 0 && work->awaits_start == 1) {
        return;
    }
    ADXT_Pause(work->adxt, on);
    sfd_audio_clock_set_pause(&sfd->clock.audio, on);
}

// hold the player and the audio clock paused where wait is 1. where it is 0,
// run them on, unless the game has paused the handle
static __inline void sfd_adxt_wait_start(SfdHandle *sfd, int wait)
{
    SfdAdxtWork *work = sfd->tracks[SFD_TRACK_AUDIO].work;
    work->awaits_start = wait;
    if (wait == 0 && sfd->paused == 1) {
        return;
    }
    ADXT_Pause(work->adxt, wait);
    sfd_audio_clock_set_pause(&sfd->clock.audio, wait);
}

static int sfd_adxt_standby(SfdHandle *sfd)
{
    return 0;
}

const SfdTrackFunc SFD_tr_ad_adxt[SFD_TRACK_CALLS] = {
    (SfdTrackFunc)sfd_adxt_init,      (SfdTrackFunc)sfd_adxt_finish,
    (SfdTrackFunc)sfd_adxt_exec,      (SfdTrackFunc)sfd_adxt_create,
    (SfdTrackFunc)sfd_adxt_destroy,   (SfdTrackFunc)sfd_adxt_standby,
    (SfdTrackFunc)sfd_adxt_start,     (SfdTrackFunc)sfd_adxt_stop,
    (SfdTrackFunc)sfd_adxt_pause,     (SfdTrackFunc)sfd_adxt_no_buffer,
    (SfdTrackFunc)sfd_adxt_no_buffer, (SfdTrackFunc)sfd_adxt_no_buffer,
    (SfdTrackFunc)sfd_adxt_no_buffer, (SfdTrackFunc)sfd_adxt_seek,
};

// an ADX block of silence
const char sfd_adxt_zero_block[ADXPD_BLOCK_BYTES] = {
#include "sofdec/sfd/adxt/sfd_adxt_zero_block.inc"
};

// what the next audio track is made from
SfdAudioParam sfd_adxt_param = {0};

// the player's last error code. nothing in this build reads it
int sfd_adxt_last_error = 0;

int sfd_adxt_last_stat;

void sfd_adxt_set_out_pan(SfdHandle *sfd, int channel, int pan)
{
    SfdAdxtWork *work = sfd->tracks[SFD_TRACK_AUDIO].work;
    ADXT_SetOutPan(work->adxt, channel, pan);
}

int sfd_adxt_get_out_pan(SfdHandle *sfd, int channel)
{
    // @hack spelling: cast the work pointer in the call rather than storing it
    // in a local
    return ADXT_GetOutPan(
        ((SfdAdxtWork *)sfd->tracks[SFD_TRACK_AUDIO].work)->adxt, channel);
}

void sfd_adxt_set_out_vol(SfdHandle *sfd, int volume)
{
    SfdAdxtWork *work = sfd->tracks[SFD_TRACK_AUDIO].work;
    ADXT_SetOutVol(work->adxt, volume);
}

int sfd_adxt_get_out_vol(SfdHandle *sfd)
{
    // @hack spelling: cast the work pointer in the call rather than storing it
    // in a local
    return ADXT_GetOutVol(
        ((SfdAdxtWork *)sfd->tracks[SFD_TRACK_AUDIO].work)->adxt);
}

#define LOG_NORMAL_SPEED 6.9077554F // ln SFD_NORMAL_SPEED
#define CENTS_PER_LOG 1731.234F // 1200 / ln 2
#define CENTS_PER_SEMITONE 100
#define SEMITONES_PER_CENT 0.01F

void sfd_adxt_set_speed(SfdHandle *sfd, int speed)
{
    SfdAdxtWork *work = sfd->tracks[SFD_TRACK_AUDIO].work;
    ADX_TALK *adxt = work->adxt;
    int transpose;
    int detune;
    float cents;
    if (adxt == 0) {
        return;
    }
    if (speed == SFD_NORMAL_SPEED) {
        transpose = 0;
        detune = 0;
    } else {
        cents = ((float)log(speed) - LOG_NORMAL_SPEED) * CENTS_PER_LOG;
        transpose = (int)(cents * SEMITONES_PER_CENT);
        detune = (int)cents - transpose * CENTS_PER_SEMITONE;
    }
    ADXT_SetTranspose(adxt, transpose, detune);
}

void SFD_SetAdxtPara(SfdAudioParam *prm)
{
    sfd_adxt_param.sj_size = prm->sj_size;
    sfd_adxt_param.sj_extra = prm->sj_extra;
    sfd_adxt_param.sj_buffer = SFD_ALIGNED(prm->sj_buffer);
    sfd_adxt_param.max_channels = prm->max_channels;
    sfd_adxt_param.unk_10 = prm->unk_10;
    sfd_adxt_param.work_size = prm->work_size;
    sfd_adxt_param.work = SFD_ALIGNED(prm->work);
}

int sfd_adxt_init(void)
{
    ADXT_Init();
    CFG_Init();
    UTY_MemsetDword(&sfd_adxt_param, 0, sizeof(sfd_adxt_param) / sizeof(int));
    return 0;
}

int sfd_adxt_finish(void)
{
    CFG_Finish();
    ADXT_Finish();
    return 0;
}

// once the player knows the movie's sample count, put it in the clock's ring of
// sample counts if that ring is empty
static void sfd_adxt_put_samples(SfdHandle *sfd)
{
    SfdAdxtWork *work = sfd->tracks[SFD_TRACK_AUDIO].work;
    ADX_TALK *adxt = work->adxt;
    int samples;
    int rate;
    if (sfd->clock.samples_put != sfd->clock.samples_taken) {
        return;
    }
    samples = ADXT_GetNumSmpl(adxt);
    rate = ADXT_GetSfreq(adxt);
    if (samples > 0 && rate > 0) {
        sfd_concat_put_samples(sfd, samples, rate);
    }
}

// the most bytes one supply copies
#define SUPPLY_LIMIT 0x19000

// copy up to SUPPLY_LIMIT bytes into the first contiguous stretch of free space
// in the player's ring
void sfd_adxt_supply(SfdHandle *sfd, char *data, int size, int *used)
{
    SfdAdxtWork *work = sfd->tracks[SFD_TRACK_AUDIO].work;
    SJ_OBJ *sj = work->sj;
    SJCK chunk;
    SJCK rest;
    int copied;
    sj->vtbl->GetChunk(sj, SJ_LIN_FREE, work->prm.sj_size, &chunk);
    copied = size < chunk.len ? size : chunk.len;
    if (copied >= SUPPLY_LIMIT) {
        copied = SUPPLY_LIMIT;
    }
    UTY_MemcpyByte(chunk.data, data, copied);
    if (copied == 0) {
        sj->vtbl->UngetChunk(sj, SJ_LIN_FREE, &chunk);
    } else {
        SJ_SplitChunk(&chunk, copied, &chunk, &rest);
        sj->vtbl->PutChunk(sj, SJ_LIN_DATA, &chunk);
        sj->vtbl->UngetChunk(sj, SJ_LIN_FREE, &rest);
    }
    work->supplied += copied;
    *used = copied;
}

// size must cover whole blocks. return the byte offset of the first block
// starting with an ADX end code and set *found to 1. if none does, return size
// and set *found to 0
static int sfd_adxt_find_end(char *data, int size, int *found)
{
    int offset;
    int end_size;
    *found = 0;
    for (offset = 0; offset < size;
         offset += ADXPD_BLOCK_BYTES, data += ADXPD_BLOCK_BYTES) {
        if (ADXT_IsEndcode(data, ADXPD_BLOCK_BYTES, &end_size) != 0) {
            *found = 1;
            return offset;
        }
    }
    return offset;
}

#define SEARCH_BLOCKS 2 // the offsets tried lie within these
#define SEARCH_STEP 2 // bytes between candidate block offsets

#define SFD_ERR_NO_ADX_BLOCKS ((int)0xff000c0a)

// return the first alignment where no block starts with a marker byte (high bit
// set). if every alignment hits a marker, consider only those whose first
// marker is an ADX end code. choose the one that reaches furthest into the
// data. if none qualifies, report an error to sfd and return data
static char *sfd_adxt_find_blocks(SfdHandle *sfd, char *data, int size)
{
    char *last_end = 0;
    char *found = 0;
    char *end = data + size;
    char *start;
    char *block;
    int end_size;
    // @hack redundant: the 1, which the loop sets again before any read
    int clean = 1;
    for (start = data; start < data + SEARCH_BLOCKS * ADXPD_BLOCK_BYTES;
         start += SEARCH_STEP) {
        clean = 1;
        for (block = start; block < end; block += ADXPD_BLOCK_BYTES) {
            if (*block < 0) {
                clean = 0;
                break;
            }
        }
        if (clean) {
            break;
        }
        if (ADXT_IsEndcode(block, ADXPD_BLOCK_BYTES, &end_size) != 0 &&
            last_end < block) {
            last_end = block;
            found = start;
        }
    }
    if (!clean) {
        start = found;
        if (start == 0) {
            SFLIB_SetErr(sfd, SFD_ERR_NO_ADX_BLOCKS);
            return data;
        }
    }
    return start;
}

// count the bytes of the input's SJ, and of the player's ring
static void sfd_adxt_count_totals(SfdHandle *sfd)
{
    SfdAdxtWork *work = sfd->tracks[SFD_TRACK_AUDIO].work;
    SJ_OBJ *sj;
    int written;
    int read;
    sfd_stream_get_sj(sfd, sfd->tracks[SFD_TRACK_AUDIO].input, &sj);
    if (sj == 0) {
        return;
    }
    sfd_sj_get_totals(sj, &written, &read);
    sfd->counts.audio_in_written =
        sfd_total_widen(sfd->counts.audio_in_written, written);
    sfd->counts.audio_in_read =
        sfd_total_widen(sfd->counts.audio_in_read, read);
    sfd_sj_get_totals(work->sj, &written, &read);
    sfd->counts.audio_sj.totals.written =
        sfd_total_widen(sfd->counts.audio_sj.totals.written, written);
    sfd->counts.audio_sj.totals.read =
        sfd_total_widen(sfd->counts.audio_sj.totals.read, read);
}

#define SFD_ERR_NO_ADXT_PARA ((int)0xff000c06)

// initialize *work from the parameters saved by SFD_SetAdxtPara and set up the
// audio clock and performance counter. return 0 on success. if no buffers were
// saved, report the error to the library and return it
static int sfd_adxt_work_init(SfdHandle *sfd, SfdAdxtWork *work)
{
    SfdClockTime average_limit;
    SfdClockTime excess_limit;
    SfdClockTime first_offset;
    SfdClockTime next_offset;
    SfdAudioClock *clock;
    if (sfd_adxt_param.sj_buffer == 0 || sfd_adxt_param.work == 0) {
        return SFLIB_SetErr(0, SFD_ERR_NO_ADXT_PARA);
    }
    work->prm = sfd_adxt_param;
    work->adxt = 0;
    work->sj = 0;
    work->time = SFD_TIME_NOT_PLAYING;
    work->time_unit = SFD_NO_UNIT;
    work->awaits_start = 0;
    work->step_samples = 0;
    work->seeked = 0;
    work->samples_dropped = 0;
    work->supply = sfd_adxt_supply;
    work->ignores_info = 0;
    work->svr_freq = SFD_NO_SVR_FREQ;
    work->supplied = 0;
    work->unk_4c = 0;
    clock = &sfd->clock.audio;
    average_limit.time = SFSET_GetCond(sfd, SFD_COND_AVERAGE_LIMIT);
    average_limit.unit = SFD_MICROSECOND_UNIT;
    excess_limit.time = SFSET_GetCond(sfd, SFD_COND_EXCESS_LIMIT);
    excess_limit.unit = SFD_MICROSECOND_UNIT;
    first_offset.time = SFSET_GetCond(sfd, SFD_COND_FIRST_OFFSET);
    first_offset.unit = SFD_MICROSECOND_UNIT;
    next_offset.time = SFSET_GetCond(sfd, SFD_COND_NEXT_OFFSET);
    next_offset.unit = SFD_MICROSECOND_UNIT;
    sfd_audio_clock_reset(clock);
    sfd_audio_clock_set_on(clock, SFSET_GetCond(sfd, SFD_COND_AUDIO_CLOCK));
    sfd_audio_clock_set_average_limit(clock, &average_limit);
    sfd_audio_clock_set_excess_limit(clock, &excess_limit);
    sfd_audio_clock_set_first_offset(clock, &first_offset);
    sfd_audio_clock_set_next_offset(clock, &next_offset);
    sfd_audio_clock_set_movave_count(clock,
                                     SFSET_GetCond(sfd, SFD_COND_MOVAVE_COUNT));
    sfd_tmr_init(SFSET_GetCond(sfd, SFD_COND_TIMER_CHANNEL));
    return 0;
}

// set *time and *unit to the movie's time, which the audio clock draws from the
// player's time and the performance counter
static void sfd_adxt_time(ADX_TALK *adxt, SfdAudioClock *clock, int *time,
                          int *unit)
{
    int played;
    int rate;
    SfdClockTime system;
    SfdClockTime audio;
    SfdClockTime movie;
    sfd_adxt_last_stat = ADXT_GetStat(adxt);
    ADXT_GetTime(adxt, &played, &rate);
    audio.time = played;
    audio.unit = rate;
    system.time = sfd_tmr_get_count();
    system.unit = sfd_tmr_get_frequency();
    sfd_audio_clock_sync(clock, &audio, &system, &movie);
    *time = (int)movie.time;
    *unit = (int)movie.unit;
}

int sfd_adxt_stop(SfdHandle *sfd)
{
    SfdAdxtWork *work = sfd->tracks[SFD_TRACK_AUDIO].work;
    ADXT_Stop(work->adxt);
    return 0;
}

#define SFD_ERR_ADXT_NO_BUFFER ((int)0xff000c03)

int sfd_adxt_no_buffer(SfdHandle *sfd)
{
    return SFLIB_SetErr(sfd, SFD_ERR_ADXT_NO_BUFFER);
}

// pass the first contiguous input region to the supply callback. set *size to
// the number of bytes offered. return 0 or the input error
static int sfd_adxt_transfer(SfdHandle *sfd, int *size)
{
    SfdAdxtWork *work;
    SfdStreamSpans spans;
    int stream;
    int used;
    int result;
    *size = 0;
    stream = sfd->tracks[SFD_TRACK_AUDIO].input;
    work = sfd->tracks[SFD_TRACK_AUDIO].work;
    result = SFBUF_RingGetRead(sfd, stream, &spans);
    if (result != 0) {
        return result;
    }
    *size = spans.pair.first.len;
    work->supply(sfd, (char *)spans.pair.first.data, spans.pair.first.len,
                 &used);
    stream = sfd->tracks[SFD_TRACK_AUDIO].input;
    result = SFBUF_RingAddRead(sfd, stream, used);
    if (result != 0) {
        return result;
    }
    sfd_adxt_count_totals(sfd);
    return 0;
}

static void sfd_adxt_update_prepared(SfdHandle *sfd)
{
    int input = sfd->tracks[SFD_TRACK_AUDIO].input;
    int output = sfd->tracks[SFD_TRACK_AUDIO].outputs[SFD_OUTPUT];
    SfdAdxtWork *work;
    if (SFBUF_GetPrepFlg(sfd, output) == 1) {
        return;
    }
    if (SFBUF_GetPrepFlg(sfd, input) != 1) {
        return;
    }
    work = sfd->tracks[SFD_TRACK_AUDIO].work;
    if (ADXT_GetStat(work->adxt) != ADXT_STAT_PLAYING) {
        return;
    }
    SFBUF_SetPrepFlg(sfd, output, 1);
}

#define SFD_ERR_ADXT_SHRTBUF ((int)0xff000c08)
#define SFD_ERR_ADXT_SNDBLK ((int)0xff000c09)
#define SFD_ERR_ADXT_ERROR ((int)0xff000c07)

// mark output complete when playback finishes or SFD_COND_AUDIO_ERRORS ends
// audio on error. size counts the bytes offered by the last transfer. once
// input ends and size is 0, even an output that received no data is complete
static void sfd_adxt_update_ended(SfdHandle *sfd, int size)
{
    SfdAdxtWork *work = sfd->tracks[SFD_TRACK_AUDIO].work;
    ADX_TALK *adxt = work->adxt;
    int stat = ADXT_GetStat(adxt);
    int code = ADXT_GetErrCode(adxt);
    int input;
    // @hack spelling: local clock holds &sfd->clock.audio. the call could name
    // that address directly
    SfdAudioClock *clock = &sfd->clock.audio;
    if (code != 0) {
        sfd_adxt_last_error = code;
    }
    if (SFSET_GetCond(sfd, SFD_COND_AUDIO_ERRORS) == 0) {
        code = 0;
    } else {
        switch (code) {
        case ADXT_ERR_SNDBLK:
            SFLIB_SetErr(sfd, SFD_ERR_ADXT_SNDBLK);
            break;
        case ADXT_ERR_SHRTBUF:
            SFLIB_SetErr(sfd, SFD_ERR_ADXT_SHRTBUF);
            break;
        case ADXT_ERR_OK:
            break;
        default:
            SFLIB_SetErr(sfd, SFD_ERR_ADXT_ERROR);
            break;
        }
    }
    if (stat == ADXT_STAT_DECEND || stat == ADXT_STAT_PLAYEND) {
        sfd_audio_clock_set_decoding(clock, 0);
    }
    if (stat == ADXT_STAT_PLAYEND || code != 0) {
        SFBUF_SetTermFlg(sfd, sfd->tracks[SFD_TRACK_AUDIO].outputs[SFD_OUTPUT],
                         1);
    }
    input = sfd->tracks[SFD_TRACK_AUDIO].input;
    if (SFBUF_GetTermFlg(sfd, input) == 1 && size == 0) {
        ADXT_TermSupply(adxt);
        if (work->supplied == 0) {
            SFBUF_SetTermFlg(
                sfd, sfd->tracks[SFD_TRACK_AUDIO].outputs[SFD_OUTPUT], 1);
        }
    }
}

// fill the information block's audio part, once the ADX header is read
static void sfd_adxt_fill_info(SfdHandle *sfd)
{
    SfdInfoAudio *info = sfd_adxt_info(sfd);
    SfdAdxtWork *work;
    ADX_TALK *adxt;
    int stat;
    if (info == 0) {
        return;
    }
    if (info->part.set != 0) {
        return;
    }
    work = sfd->tracks[SFD_TRACK_AUDIO].work;
    adxt = work->adxt;
    stat = ADXT_GetStat(adxt);
    if (stat == ADXT_STAT_STOP || stat == ADXT_STAT_DECINFO) {
        return;
    }
    info->sample_rate = ADXT_GetSfreq(adxt);
    info->samples = ADXT_GetNumSmpl(adxt);
    info->channels = ADXT_GetNumChan(adxt);
    info->part.byte_rate = info->sample_rate * info->channels *
                           (ADXPD_BLOCK_BYTES / 2) / (ADXPD_BLOCK_SAMPLES / 2);
    info->part.fixed = 1;
    info->part.set = 1;
}

// reuse the player retained during a handle rebuild or create a player. return
// null if neither is available
static ADX_TALK *sfd_adxt_create_player(SfdAudioParam *prm)
{
    ADX_TALK *adxt;
    if (sfd_resetting() != 1) {
        adxt = ADXT_Create(prm->max_channels, prm->work, prm->work_size);
    } else {
        adxt = SFLIB_libwork.adxt_kept;
    }
    if (adxt == 0) {
        return 0;
    }
    ADXT_SetAutoRcvr(adxt, ADXT_RMODE_NOACT);
    return adxt;
}

// SFD_CLOCK_AUDIO's source. its time never goes back, and it stands still once
// the handle no longer plays
int sfd_adxt_get_time(SfdHandle *sfd, int *time, int *unit)
{
    SfdAdxtWork *work = sfd->tracks[SFD_TRACK_AUDIO].work;
    ADX_TALK *adxt = work->adxt;
    int now;
    int now_unit;
    if (SFTIM_ChkRegularTime(sfd, time, unit) != 0) {
        if (sfd->stat == SFD_STAT_PLAYING) {
            sfd_adxt_time(adxt, &sfd->clock.audio, &now, &now_unit);
            if (work->time < now) {
                work->time = now;
                work->time_unit = now_unit;
            }
        }
        *time = work->time;
        *unit = work->time_unit;
    }
    return 0;
}

// when rebuilding a handle, keep the stopped player for the next track. restore
// this track's creation parameters in sfd_adxt_param
int sfd_adxt_destroy(SfdHandle *sfd)
{
    SfdAdxtWork *work = sfd->tracks[SFD_TRACK_AUDIO].work;
    // @bug memory: work is null where the handle was made while SFD_COND_AUDIO
    // was 0
    ADX_TALK *adxt = work->adxt;
    SJ_OBJ *sj = work->sj;
    if (adxt != 0) {
        sfd_adxt_param = work->prm;
        if (sfd_resetting() != 1) {
            ADXT_Destroy(adxt);
        } else {
            ADXT_Stop(((SfdAdxtWork *)sfd->tracks[SFD_TRACK_AUDIO].work)->adxt);
            SFLIB_libwork.adxt_kept = adxt;
        }
        sj->vtbl->Destroy(sj);
        sfd_tmr_finish();
    }
    return 0;
}

static int sfd_adxt_server(SfdHandle *sfd)
{
    SfdAdxtWork *work;
    ADX_TALK *adxt;
    int size;
    int result;
    int frequency;
    int output;
    if (SFSET_GetCond(sfd, SFD_COND_AUDIO) == 0) {
        return 0;
    }
    output = sfd->tracks[SFD_TRACK_AUDIO].outputs[SFD_OUTPUT];
    if (SFBUF_GetTermFlg(sfd, output) == 1) {
        return 0;
    }
    result = sfd_adxt_transfer(sfd, &size);
    sfd_adxt_update_prepared(sfd);
    sfd_adxt_update_ended(sfd, size);
    sfd_adxt_fill_info(sfd);
    work = sfd->tracks[SFD_TRACK_AUDIO].work;
    // @hack spelling: adxt takes work->adxt before the condition.
    // ADXT_SetSvrFreq could receive work->adxt directly
    adxt = work->adxt;
    frequency = SFSET_GetCond(sfd, SFD_COND_AUDIO_SERVER_FREQUENCY);
    if (work->svr_freq != frequency) {
        work->svr_freq = frequency;
        ADXT_SetSvrFreq(adxt, frequency);
    }
    sfd_adxt_put_samples(sfd);
    return result;
}

// after the ADX header, drop whole blocks if audio starts before video or
// insert silence if it starts later. disable audio if it ends before it can
// start. switch to sfd_adxt_supply once the starts are within one block
void sfd_adxt_supply_sync(SfdHandle *sfd, char *data, int size, int *used)
{
    SfdAdxtWork *work;
    SfdClock *clock;
    SfdInfoAudio *info;
    int channels;
    int rate;
    int audio_start;
    int video_start;
    int start_known;
    int lead;
    int drop;
    int blocks_bytes;
    int offered;
    int dropped;
    int ended;
    int end_size;
    int silence;
    int inserted;
    ADX_TALK *adxt;
    *used = 0;
    work = sfd->tracks[SFD_TRACK_AUDIO].work;
    clock = &sfd->clock;
    info = sfd_adxt_info(sfd);
    if (info != 0) {
        channels = info->channels;
        rate = info->sample_rate;
        audio_start = sfd_time_audio_start(clock, rate);
        if (audio_start < 0) {
            return;
        }
        if (SFSET_GetCond(sfd, SFD_COND_VIDEO) == 0) {
            SFTIM_SetStartTime(clock, audio_start, rate);
            work->supply = sfd_adxt_supply;
            return;
        }
    }
    if (info == 0) {
        work->supply = sfd_adxt_supply;
        return;
    }
    video_start = sfd_time_first_picture(clock, rate, &start_known);
    if (video_start < 0) {
        return;
    }
    SFTIM_SetStartTime(clock, video_start, rate);
    dropped = 0;
    lead = video_start - work->samples_dropped - audio_start;
    if (lead >= 0) {
        drop = lead / ADXPD_BLOCK_SAMPLES * channels * ADXPD_BLOCK_BYTES;
        ended = 0;
        if (drop > 0) {
            blocks_bytes = channels * ADXPD_BLOCK_BYTES;
            offered =
                min(size / blocks_bytes * channels * ADXPD_BLOCK_BYTES, drop);
            dropped = sfd_adxt_find_end(data, offered, &ended);
            work->samples_dropped +=
                dropped / blocks_bytes * ADXPD_BLOCK_SAMPLES;
            drop -= offered;
        }
        if (drop <= 0 && start_known != 0) {
            work->supply = sfd_adxt_supply;
            // @bug logic: this replaces sfd_adxt_find_end's result with a test
            // of data's first block. an end code that stopped the drop is
            // forgotten, and the audio stays on. nothing in this build seeks,
            // so this never runs
            ended = ADXT_IsEndcode(data, size, &end_size);
        }
        if (ended != 0) {
            SFSET_SetCond(sfd, SFD_COND_AUDIO, 0);
        }
    } else if (start_known != 0) {
        silence = -(lead / ADXPD_BLOCK_SAMPLES) * ADXPD_BLOCK_SAMPLES;
        if (silence > 0) {
            adxt = ((SfdAdxtWork *)sfd->tracks[SFD_TRACK_AUDIO].work)->adxt;
            inserted = ADXT_InsertSilence(adxt, channels, silence);
            work->samples_dropped -= inserted;
            silence -= inserted;
        }
        if (silence <= 0) {
            work->supply = sfd_adxt_supply;
        }
    }
    *used = dropped;
    sfd->counts.audio_dropped += dropped;
}

// the bytes to wait for before looking for an ADX header
#define ADX_HEADER_INPUT 0x120

// the supply past any blocks of zeros: drop the ADX header, or in a movie
// before ALIGNED_MUX_VERSION, the bytes before the first whole block
void sfd_adxt_supply_header(SfdHandle *sfd, char *data, int size, int *used)
{
    SfdAdxtWork *work;
    int dropped;
    int header_size;
    *used = 0;
    work = sfd->tracks[SFD_TRACK_AUDIO].work;
    if (size < ADX_HEADER_INPUT) {
        return;
    }
    if (ADXT_IsHeader(data, size, &header_size) != 0) {
        dropped = header_size;
    } else if (SFHDS_GetMuxVerNum(sfd) >= ALIGNED_MUX_VERSION) {
        dropped = 0;
    } else {
        dropped = sfd_adxt_find_blocks(sfd, data, size) - data;
    }
    work->supply = sfd_adxt_supply_sync;
    *used = dropped;
    sfd->counts.audio_dropped += dropped;
}

// the first supply after a seek: in a movie before ALIGNED_MUX_VERSION, drop
// the blocks of zeros that open the audio
void sfd_adxt_supply_zeros(SfdHandle *sfd, char *data, int size, int *used)
{
    SfdAdxtWork *work;
    SfdInfoAudio *info;
    int dropped;
    *used = 0;
    work = sfd->tracks[SFD_TRACK_AUDIO].work;
    if (SFHDS_GetMuxVerNum(sfd) >= ALIGNED_MUX_VERSION) {
        work->supply = sfd_adxt_supply_header;
        return;
    }
    for (dropped = 0; dropped < size - ADXPD_BLOCK_BYTES;
         dropped += ADXPD_BLOCK_BYTES) {
        if (memcmp(data + dropped, sfd_adxt_zero_block, ADXPD_BLOCK_BYTES) !=
            0) {
            work->supply = sfd_adxt_supply_header;
            break;
        }
    }
    *used = dropped;
    sfd->counts.audio_dropped += dropped;
    info = sfd_adxt_info(sfd);
    if (info != 0) {
        work->samples_dropped += dropped /
                                 (info->channels * ADXPD_BLOCK_BYTES) *
                                 ADXPD_BLOCK_SAMPLES;
    }
}

int sfd_adxt_start(SfdHandle *sfd)
{
    sfd_adxt_wait_start(sfd, 0);
    return 0;
}

// each step asks ADXT to drop one frame of samples plus any still pending. this
// build drops none, so step_samples grows until playback resumes
int sfd_adxt_pause(SfdHandle *sfd, int kind)
{
    SfdAdxtWork *work = sfd->tracks[SFD_TRACK_AUDIO].work;
    ADX_TALK *adxt = work->adxt;
    SfdClockTime step;
    switch (kind) {
    case SFD_PAUSE_OFF:
        work->step_samples = 0;
        sfd_adxt_set_pause(sfd, 0);
        break;
    case SFD_PAUSE_ON:
        sfd_adxt_set_pause(sfd, 1);
        break;
    case SFD_PAUSE_STEP: {
        int stat = ADXT_GetStat(adxt);
        if (stat != ADXT_STAT_STOP && stat != ADXT_STAT_DECINFO) {
            int rate = ADXT_GetSfreq(adxt);
            int length;
            int samples;
            int total;
            SFTIM_GetTimeOneFrmVideo(sfd, &length, &samples);
            samples = UTY_MulAbDivC(rate, length, samples);
            total = work->step_samples + samples;
            work->step_samples = total - ADXT_DiscardSmpl(adxt, total);
            step.time = samples;
            step.unit = rate;
            sfd_audio_clock_add_step(&sfd->clock.audio, &step);
        }
        break;
    }
    }
    return 0;
}

// SFD_TRACK_SEEK, which nothing in this build calls: give the player the ADX
// header that the seek passes over, made from the information block, and start
// the supply again
int sfd_adxt_seek(SfdHandle *sfd)
{
    SfdInfoAudio *info = sfd_adxt_info(sfd);
    SfdAdxtWork *work;
    ADX_TALK *adxt;
    if (info == 0) {
        return 0;
    }
    work = sfd->tracks[SFD_TRACK_AUDIO].work;
    adxt = work->adxt;
    if (work->seeked == 0 && info->part.set != 0) {
        CFG_PutAdxHeader(adxt, info->channels, info->sample_rate,
                         info->samples);
        ADXT_SetTimeOfst(adxt, 0);
        work->seeked = 1;
        work->supply = sfd_adxt_supply_zeros;
    }
    return 0;
}

int sfd_adxt_exec(SfdHandle *sfd)
{
    return sfd_adxt_server(sfd);
}

#define SFD_ERR_NO_ADXT_SJ ((int)0xff000c05)

int sfd_adxt_create(SfdHandle *sfd)
{
    SfdAdxtWork *work;
    SfdAudioParam *prm;
    SfdAudioOutput *output;
    ADX_TALK *adxt;
    SJ_OBJ *sj;
    int result;
    if (SFSET_GetCond(sfd, SFD_COND_AUDIO) == 0) {
        return 0;
    }
    work = &sfd->audio;
    sfd->tracks[SFD_TRACK_AUDIO].work = work;
    prm = &work->prm;
    result = sfd_adxt_work_init(sfd, work);
    if (result != 0) {
        return result;
    }
    adxt = sfd_adxt_create_player(prm);
    // @bug memory: both returns below leave the performance counter in use, as
    // sfd_adxt_work_init counted it. the second leaves the player in use too
    if (adxt == 0) {
        return SFLIB_SetErr(0, SFD_ERR_NO_ADXT_PLAYER);
    }
    sj = SJRBF_Create(prm->sj_buffer, prm->sj_size, prm->sj_extra);
    if (sj == 0) {
        return SFLIB_SetErr(0, SFD_ERR_NO_ADXT_SJ);
    }
    work->adxt = adxt;
    work->sj = sj;
    output = &sfd->audio_out;
    sfd->tracks[SFD_TRACK_AUDIO_OUT].work = output;
    output->rna = adxt->rna;
    output->set_pan = sfd_adxt_set_out_pan;
    output->get_pan = sfd_adxt_get_out_pan;
    output->set_vol = sfd_adxt_set_out_vol;
    output->get_vol = sfd_adxt_get_out_vol;
    output->set_speed = sfd_adxt_set_speed;
    ADXT_StartSj(adxt, sj);
    sfd_adxt_wait_start(sfd, 1);
    SFTIM_SetTimeFn(sfd, sfd_adxt_get_time, SFD_CLOCK_AUDIO);
    SFSET_SetCond(sfd, SFD_COND_CLOCK, SFD_CLOCK_AUDIO);
    return 0;
}
