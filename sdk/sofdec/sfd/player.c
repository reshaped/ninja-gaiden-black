// the server advances each SFD handle toward the requested playback state

#include <sj.h>
#include "sofdec/sfd/clock.h"
#include "sofdec/sfd/condition.h"
#include "sofdec/sfd/error.h"
#include "sofdec/sfd/header.h"
#include "sofdec/sfd/info.h"
#include "sofdec/sfd/library.h"
#include "sofdec/sfd/sfd.h"
#include "sofdec/sfd/stream.h"
#include "sofdec/sfd/track.h"
#include "sofdec/sfd/video.h"
#include "sofdec/uty.h"

// SFD_AddWritePtr or SFD_TermSupply rejected the handle
#define SFD_ERR_SUPPLY ((int)0xff000135)
// SFD_GetFrm or SFD_RelFrm called after another frame API was selected
#define SFD_ERR_FRAME_API ((int)0xff000207)
// stream fill threshold for automatic resume
#define FILLED_PERCENT 80
#define NO_FREE_PLACE (-1)

// receives the frame returned by SFD_GetFrm, or null if none is due
typedef void (*SfdFrameHook)(SfdHandle *sfd, SfdFrameInfo *frame);
// shared signature for SFD_COND_DECODE_CALLBACK and SFD_COND_SKIP_CALLBACK
typedef void (*SfdPictureCallback)(SfdHandle *sfd, int coding_type,
                                   SfdCounts *counts);
// receives the hook state saved across a rebuild
typedef void (*SfdRebuildHook)(SfdHookState *state);

const int SFPLY_cond_dfl[SFD_CONDITIONS] = {
#include "sofdec/sfd/player/SFPLY_cond_dfl.inc"
};

// initially 0. the first work_size accepted by sfd_build sets the size for
// every subsequent handle
unsigned int sfd_work_size;

// this build never installs either hook
SfdFrameHook sfd_frame_hook;
SfdRebuildHook sfd_rebuild_hook;

void SFD_VbIn(void)
{
    SFTIM_VbIn();
}

int sfd_is_idle(SfdHandle *sfd)
{
    int stat = sfd->stat;
    if (stat == SFD_STAT_STOPPED || stat == SFD_STAT_PREPARING ||
        stat == SFD_STAT_STANDBY || stat == SFD_STAT_PLAYING) {
        return sfd->exec == 0;
    }
    return 1;
}

int sfd_all_idle(void)
{
    int i;
    for (i = 0; i < SFD_HANDLES; i++) {
        SfdHandle *sfd = SFLIB_libwork.handles[i];
        if (SFLIB_CheckHn(sfd) == 0) {
            int stat = sfd->stat;
            if ((stat == SFD_STAT_STOPPED || stat == SFD_STAT_PREPARING ||
                 stat == SFD_STAT_STANDBY || stat == SFD_STAT_PLAYING) &&
                sfd->exec != 0) {
                return 0;
            }
        }
    }
    return 1;
}

// return 1 when every enabled output is ready or has ended
static int sfd_tracks_ready(SfdHandle *sfd)
{
    int video;
    int audio;
    if (SFSET_GetCond(sfd, SFD_COND_VIDEO) == 0) {
        video = 1;
    } else {
        video = SFTRN_GetPrepFlg(sfd, SFD_TRACK_VIDEO_OUT);
        video |= SFTRN_GetTermFlg(sfd, SFD_TRACK_VIDEO_OUT);
    }
    if (SFSET_GetCond(sfd, SFD_COND_AUDIO) == 0) {
        audio = 1;
    } else {
        audio = SFTRN_GetPrepFlg(sfd, SFD_TRACK_AUDIO_OUT);
        audio |= SFTRN_GetTermFlg(sfd, SFD_TRACK_AUDIO_OUT);
    }
    return video && audio;
}

// disable empty video and audio streams and record which tracks remain enabled
static void sfd_drop_empty_tracks(SfdHandle *sfd)
{
    if (sfd->conds[SFD_COND_VIDEO] == 1 &&
        sfd_stream_written_total(sfd, SFD_STREAM_VIDEO) == 0 &&
        sfd_stream_read_total(sfd, SFD_STREAM_VIDEO) == 0) {
        sfd->conds[SFD_COND_VIDEO] = 0;
    }
    if (sfd->conds[SFD_COND_AUDIO] == 1 &&
        sfd_stream_written_total(sfd, SFD_STREAM_AUDIO) == 0 &&
        sfd_stream_read_total(sfd, SFD_STREAM_AUDIO) == 0) {
        sfd->conds[SFD_COND_AUDIO] = 0;
    }
    sfd_info_set_tracks(sfd, sfd->conds[SFD_COND_VIDEO],
                        sfd->conds[SFD_COND_AUDIO]);
}

static void sfd_choose_end_trigger(SfdHandle *sfd)
{
    int playing = 0;
    int trigger;
    if (sfd->conds[SFD_COND_AUDIO] == 1) {
        playing = SFD_END_AUDIO;
    }
    if (sfd->conds[SFD_COND_VIDEO] == 1) {
        playing |= SFD_END_VIDEO;
    }
    switch (playing) {
    case SFD_END_AUDIO:
        trigger = SFD_END_AUDIO;
        break;
    case SFD_END_VIDEO:
        trigger = SFD_END_VIDEO;
        break;
    case SFD_END_AUDIO | SFD_END_VIDEO:
        trigger = SFSET_GetCond(sfd, SFD_COND_END_TRIGGER);
        if (trigger == SFD_END_BOTH &&
            (sfd_tmr_unusable() != 0 ||
             SFSET_GetCond(sfd, SFD_COND_AUDIO_CLOCK) == 0)) {
            trigger = SFD_END_EITHER;
        }
        break;
    default:
        trigger = SFD_END_EITHER;
        break;
    }
    SFSET_SetCond(sfd, SFD_COND_END_TRIGGER, trigger);
}

// once a stream or an active output ends, waiting for more data could pause
// playback indefinitely
static int sfd_any_track_ended(SfdHandle *sfd)
{
    int i;
    if (SFSET_GetCond(sfd, SFD_COND_VIDEO) != 0 &&
        SFTRN_GetTermFlg(sfd, SFD_TRACK_VIDEO_OUT) != 0) {
        return 1;
    }
    if (SFSET_GetCond(sfd, SFD_COND_AUDIO) != 0 &&
        SFTRN_GetTermFlg(sfd, SFD_TRACK_AUDIO_OUT) != 0) {
        return 1;
    }
    for (i = 0; i < SFD_STREAMS; i++) {
        if (SFBUF_GetTermFlg(sfd, i) != 0) {
            return 1;
        }
    }
    return 0;
}

static int sfd_video_stream_is_filled(SfdHandle *sfd)
{
    SfdStreamSj *stream =
        &sfd->streams[sfd->tracks[SFD_TRACK_VIDEO].input].data.sj;
    int bytes =
        stream->supply.sj->vtbl->GetNumData(stream->supply.sj, SJ_LIN_DATA);
    if (bytes < stream->supply.size * FILLED_PERCENT / 100 &&
        bytes < SFSET_GetCond(sfd, SFD_COND_RESUME_BYTES)) {
        return 0;
    }
    return 1;
}

static int sfd_audio_stream_is_filled(SfdHandle *sfd)
{
    SfdStreamSj *stream =
        &sfd->streams[sfd->tracks[SFD_TRACK_AUDIO].input].data.sj;
    int bytes =
        stream->supply.sj->vtbl->GetNumData(stream->supply.sj, SJ_LIN_DATA);
    return bytes >= stream->supply.size * FILLED_PERCENT / 100;
}

static int sfd_end_time_passed(SfdHandle *sfd)
{
    int time;
    int unit;
    int end = sfd->conds[SFD_COND_END_TIME];
    int end_unit = sfd->conds[SFD_COND_END_UNIT];
    if (end == SFD_NO_END_TIME) {
        return 0;
    }
    sfd_time_now(sfd, &time, &unit);
    if (time < 0) {
        return 0;
    }
    if (UTY_CmpTime(time, unit, end, end_unit) == 0) {
        return 1;
    }
    return 0;
}

// return 1 if neither audio nor video is enabled. otherwise test the output
// flags selected by SFD_COND_END_TRIGGER
static int sfd_tracks_done(SfdHandle *sfd)
{
    int done;
    int video;
    int audio;
    if (sfd->conds[SFD_COND_AUDIO] == 0 && sfd->conds[SFD_COND_VIDEO] == 0) {
        return 1;
    }
    done = 0;
    video = SFTRN_GetTermFlg(sfd, SFD_TRACK_VIDEO_OUT);
    audio = SFTRN_GetTermFlg(sfd, SFD_TRACK_AUDIO_OUT);
    switch (SFSET_GetCond(sfd, SFD_COND_END_TRIGGER)) {
    case SFD_END_AUDIO:
        done = audio;
        break;
    case SFD_END_VIDEO:
        done = video;
        break;
    case SFD_END_EITHER:
        done = video | audio;
        break;
    case SFD_END_BOTH:
        done = video & audio;
        break;
    }
    return done;
}

static int sfd_play_limit_reached(SfdHandle *sfd)
{
    int time;
    int unit;
    int limit;
    if (sfd->stat == SFD_STAT_PLAYING && sfd->paused != 1 &&
        sfd->counts.auto_paused != 1 &&
        SFTIM_GetTimeSub(sfd, &time, &unit) == 0 && time >= 0) {
        limit = SFSET_GetCond(sfd, SFD_COND_PLAY_LIMIT);
        return sfd_time_not_after(limit, SFD_MILLISECOND_UNIT, time, unit) != 0;
    }
    return 0;
}

static void sfd_movie_info_init(SfdMovieInfo *movie)
{
    UTY_MemsetDword(movie, 0, sizeof(*movie) / sizeof(int));
    // @hack redundant: UTY_MemsetDword already zeroed these fields
    movie->width = 0;
    movie->height = 0;
    movie->mb_width = 0;
    movie->mb_height = 0;
    movie->bit_rate = 0;
    movie->picture_rate = 0;
    movie->mux_rate = 0;
    movie->fixed = 1;
    movie->vbv_size = 0;
    movie->counts.audio = SFD_HEADER_UNREAD;
    movie->counts.video = SFD_HEADER_UNREAD;
    movie->counts.private_streams = SFD_HEADER_UNREAD;
}

static void sfd_timers_init(SfdTimers *timers)
{
    int i;
    UTY_MemsetDword(timers, 0, sizeof(*timers) / sizeof(int));
    for (i = 0; i <= SFD_PICTURE_D; i++) {
        sfd_timer_reset(&timers->decode[i]);
    }
    sfd_timer_reset(&timers->server);
    // @hack redundant: UTY_MemsetDword already zeroed these fields
    timers->start = 0;
    timers->end = 0;
    timers->unit = 0;
    timers->frames = 0;
    timers->rate = 0;
}

void SFPLY_AddDecPic(SfdHandle *sfd, int count, int coding_type)
{
    SfdCounts *counts = &sfd->counts;
    SfdPictureCallback callback;
    counts->decoded += count;
    callback = (SfdPictureCallback)SFSET_GetCond(sfd, SFD_COND_DECODE_CALLBACK);
    if (callback != 0) {
        callback(sfd, coding_type, counts);
    }
}

void SFPLY_AddSkipPic(SfdHandle *sfd, int count, int coding_type)
{
    SfdCounts *counts = &sfd->counts;
    SfdPictureCallback callback;
    counts->skipped += count;
    callback = (SfdPictureCallback)SFSET_GetCond(sfd, SFD_COND_SKIP_CALLBACK);
    if (callback != 0) {
        callback(sfd, coding_type, counts);
    }
}

int sfd_resetting(void)
{
    return SFLIB_libwork.resetting;
}

#define SFD_ERR_GET_WRITE_PTR ((int)0xff000134)

// the supply track forwards these calls to SFBUF_RingGetWrite and
// SFBUF_RingAddWrite on its output stream. both reject an invalid handle and
// return 0 if the supply track is absent
int SFD_GetWritePtr(SfdHandle *sfd, SfdStreamSpans *spans)
{
    if (SFLIB_CheckHn(sfd) != 0) {
        return SFLIB_SetErr(0, SFD_ERR_GET_WRITE_PTR);
    }
    return SFTRN_CallTrtTrif(sfd, SFD_TRACK_SUPPLY, SFD_TRACK_GET_WRITE, spans,
                             0);
}

int SFD_AddWritePtr(SfdHandle *sfd, int size, int written)
{
    if (SFLIB_CheckHn(sfd) != 0) {
        return SFLIB_SetErr(0, SFD_ERR_SUPPLY);
    }
    return SFTRN_CallTrtTrif(sfd, SFD_TRACK_SUPPLY, SFD_TRACK_ADD_WRITE,
                             (void *)size, (void *)written);
}

int SFD_TermSupply(SfdHandle *sfd)
{
    int stream;
    if (SFLIB_CheckHn(sfd) != 0) {
        return SFLIB_SetErr(0, SFD_ERR_SUPPLY);
    }
    stream = sfd->tracks[SFD_TRACK_SUPPLY].outputs[SFD_OUTPUT];
    if (SFBUF_GetTermFlg(sfd, stream) != 1) {
        SFBUF_SetTermFlg(sfd, stream, 1);
        sfd->exec = 1;
    }
    return 0;
}

// average frames delivered per second since the first frame
void sfd_count_rate(SfdHandle *sfd)
{
    sfd->timers.end = sfd_get_time();
    sfd->timers.unit = sfd_get_time_unit();
    sfd->timers.frames = sfd->counts.frames_got;
    if (sfd->timers.end - sfd->timers.start != 0) {
        sfd->timers.rate = (float)(sfd->counts.frames_got * sfd->timers.unit) /
                           (sfd->timers.end - sfd->timers.start);
    }
}

#define SFD_ERR_SET_SUPPLY ((int)0xff000139)

int sfd_set_supply(SfdHandle *sfd, SfdStreamSupply *supply)
{
    if (SFLIB_CheckHn(sfd) != 0) {
        return SFLIB_SetErr(0, SFD_ERR_SET_SUPPLY);
    }
    return sfd_streams_set_supply(sfd, supply);
}

#define SFD_ERR_CONDITION_DEFAULTS ((int)0xff000201)

void SFPLY_Init(void)
{
    // @bug logic: startup reports an error unconditionally. the library saves
    // only the first error code, so later failures can't replace this one
    SFLIB_SetErr(0, SFD_ERR_CONDITION_DEFAULTS);
    sfd_frame_hook = 0;
}

static void sfd_prepare(SfdHandle *sfd)
{
    sfd_drop_empty_tracks(sfd);
    if (sfd->conds[SFD_COND_AUDIO] == 0 &&
        sfd->conds[SFD_COND_CLOCK] == SFD_CLOCK_AUDIO) {
        SFSET_SetCond(sfd, SFD_COND_CLOCK, SFD_CLOCK_VSYNC);
    }
    if (sfd->conds[SFD_COND_VIDEO] == 0 &&
        sfd->conds[SFD_COND_CLOCK] == SFD_CLOCK_VSYNC) {
        SFSET_SetCond(sfd, SFD_COND_CLOCK, SFD_CLOCK_AUDIO);
    }
    sfd_choose_end_trigger(sfd);
}

static int sfd_can_play(SfdHandle *sfd)
{
    if (sfd->conds[SFD_COND_DISPLAY_ALWAYS] == 0) {
        return 1;
    }
    if (sfd->conds[SFD_COND_VIDEO] == 0) {
        return 1;
    }
    if (sfd->clock.display_count != 0) {
        return 1;
    }
    if (sfd->clock.vsync_due_time >= sfd->conds[SFD_COND_DRAW_DELAY]) {
        return 1;
    }
    if (sfd_tracks_done(sfd)) {
        return 1;
    }
    return 0;
}

// return 1 to pause playback when the streams run dry and the last
// decoded picture leads the clock by less than SFD_COND_PAUSE_MARGIN.
// otherwise return 0
static int sfd_should_pause(SfdHandle *sfd)
{
    int time;
    int unit;
    int latest;
    int latest_unit;
    int margin;
    if (SFSET_GetCond(sfd, SFD_COND_AUTO_PAUSE) == 0) {
        return 0;
    }
    if (SFSET_GetCond(sfd, SFD_COND_CLOCK) == SFD_CLOCK_NONE) {
        return 0;
    }
    if (sfd->paused != 0) {
        return 0;
    }
    if (sfd->stat != SFD_STAT_PLAYING) {
        return 0;
    }
    if (sfd_any_track_ended(sfd) != 0) {
        return 0;
    }
    if (SFSET_GetCond(sfd, SFD_COND_VIDEO) == 1 &&
        sfd->counts.video_starved == 0) {
        return 0;
    }
    if (SFSET_GetCond(sfd, SFD_COND_AUDIO) == 1 &&
        sfd_stream_data_bytes(sfd, SFD_STREAM_AUDIO) > 0) {
        return 0;
    }
    if (SFTRN_IsSetup(sfd, SFD_TRACK_SYSTEM) != 0 &&
        sfd_stream_data_bytes(sfd, SFD_STREAM_SYSTEM) > 0) {
        return 0;
    }
    if (SFSET_GetCond(sfd, SFD_COND_VIDEO) == 1 &&
        sfd_video_stream_is_filled(sfd) != 0) {
        return 0;
    }
    sfd_time_now(sfd, &time, &unit);
    latest = sfd->clock.latest_time;
    latest_unit = sfd->clock.latest_unit;
    margin = SFSET_GetCond(sfd, SFD_COND_PAUSE_MARGIN);
    latest -= UTY_MulAbDivC(margin, latest_unit, SFD_MICROSECOND_UNIT);
    if (time <= 0 || latest <= 0) {
        return 0;
    }
    return sfd_time_not_after(time, unit, latest, latest_unit) == 0;
}

// resume after an automatic pause if a stream ends, an audio or video buffer
// fills, or the newest decoded picture leads the clock by at least
// SFD_COND_RESUME_MARGIN
static int sfd_should_resume(SfdHandle *sfd)
{
    int time;
    int unit;
    int latest;
    int latest_unit;
    int margin;
    if (sfd_any_track_ended(sfd) != 0) {
        return 1;
    }
    if (SFSET_GetCond(sfd, SFD_COND_VIDEO) == 1 &&
        sfd_video_stream_is_filled(sfd) != 0) {
        return 1;
    }
    if (SFSET_GetCond(sfd, SFD_COND_AUDIO) == 1 &&
        sfd_audio_stream_is_filled(sfd) != 0) {
        return 1;
    }
    sfd_time_now(sfd, &time, &unit);
    latest = sfd->clock.latest_time;
    latest_unit = sfd->clock.latest_unit;
    margin = SFSET_GetCond(sfd, SFD_COND_RESUME_MARGIN);
    latest -= UTY_MulAbDivC(margin, latest_unit, SFD_MICROSECOND_UNIT);
    if (sfd_time_not_after(time, unit, latest, latest_unit) != 0) {
        return 1;
    }
    return 0;
}

static void sfd_counts_init(SfdCounts *counts)
{
    int i;
    UTY_MemsetDword(counts, 0, sizeof(*counts) / sizeof(int));
    // @hack redundant: UTY_MemsetDword already zeroed these fields
    counts->decoded = 0;
    counts->skipped = 0;
    counts->dct_counts[0] = 0;
    counts->dct_counts[1] = 0;
    counts->empty_b_skipped = 0;
    counts->frames_got = 0;
    counts->frames_released = 0;
    counts->auto_paused = 0;
    counts->auto_pauses = 0;
    counts->video_starved = 0;
    counts->no_free_picture = 0;
    counts->unk_30 = 0;
    counts->system_written = 0;
    counts->system_read = 0;
    counts->system_stray = 0;
    counts->video_written = 0;
    counts->video_read = 0;
    counts->video_skipped = 0;
    counts->audio_in_written = 0;
    counts->audio_in_read = 0;
    counts->audio_dropped = 0;
    for (i = 0; i < sizeof(counts->audio_sj.words) / sizeof(int); i++) {
        counts->audio_sj.words[i] = 0;
    }
}

#define SFD_ERR_START ((int)0xff000132)

int SFD_Start(SfdHandle *sfd)
{
    int result;
    if (SFLIB_CheckHn(sfd) != 0) {
        return SFLIB_SetErr(0, SFD_ERR_START);
    }
    if (SFSET_GetCond(sfd, SFD_COND_PLAY_MODE) == SFD_PLAY_HEADERS) {
        result = sfd_standby(sfd);
        sfd->exec = 1;
        return result;
    }
    sfd->wanted_stat = SFD_STAT_PLAYING;
    sfd->exec = 1;
    return 0;
}

#define SFD_ERR_GET_FRM ((int)0xff000136)

int SFD_GetFrm(SfdHandle *sfd, SfdFrameInfo **frame)
{
    int result;
    *frame = 0;
    if (SFLIB_CheckHn(sfd) != 0) {
        return SFLIB_SetErr(0, SFD_ERR_GET_FRM);
    }
    if (sfd->frame_api == SFD_FRAME_API_NONE) {
        sfd->frame_api = SFD_FRAME_API_FRAMES;
    } else if (sfd->frame_api != SFD_FRAME_API_FRAMES) {
        // @hack redundant: the result is already an error
        result = SFLIB_SetErr(sfd, SFD_ERR_FRAME_API);
        if (result != 0) {
            return result;
        }
    }
    result = SFTRN_CallTrtTrif(sfd, SFD_TRACK_VIDEO_OUT, SFD_TRACK_GET_READ,
                               frame, 0);
    // count repeated requests for the same unreleased frame only once
    if (*frame != 0 && sfd->counts.frames_got == sfd->counts.frames_released) {
        if (sfd->counts.frames_got == 0) {
            sfd->timers.start = sfd_get_time();
        }
        sfd->counts.frames_got++;
    }
    if (sfd_frame_hook != 0) {
        sfd_frame_hook(sfd, *frame);
    }
    return result;
}

#define SFD_ERR_REL_FRM ((int)0xff000137)

int SFD_RelFrm(SfdHandle *sfd, SfdFrameInfo *frame)
{
    int result;
    if (SFLIB_CheckHn(sfd) != 0) {
        return SFLIB_SetErr(0, SFD_ERR_REL_FRM);
    }
    if (sfd->frame_api == SFD_FRAME_API_NONE) {
        sfd->frame_api = SFD_FRAME_API_FRAMES;
    } else if (sfd->frame_api != SFD_FRAME_API_FRAMES) {
        // @hack redundant: the result is already an error
        result = SFLIB_SetErr(sfd, SFD_ERR_FRAME_API);
        if (result != 0) {
            return result;
        }
    }
    if (sfd->counts.frames_released < sfd->counts.frames_got) {
        sfd->counts.frames_released++;
    }
    return SFTRN_CallTrtTrif(sfd, SFD_TRACK_VIDEO_OUT, SFD_TRACK_ADD_READ,
                             frame, 0);
}

// wait for the outputs to become ready. both PLAYING and FINISHED requests
// start playback, passing through STANDBY if the display isn't ready
static int sfd_exec_preparing(SfdHandle *sfd)
{
    int wanted = sfd->wanted_stat;
    int stat = sfd->stat;
    if (sfd_tracks_ready(sfd) == 0) {
        return stat;
    }
    sfd_prepare(sfd);
    switch (wanted) {
    case SFD_STAT_PREPARING:
        stat = SFD_STAT_PREPARING;
        break;
    case SFD_STAT_STANDBY:
        stat = SFD_STAT_STANDBY;
        break;
    case SFD_STAT_PLAYING:
    case SFD_STAT_FINISHED:
        if (sfd_can_play(sfd)) {
            SFTRN_CallTrtTrif(sfd, SFD_TRACK_AUDIO_OUT, SFD_TRACK_START, 0, 0);
            stat = SFD_STAT_PLAYING;
        } else {
            stat = SFD_STAT_STANDBY;
        }
        break;
    }
    return stat;
}

// stay in STANDBY until playback can start. a FINISHED request takes the same
// path as PLAYING
static int sfd_exec_standby(SfdHandle *sfd)
{
    int wanted = sfd->wanted_stat;
    int stat = sfd->stat;
    switch (wanted) {
    case SFD_STAT_PREPARING:
        stat = SFD_STAT_PREPARING;
        break;
    case SFD_STAT_STANDBY:
        stat = SFD_STAT_STANDBY;
        break;
    case SFD_STAT_PLAYING:
    case SFD_STAT_FINISHED:
        if (sfd_can_play(sfd)) {
            SFTRN_CallTrtTrif(sfd, SFD_TRACK_AUDIO_OUT, SFD_TRACK_START, 0, 0);
            stat = SFD_STAT_PLAYING;
        }
        break;
    }
    return stat;
}

// pause when the streams run dry or resume when data returns. return 0 or the
// audio output error
static int sfd_exec_pause(SfdHandle *sfd)
{
    int lock;
    int result;
    SFLIB_LockCs(&lock);
    result = 0;
    if (sfd->counts.auto_paused == 0) {
        if (sfd_should_pause(sfd)) {
            sfd->counts.auto_paused = 1;
            sfd->counts.auto_pauses++;
            result = sfd_pause_count(sfd, SFD_PAUSE_ON);
        }
    } else {
        if (sfd_should_resume(sfd)) {
            sfd->counts.auto_paused = 0;
            result = sfd_pause_count(sfd, SFD_PAUSE_OFF);
        }
    }
    SFLIB_UnlockCs(&lock);
    return result;
}

static __inline int sfd_stop_tracks(SfdHandle *sfd)
{
    int result;
    if (sfd->stat == SFD_STAT_PLAYING) {
        result =
            SFTRN_CallTrtTrif(sfd, SFD_TRACK_AUDIO_OUT, SFD_TRACK_STOP, 0, 0);
        if (result != 0) {
            return result;
        }
    }
    sfd->stat = SFD_STAT_STOPPED;
    sfd->wanted_stat = SFD_STAT_STOPPED;
    return 0;
}

// stop the tracks when playback ends and request SFD_STAT_FINISHED. return 0 or
// the stop error
static int sfd_exec_playing(SfdHandle *sfd)
{
    int result;
    if (sfd_end_time_passed(sfd) == 0 && sfd_tracks_done(sfd) == 0 &&
        (sfd->stat != SFD_STAT_PLAYING || sfd->paused == 1 ||
         sfd->counts.auto_paused == 1 || sfd_time_check_timeout(sfd) == 0) &&
        sfd_play_limit_reached(sfd) == 0 && sfd->finish_requested == 0) {
        return 0;
    }
    // @bug logic: a timeout has made the state -SFD_STAT_PLAYING, so this
    // doesn't stop the audio output. the state then becomes SFD_STAT_FINISHED,
    // which hides the error
    result = sfd_stop_tracks(sfd);
    if (result != 0) {
        return result;
    }
    sfd->wanted_stat = SFD_STAT_FINISHED;
    sfd_count_rate(sfd);
    return 0;
}

// build a handle in prm->work or return null. a stopped handle can reuse its
// original buffer
SfdHandle *sfd_build(SfdCreateParam *prm, void *work)
{
    SfdHandle *sfd;
    unsigned char *base = prm->work;
    int size = prm->work_size;
    unsigned int words = size / sizeof(int);
    if (base == 0 || size <= 0 || size > SFD_WORK_SIZE * 2) {
        return 0;
    }
    if (sfd_work_size != 0 && sfd_work_size != size) {
        return 0;
    }
    sfd_work_size = size;
    UTY_MemsetDword(base, 0, words);
    sfd = (SfdHandle *)SFD_ALIGNED(base);
    // @hack redundant: UTY_MemsetDword already zeroed these fields
    sfd->wanted_stat = SFD_STAT_FREE;
    sfd->stat = SFD_STAT_FREE;
    prm->buffer = SFD_ALIGNED(prm->buffer);
    sfd->prm = *prm;
    sfd->exec = 1;
    sfd->paused = 0;
    sfd->pauses = 0;
    sfd->frame_api = SFD_FRAME_API_NONE;
    sfd->next_frame_id = 0;
    sfd->finish_requested = 0;
    SFHDS_InitFhd(&sfd->header);
    sfd_movie_info_init(&sfd->movie);
    sfd_counts_init(&sfd->counts);
    sfd_timers_init(&sfd->timers);
    SFLIB_InitErrInf(&sfd->error);
    UTY_MemcpyByte(sfd->conds, SFLIB_libwork.conds, sizeof(sfd->conds));
    UTY_MemcpyByte(sfd->conds_default, SFLIB_libwork.conds,
                   sizeof(sfd->conds_default));
    SFTIM_InitHn(sfd, &sfd->clock);
    if (SFBUF_InitHn(sfd, sfd->streams, prm) != 0) {
        return 0;
    }
    // @bug logic: ignoring the result lets creation succeed even if the supply
    // track has no destination
    SFTRN_InitHn(sfd, sfd->tracks, prm, work);
    sfd_info_slot_init(&sfd->info);
    if (SFTRN_CallTrSetup(sfd, SFD_TRACK_CREATE) != 0) {
        // @bug memory: a track setup failure leaks the rings from SFBUF_InitHn
        // and the resources allocated by earlier tracks
        return 0;
    }
    sfd->wanted_stat = SFD_STAT_STOPPED;
    sfd->stat = SFD_STAT_STOPPED;
    return sfd;
}

#define SFD_ERR_REBUILD ((int)0xff000202)

// rebuild in place, preserving the settings listed under SFD_Stop. return 0 or
// an error
static int sfd_rebuild(SfdHandle *sfd)
{
    SfdCreateParam prm;
    int conds[SFD_CONDITIONS];
    int options[MPV_CONDITIONS];
    SfdStreamSpans spans;
    int refeed;
    // @hack redundant: the initial value is never read
    int written = 0;
    SfdErrorFunc error_func;
    void *error_object;
    SfdTimeFunc user_time;
    SfdSkipHook hook;
    SfdExternalTimeFunc external;
    int external_wrap;
    int external_value;
    int speed;
    SfdHookState hook_state;
    SfdInfo *info;
    int info_size;
    int info_duration;
    int info_duration_unit;
    int info_byte_rate;
    int info_size_offset;
    SfdPtsEntry *pts_entries;
    int pts_size;
    int options_size;
    int result;
    SfdHandle *rebuilt;

    prm = sfd->prm;
    refeed = sfd->conds[SFD_COND_REFEED];
    if (refeed != 0) {
        // @bug uninitialized: sfd_reset marked the handle free, so
        // SFD_GetWritePtr rejects it and leaves spans unset. the rebuilt handle
        // uses spans.unk_10[1] as the number of bytes already supplied
        SFD_GetWritePtr(sfd, &spans);
        written = spans.unk_10[1];
    }
    SFHDS_FinishFhd(&sfd->header);
    sfd_streams_destroy_rings(sfd);
    error_func = sfd->error.func;
    error_object = sfd->error.object;
    user_time = sfd->clock.sources[SFD_CLOCK_USER];
    info = sfd->info.info;
    external = sfd->clock.external;
    external_wrap = sfd->clock.external_wrap;
    external_value = sfd->clock.external_value;
    hook = sfd->clock.skip_hook;
    speed = sfd->clock.speed;
    hook_state = sfd->clock.hook_state;
    if (info != 0) {
        info_byte_rate = info->given_byte_rate;
        info_size = info->given_size;
        info_duration = info->given_duration;
        info_duration_unit = info->given_unit;
        info_size_offset = info->size_offset;
    } else {
        // @hack redundant: unused initializers in reverse order
        info_size_offset = 0;
        info_duration_unit = 0;
        info_duration = 0;
        info_size = 0;
        info_byte_rate = 0;
    }
    pts_size = sfd->streams[SFD_STREAM_VIDEO].data.sj.pts.capacity *
               sizeof(SfdPtsEntry);
    pts_entries = sfd->streams[SFD_STREAM_VIDEO].data.sj.pts.entries;
    // @bug memory: without a video track, both decoder option calls dereference
    // a null work pointer. every MWSFD table includes a video track
    options_size = sfd_get_decoder_options(sfd, options, sizeof(options));
    sfd->stat = SFD_STAT_FREE;
    sfd->wanted_stat = SFD_STAT_FREE;
    result = SFTRN_CallTrSetup(sfd, SFD_TRACK_DESTROY);
    if (result != 0) {
        // @bug memory: failing here or in sfd_build leaves a free handle in the
        // library's table. even SFD_Destroy rejects it, so the slot stays
        // occupied
        return result;
    }
    UTY_MemcpyByte(conds, sfd->conds_default, sizeof(conds));
    rebuilt = sfd_build(&prm, 0);
    if (rebuilt == 0) {
        return SFLIB_SetErr(0, SFD_ERR_REBUILD);
    }
    UTY_MemcpyByte(rebuilt->conds, conds, sizeof(conds));
    UTY_MemcpyByte(rebuilt->conds_default, conds, sizeof(conds));
    sfd_set_decoder_options(rebuilt, options, options_size);
    if (refeed != 0) {
        result = SFD_GetWritePtr(rebuilt, &spans);
        if (result != 0) {
            return result;
        }
        result = SFD_AddWritePtr(rebuilt, written, spans.unk_10[1]);
        if (result != 0) {
            return result;
        }
        SFD_TermSupply(rebuilt);
    }
    if (error_func != 0) {
        SFD_SetErrFn(rebuilt, error_func, error_object);
    }
    if (user_time != 0) {
        SFD_SetUsrTimeFn(rebuilt, user_time);
    }
    if (external != 0) {
        sfd_set_external_time(rebuilt, external, external_wrap, external_value);
    }
    if (hook != 0) {
        SFD_SetUsrIsSkipFn(rebuilt, hook);
    }
    if (speed != SFD_NORMAL_SPEED) {
        SFD_SetSpeed(rebuilt, speed);
    }
    if (hook_state.unk_0 != 0) {
        rebuilt->clock.hook_state = hook_state;
        if (sfd_rebuild_hook != 0) {
            sfd_rebuild_hook(&hook_state);
        }
    }
    if (info != 0) {
        sfd_set_info(rebuilt, info);
        sfd_info_set_byte_rate(rebuilt, info_byte_rate);
        sfd_info_set_size(rebuilt, info_size);
        sfd_info_set_duration(rebuilt, info_duration, info_duration_unit);
        sfd_info_set_size_offset(rebuilt, info_size_offset);
    }
    if (pts_entries != 0) {
        sfd_pts_set_buffer(rebuilt, (unsigned char *)pts_entries, pts_size);
    }
    return 0;
}

#define SFD_ERR_NO_BUFFER ((int)0xff000204)
#define SFD_ERR_WORK_TOO_SMALL ((int)0xff000205)
#define SFD_ERR_NO_FREE_PLACE ((int)0xff000206)

static __inline int sfd_check_param(SfdCreateParam *prm)
{
    if (prm->buffer == 0) {
        return SFLIB_SetErr(0, SFD_ERR_NO_BUFFER);
    }
    // @bug arithmetic: sizeof makes the comparison unsigned. a negative
    // work_size passes here, then sfd_build rejects it without reporting an
    // error
    if (prm->work_size < SFD_WORK_SIZE) {
        return SFLIB_SetErr(0, SFD_ERR_WORK_TOO_SMALL);
    }
    return 0;
}

static __inline int sfd_first_free_place(void)
{
    int i;
    for (i = 0; i < SFD_HANDLES; i++) {
        if (SFLIB_libwork.handles[i] == 0) {
            return i;
        }
    }
    return NO_FREE_PLACE;
}

SfdHandle *SFD_Create(SfdCreateParam *prm, void *work)
{
    int i;
    SfdHandle *sfd;
    if (sfd_check_param(prm) != 0) {
        return 0;
    }
    i = sfd_first_free_place();
    if (i == NO_FREE_PLACE) {
        SFLIB_SetErr(0, SFD_ERR_NO_FREE_PLACE);
        return 0;
    }
    sfd = sfd_build(prm, work);
    SFLIB_libwork.handles[i] = sfd;
    return sfd;
}

// rebuild the handle unless it is already stopped
int sfd_reset(SfdHandle *sfd)
{
    int result;
    if (sfd->stat == SFD_STAT_STOPPED) {
        return 0;
    }
    result = sfd_stop_tracks(sfd);
    if (result != 0) {
        return result;
    }
    sfd->wanted_stat = SFD_STAT_FREE;
    sfd->stat = SFD_STAT_FREE;
    SFLIB_libwork.resetting = 1;
    result = sfd_rebuild(sfd);
    SFLIB_libwork.resetting = 0;
    return result;
}

// run pending work and advance the handle toward wanted_stat
static void sfd_exec(SfdHandle *sfd)
{
    int stat = sfd->stat;
    int wanted;
    __int64 start;
    if (stat != SFD_STAT_STOPPED && stat != SFD_STAT_PREPARING &&
        stat != SFD_STAT_STANDBY && stat != SFD_STAT_PLAYING) {
        return;
    }
    if (sfd->exec == 0) {
        return;
    }
    sfd->exec = 0;
    start = sfd_get_time();
    if (stat == SFD_STAT_PREPARING || stat == SFD_STAT_STANDBY ||
        stat == SFD_STAT_PLAYING) {
        SFTRN_CallTrSetup(sfd, SFD_TRACK_EXEC);
        sfd_info_update(sfd);
    }
    stat = sfd->stat;
    switch (stat) {
    case SFD_STAT_STOPPED:
        wanted = sfd->wanted_stat;
        if (wanted >= SFD_STAT_PREPARING &&
            (wanted <= SFD_STAT_PLAYING || wanted == SFD_STAT_FINISHED)) {
            stat = SFD_STAT_PREPARING;
        }
        break;
    case SFD_STAT_PREPARING:
        stat = sfd_exec_preparing(sfd);
        break;
    case SFD_STAT_STANDBY:
        stat = sfd_exec_standby(sfd);
        break;
    case SFD_STAT_PLAYING:
        if (sfd_exec_playing(sfd) != 0) {
            stat = sfd->stat;
        } else if (sfd_exec_pause(sfd) == 0) {
            stat = sfd->stat;
            if (sfd->wanted_stat == SFD_STAT_FINISHED) {
                stat = SFD_STAT_FINISHED;
            }
        } else {
            stat = sfd->stat;
        }
        break;
    // @hack redundant: both cases leave stat unchanged
    case SFD_STAT_PAUSED:
    case SFD_STAT_FINISHED:
        stat = sfd->stat;
        break;
    }
    sfd->stat = stat;
    sfd_timer_record(&sfd->timers.server, sfd_get_time() - start);
}

#define SFD_ERR_DESTROY ((int)0xff000131)

int SFD_Destroy(SfdHandle *sfd)
{
    int result;
    int i;
    if (SFLIB_CheckHn(sfd) != 0) {
        return SFLIB_SetErr(0, SFD_ERR_DESTROY);
    }
    sfd_reset(sfd);
    SFHDS_FinishFhd(&sfd->header);
    sfd_streams_destroy_rings(sfd);
    sfd->stat = SFD_STAT_FREE;
    sfd->wanted_stat = SFD_STAT_FREE;
    // @bug memory: the first destroy error stops cleanup. later tracks retain
    // their resources
    result = SFTRN_CallTrSetup(sfd, SFD_TRACK_DESTROY);
    for (i = 0; i < SFD_HANDLES; i++) {
        if (SFLIB_libwork.handles[i] == sfd) {
            SFLIB_libwork.handles[i] = 0;
        }
    }
    return result;
}

#define SFD_ERR_STOP ((int)0xff000133)

int SFD_Stop(SfdHandle *sfd)
{
    int result;
    if (SFLIB_CheckHn(sfd) != 0) {
        return SFLIB_SetErr(0, SFD_ERR_STOP);
    }
    result = sfd_reset(sfd);
    sfd->exec = 1;
    return result;
}

#define SFD_ERR_EXEC ((int)0xff000138)

int sfd_exec_handle(SfdHandle *sfd)
{
    if (SFLIB_CheckHn(sfd) != 0) {
        return SFLIB_SetErr(0, SFD_ERR_EXEC);
    }
    sfd_exec(sfd);
    return 0;
}
