// clock sources, vertical blank updates, timecode conversion and frame timing

#include <limits.h>
#include "sofdec/sfd/clock.h"
#include "sofdec/sfd/condition.h"
#include "sofdec/sfd/error.h"
#include "sofdec/sfd/frame.h"
#include "sofdec/sfd/library.h"
#include "sofdec/sfd/sfd.h"
#include "sofdec/uty.h"

#define NTSC_VSYNC_RATE 59940 // vertical blank rate in millihertz
// initial vsync_due_time. a due check with SFD_NO_UNIT or a single-frame step
// starts the counter
#define DUE_TIME_UNSTARTED (-1)

// convert a timecode to ticks and ticks per second. rate is in SFD_FPS_UNIT
typedef void (*SfdTimecodeFunc)(int rate, SfdTimecode *timecode, int *time,
                                int *unit);

void sfd_timecode_time_integral(int rate, SfdTimecode *timecode, int *time,
                                int *unit);
void sfd_timecode_time_23_976(int rate, SfdTimecode *timecode, int *time,
                              int *unit);
void sfd_timecode_time_29_97(int rate, SfdTimecode *timecode, int *time,
                             int *unit);
void sfd_timecode_time_59_94(int rate, SfdTimecode *timecode, int *time,
                             int *unit);
void sfd_timecode_time_23_976_drop(int rate, SfdTimecode *timecode, int *time,
                                   int *unit);
void sfd_timecode_time_29_97_drop(int rate, SfdTimecode *timecode, int *time,
                                  int *unit);
void sfd_timecode_time_59_94_drop(int rate, SfdTimecode *timecode, int *time,
                                  int *unit);

const int sfd_frame_rates[SFD_FRAME_RATE_CODES] = {
#include "sofdec/sfd/time/sfd_frame_rates.inc"
};

// indexed by frame rate code and drop-frame flag
const SfdTimecodeFunc sfd_timecode_converters[SFD_FRAME_RATE_CODES][2] = {
    {0, 0},
    {sfd_timecode_time_23_976, sfd_timecode_time_23_976_drop},
    {sfd_timecode_time_integral, sfd_timecode_time_integral},
    {sfd_timecode_time_integral, sfd_timecode_time_integral},
    {sfd_timecode_time_29_97, sfd_timecode_time_29_97_drop},
    {sfd_timecode_time_integral, sfd_timecode_time_integral},
    {sfd_timecode_time_integral, sfd_timecode_time_integral},
    {sfd_timecode_time_59_94, sfd_timecode_time_59_94_drop},
    {sfd_timecode_time_integral, sfd_timecode_time_integral},
};

// last inputs and results of sfd_time_first_picture and sfd_time_audio_start.
// this build never reads them
int sfd_last_first_time_given;
__int64 sfd_last_pts;
int sfd_last_first_time;
int sfd_last_pts_time;

void SFTIM_Init(SfdVsyncClock *clock, int rate)
{
    clock->count = 0;
    clock->unk_4 = 0;
    clock->rate = rate;
}

// move one eighth of the way toward a shorter interval on each update
#define INTERVAL_EASING 8

void SFTIM_UpdateItime(SfdClock *clock, int time)
{
    int gap;
    int step;
    if (clock->interval_last == SFD_NO_TIME_YET) {
        clock->interval_last = time;
        return;
    }
    gap = time - clock->interval_last;
    if (gap == 0) {
        return;
    }
    clock->interval_last = time;
    clock->interval_most =
        clock->interval_most > gap ? clock->interval_most : gap;
    clock->interval_least =
        clock->interval_least < gap ? clock->interval_least : gap;
    if (clock->interval != INT_MAX && clock->interval > gap) {
        step = (clock->interval - gap) / INTERVAL_EASING;
        if (step != 0) {
            clock->interval -= step;
            return;
        }
    }
    clock->interval = gap;
}

int SFTIM_GetNextItime(SfdClock *clock, int time)
{
    int next = clock->interval_last + clock->interval;
    int latest = clock->interval_last + clock->interval_most;
    if (time < next) {
        return next;
    }
    if (time < latest) {
        return latest;
    }
    return INT_MAX;
}

// with audio enabled, report a stall when the whole seconds since the last
// clock change exceed SFD_COND_TIMEOUT. a zero timeout disables this check
static int sfd_time_stalled(SfdHandle *sfd)
{
    int limit;
    int stalled;
    int unit;
    if (SFSET_GetCond(sfd, SFD_COND_AUDIO) == 0) {
        return 0;
    }
    limit = SFSET_GetCond(sfd, SFD_COND_TIMEOUT);
    if (limit == 0) {
        return 0;
    }
    if (SFSET_GetCond(sfd, SFD_COND_VSYNC_CLOCK) == 1) {
        stalled = sfd->clock.vsync_time - sfd->clock.time_base;
        unit = SFLIB_libwork.clock.rate;
    } else {
        stalled = sfd->clock.external_time - sfd->clock.time_base;
        unit = sfd->clock.external_unit;
    }
    return stalled / unit > limit;
}

int sfd_time_audio_start(SfdClock *clock, int unit)
{
    int time;
    if (clock->first_audio_pts < 0) {
        return SFD_TIME_UNSEEN;
    }
    time = (int)(unit * clock->first_audio_pts / SFD_PTS_RATE);
    sfd_last_pts = clock->first_audio_pts;
    sfd_last_pts_time = time;
    return time;
}

int sfd_time_first_picture(SfdClock *clock, int unit, int *set)
{
    int time;
    int from;
    int result;
    *set = clock->times[SFD_TIME_FIRST].valid;
    if (*set) {
        time = clock->times[SFD_TIME_FIRST].time;
        from = clock->times[SFD_TIME_FIRST].unit;
    } else if (clock->times[SFD_TIME_SKIPPED].time >= 0) {
        time = clock->times[SFD_TIME_SKIPPED].time;
        from = clock->times[SFD_TIME_SKIPPED].unit;
    } else {
        return SFD_TIME_UNSEEN;
    }
    result = UTY_MulAbDivC(time, unit, from);
    sfd_last_first_time = time;
    sfd_last_first_time_given = result;
    return result;
}

void SFTIM_SetStartTime(SfdClock *clock, int offset, int unit)
{
    clock->av_offset = offset;
    clock->av_unit = unit;
}

int sfd_time_now(SfdHandle *sfd, int *time, int *unit)
{
    *time = sfd->clock.time;
    *unit = sfd->clock.time_unit;
    return 0;
}

__inline int SFTIM_ChkRegularTime(SfdHandle *sfd, int *time, int *unit)
{
    if (sfd->stat == SFD_STAT_PLAYING || sfd->stat == -SFD_STAT_PLAYING ||
        sfd->stat == SFD_STAT_FINISHED || sfd->stat == -SFD_STAT_FINISHED) {
        return 1;
    }
    *time = SFD_TIME_NOT_PLAYING;
    *unit = SFD_NO_UNIT;
    return 0;
}

#define SFD_ERR_SET_USR_IS_SKIP_FN ((int)0xff000124)

int SFD_SetUsrIsSkipFn(SfdHandle *sfd, SfdSkipHook hook)
{
    if (SFLIB_CheckHn(sfd) != 0) {
        return SFLIB_SetErr(0, SFD_ERR_SET_USR_IS_SKIP_FN);
    }
    sfd->clock.skip_hook = hook;
    return 0;
}

int sfd_time_not_after(int time, int unit, int other, int other_unit)
{
    return UTY_CmpTime(time, unit, other, other_unit);
}

#define SFD_ERR_SET_EXTERNAL_TIME ((int)0xff000129)

int sfd_set_external_time(SfdHandle *sfd, SfdExternalTimeFunc func, int wrap,
                          int value)
{
    if (SFLIB_CheckHn(sfd) != 0) {
        return SFLIB_SetErr(0, SFD_ERR_SET_EXTERNAL_TIME);
    }
    if (func != 0) {
        sfd->clock.external = func;
        sfd->clock.external_wrap = wrap;
        sfd->clock.external_value = value;
        SFSET_SetCond(sfd, SFD_COND_CLOCK, SFD_CLOCK_EXTERNAL);
        // @bug logic: only SFTIM_VbIn updates the clock from its source, and
        // this clears the flag it checks. the clock stops. the game never
        // registers an external clock
        SFSET_SetCond(sfd, SFD_COND_VSYNC_CLOCK, 0);
    } else {
        // @hack spelling: reset the fields and conditions in reverse order
        SFSET_SetCond(sfd, SFD_COND_VSYNC_CLOCK, 1);
        SFSET_SetCond(sfd, SFD_COND_CLOCK, SFD_CLOCK_VSYNC);
        sfd->clock.external_value = value;
        sfd->clock.external_wrap = wrap;
        sfd->clock.external = 0;
    }
    return 0;
}

void SFTIM_SetTimeFn(SfdHandle *sfd, SfdTimeFunc func, int index)
{
    sfd->clock.sources[index] = func;
}

#define SFD_ERR_RATE_CODE ((int)0xff000221)

void SFTIM_Tc2Time(SfdTimecode *timecode, int *time, int *unit)
{
    int rate = sfd_frame_rates[timecode->rate];
    SfdTimecodeFunc convert =
        sfd_timecode_converters[timecode->rate][timecode->drop];
    if (convert == 0) {
        SFLIB_SetErr(0, SFD_ERR_RATE_CODE);
        *time = 0;
        *unit = SFD_NO_UNIT;
        return;
    }
    convert(rate, timecode, time, unit);
}

// each frame lasts SFD_FPS_UNIT ticks. the converters count half-frame fields
#define FIELD_TICKS (SFD_FPS_UNIT / 2)

void sfd_timecode_time_integral(int rate, SfdTimecode *timecode, int *time,
                                int *unit)
{
    *time =
        ((timecode->hours * 60 + timecode->minutes) * 60 + timecode->seconds) *
            rate +
        ((timecode->temporal_reference + timecode->frames) * 2 +
         timecode->field) *
            FIELD_TICKS;
    *unit = rate;
}

// non-drop timecodes at 23.976, 29.97 and 59.94 fps count 24, 30 and 60 frames
// per second respectively, so they run slightly slow

void sfd_timecode_time_23_976(int rate, SfdTimecode *timecode, int *time,
                              int *unit)
{
    *time = ((((timecode->hours * 60 + timecode->minutes) * 60 +
               timecode->seconds) *
                  24 +
              timecode->temporal_reference + timecode->frames) *
                 2 +
             timecode->field) *
            FIELD_TICKS;
    *unit = rate;
}

void sfd_timecode_time_29_97(int rate, SfdTimecode *timecode, int *time,
                             int *unit)
{
    *time = ((((timecode->hours * 60 + timecode->minutes) * 60 +
               timecode->seconds) *
                  30 +
              timecode->temporal_reference + timecode->frames) *
                 2 +
             timecode->field) *
            FIELD_TICKS;
    *unit = rate;
}

void sfd_timecode_time_59_94(int rate, SfdTimecode *timecode, int *time,
                             int *unit)
{
    *time = ((((timecode->hours * 60 + timecode->minutes) * 60 +
               timecode->seconds) *
                  60 +
              timecode->temporal_reference + timecode->frames) *
                 2 +
             timecode->field) *
            FIELD_TICKS;
    *unit = rate;
}

// frame counts for a minute that drops frame numbers and for a full hour. fps
// is the nominal frame rate in the timecode
#define DROP_MINUTE(fps) ((fps) * 60 - SFD_DROPPED_FRAMES)
#define DROP_HOUR(fps)                                                         \
    (DROP_MINUTE(fps) * 60 + 60 / SFD_KEPT_MINUTES * SFD_DROPPED_FRAMES)

void sfd_timecode_time_23_976_drop(int rate, SfdTimecode *timecode, int *time,
                                   int *unit)
{
    *time = ((timecode->hours * DROP_HOUR(24) +
              timecode->minutes * DROP_MINUTE(24) +
              timecode->minutes / SFD_KEPT_MINUTES * SFD_DROPPED_FRAMES +
              timecode->seconds * 24 + timecode->temporal_reference +
              timecode->frames) *
                 2 +
             timecode->field) *
            FIELD_TICKS;
    *unit = rate;
}

void sfd_timecode_time_29_97_drop(int rate, SfdTimecode *timecode, int *time,
                                  int *unit)
{
    *time = ((timecode->hours * DROP_HOUR(30) +
              timecode->minutes * DROP_MINUTE(30) +
              timecode->minutes / SFD_KEPT_MINUTES * SFD_DROPPED_FRAMES +
              timecode->seconds * 30 + timecode->temporal_reference +
              timecode->frames) *
                 2 +
             timecode->field) *
            FIELD_TICKS;
    *unit = rate;
}

void sfd_timecode_time_59_94_drop(int rate, SfdTimecode *timecode, int *time,
                                  int *unit)
{
    // @bug arithmetic: at 59.94 fps sfd_pts_to_timecode skips four frame
    // numbers per drop minute. this converter subtracts only two, putting the
    // result two frames late for each such minute
    *time = ((timecode->hours * DROP_HOUR(60) +
              timecode->minutes * DROP_MINUTE(60) +
              timecode->minutes / SFD_KEPT_MINUTES * SFD_DROPPED_FRAMES +
              timecode->seconds * 60 + timecode->temporal_reference +
              timecode->frames) *
                 2 +
             timecode->field) *
            FIELD_TICKS;
    *unit = rate;
}

static void sfd_time_add_length(SfdHandle *sfd, int length, int unit)
{
    int lock;
    int ticks = UTY_MulAbDivC(SFLIB_libwork.clock.rate, length, unit);
    SFLIB_LockCs(&lock);
    sfd->clock.vsync_time += ticks;
    sfd->clock.vsync_due_time += ticks;
    SFLIB_UnlockCs(&lock);
}

// default time unit until the sequence header supplies a frame rate
#define UNKNOWN_RATE_UNIT 29970

__inline void SFTIM_GetTimeOneFrmVideo(SfdHandle *sfd, int *length, int *unit)
{
    int code = sfd->movie.picture_rate;
    if (code == 0) {
        *length = 0;
        *unit = UNKNOWN_RATE_UNIT;
        return;
    }
    *length = SFD_FPS_UNIT;
    *unit = sfd_frame_rates[code];
}

#define SFD_ERR_GET_FPS ((int)0xff00011b)
#define UNKNOWN_FPS (-1) // initial *fps, before the sequence header

int SFD_GetFps(SfdHandle *sfd, int *fps)
{
    *fps = UNKNOWN_FPS;
    if (SFLIB_CheckHn(sfd) != 0) {
        return SFLIB_SetErr(0, SFD_ERR_GET_FPS);
    }
    if (sfd->movie.picture_rate != 0) {
        *fps = sfd_frame_rates[sfd->movie.picture_rate];
    }
    return 0;
}

// the first vsync check starts the counter at zero and marks the picture due
static void sfd_time_due_by_vsync(SfdHandle *sfd, int time, int unit, int *due)
{
    int now;
    int rate;
    if (sfd->clock.vsync_due_time < 0) {
        sfd->clock.vsync_due_time = 0;
        *due = 1;
        return;
    }
    now = sfd->clock.vsync_due_time;
    rate = SFLIB_libwork.clock.rate;
    // @hack redundant: UTY_CmpTime already returns 0 or 1
    *due = UTY_CmpTime(time, unit, now, rate) != 0;
}

// MPEG codes 1 and 2 cover 23.976 and 24 fps
#define FILM_RATE_CODE 2

// within SFD_COND_DRAW_MARGIN, reuse the last decision until the late picture
// count exceeds hold. at normal speed on NTSC, film rates allow one late
// picture. all other rates use a threshold of zero
static void sfd_time_due_by_clock(SfdHandle *sfd, int *due, float picture_time,
                                  float now)
{
    float margin = (float)sfd->conds[SFD_COND_DRAW_MARGIN];
    int hold;
    if (now + margin < picture_time) {
        *due = 0;
        return;
    }
    if (now - margin >= picture_time) {
        *due = 1;
        if (sfd->clock.sync_time == picture_time) {
            return;
        }
        if (sfd->clock.sync_last == picture_time) {
            return;
        }
        sfd->clock.sync_last = picture_time;
        sfd->clock.sync_count++;
        return;
    }
    hold = SFLIB_libwork.clock.rate == NTSC_VSYNC_RATE &&
           sfd->movie.picture_rate <= FILM_RATE_CODE &&
           sfd->clock.speed == SFD_NORMAL_SPEED;
    if (sfd->clock.sync_count <= hold) {
        *due = sfd->clock.sync_due;
    } else if (now < picture_time) {
        *due = 0;
    } else {
        *due = 1;
    }
    sfd->clock.sync_count = 0;
    sfd->clock.sync_due = *due;
    sfd->clock.sync_time = picture_time;
}

#define END_BLANKS 2 // from the last frame to the video's end

int SFTIM_IsVideoTerm(SfdHandle *sfd)
{
    int time = sfd->clock.frame_time;
    int unit = sfd->clock.frame_unit;
    int now;
    int now_unit;
    if (sfd->counts.decoded == 0) {
        return 1;
    }
    if (time == SFD_NO_TIME_YET) {
        return 0;
    }
    now = sfd->clock.time;
    now_unit = sfd->clock.time_unit;
    if (UTY_CmpTime(time + unit * (END_BLANKS * SFD_NORMAL_SPEED) /
                               NTSC_VSYNC_RATE,
                    unit, now, now_unit) != 0) {
        return 1;
    }
    return 0;
}

void SFTIM_SetSpeed(SfdHandle *sfd, int speed)
{
    sfd->clock.speed = speed;
}

int SFTIM_GetSpeed(SfdHandle *sfd)
{
    return sfd->clock.speed;
}

static __inline void SFTIM_InitTcode(SfdTimecode *timecode)
{
    timecode->rate = 0;
    timecode->drop = 0;
    timecode->hours = 0;
    timecode->minutes = 0;
    timecode->seconds = 0;
    timecode->frames = 0;
    timecode->temporal_reference = 0;
    timecode->shown = 0;
    timecode->field = 0;
}

__inline void SFTIM_InitTtu(SfdTime *entry, int time)
{
    entry->valid = 0;
    SFTIM_InitTcode(&entry->timecode);
    entry->time = time;
    entry->unit = SFD_NO_UNIT;
}

#define SFD_ERR_TIMEOUT ((int)0xff000222)

int sfd_time_check_timeout(SfdHandle *sfd)
{
    if (sfd_time_stalled(sfd) != 0) {
        SFLIB_SetErr(sfd, SFD_ERR_TIMEOUT);
        return 1;
    }
    return 0;
}

int sfd_time_none(SfdHandle *sfd, int *time, int *unit)
{
    if (!SFTIM_ChkRegularTime(sfd, time, unit)) {
        return 0;
    }
    *time = SFD_TIME_NO_CLOCK;
    *unit = SFD_NO_UNIT;
    return 0;
}

int sfd_time_vsync(SfdHandle *sfd, int *time, int *unit)
{
    if (!SFTIM_ChkRegularTime(sfd, time, unit)) {
        return 0;
    }
    *time = sfd->clock.vsync_time;
    *unit = SFLIB_libwork.clock.rate;
    return 0;
}

int sfd_time_user_frame(SfdHandle *sfd, int *time, int *unit)
{
    // @bug uninitialized: during playback this leaves *time and *unit unset.
    // sfd_time_update reads both. the game never selects this source
    SFTIM_ChkRegularTime(sfd, time, unit);
    return 0;
}

// advance external_time by the elapsed ticks on the game's clock during
// unpaused playback
int sfd_time_external(SfdHandle *sfd, int *time, int *unit)
{
    int count;
    int count_unit;
    int elapsed;
    int result;
    if (!SFTIM_ChkRegularTime(sfd, time, unit)) {
        return 0;
    }
    if (sfd->clock.external == 0) {
        *time = SFD_TIME_NO_CLOCK;
        *unit = SFD_NO_UNIT;
        return 0;
    }
    result =
        sfd->clock.external(sfd->clock.external_value, &count, &count_unit);
    if (sfd->stat == SFD_STAT_PLAYING && sfd->paused == 0 &&
        sfd->counts.auto_paused == 0 &&
        sfd->clock.external_last != SFD_NO_TIME_YET) {
        elapsed = count - sfd->clock.external_last;
        if (elapsed < 0) {
            elapsed += sfd->clock.external_wrap + 1;
        }
        sfd->clock.external_time += elapsed;
    }
    sfd->clock.external_last = count;
    sfd->clock.external_unit = count_unit;
    *time = sfd->clock.external_time;
    *unit = sfd->clock.external_unit;
    return result;
}

#define SFD_ERR_SET_USR_TIME_FN ((int)0xff000123)

int SFD_SetUsrTimeFn(SfdHandle *sfd, SfdTimeFunc func)
{
    if (SFLIB_CheckHn(sfd) != 0) {
        return SFLIB_SetErr(0, SFD_ERR_SET_USR_TIME_FN);
    }
    sfd->clock.sources[SFD_CLOCK_USER] = func;
    if (func != 0) {
        SFSET_SetCond(sfd, SFD_COND_CLOCK, SFD_CLOCK_USER);
    }
    return 0;
}

void SFTIM_Pause(SfdHandle *sfd, int kind)
{
    int length;
    int unit;
    int external_length;
    int lock;
    switch (kind) {
    case SFD_PAUSE_STEP:
        SFTIM_GetTimeOneFrmVideo(sfd, &length, &unit);
        sfd_time_add_length(sfd, length, unit);
        external_length = UTY_MulAbDivC(sfd->clock.external_unit, length, unit);
        SFLIB_LockCs(&lock);
        sfd->clock.external_time += external_length;
        SFLIB_UnlockCs(&lock);
        break;
    }
}

// ticks per second for SFTIM_IsExecTime and SFD_COND_DRAW_MARGIN
#define JUDGE_UNIT 10000.0F

// test whether the picture will be due after delay thousandths of a vertical
// blank. a clock with SFD_NO_UNIT bypasses the delay
void SFTIM_IsExecTime(SfdHandle *sfd, int time, int unit, int *due, int delay)
{
    int now = sfd->clock.time;
    int now_unit = sfd->clock.time_unit;
    float picture_time;
    float due_by;
    if (now_unit == SFD_NO_UNIT) {
        if (now == SFD_TIME_NO_CLOCK) {
            *due = 1;
            return;
        }
        sfd_time_due_by_vsync(sfd, time, unit, due);
        return;
    }
    picture_time = time * JUDGE_UNIT / unit;
    due_by = (now + now_unit * delay / SFLIB_libwork.clock.rate) * JUDGE_UNIT /
             now_unit;
    if (sfd->conds[SFD_COND_CLOCK] != SFD_CLOCK_VSYNC) {
        sfd_time_due_by_clock(sfd, due, picture_time, due_by);
        return;
    }
    if (picture_time <= due_by) {
        *due = 1;
    } else {
        *due = 0;
    }
}

// start above both hold thresholds so the first timing decision uses the clock
#define SYNC_COUNT_UNSET 100
#define NOT_JUDGED (-1.0F) // for SfdClock.sync_last and sync_time

void SFTIM_InitHn(SfdHandle *sfd, SfdClock *clock)
{
    int i;
    sfd->clock.sources[SFD_CLOCK_NONE] = sfd_time_none;
    sfd->clock.sources[SFD_CLOCK_VSYNC] = sfd_time_vsync;
    sfd->clock.sources[SFD_CLOCK_AUDIO] = 0;
    sfd->clock.sources[SFD_CLOCK_USER_FRAME] = sfd_time_user_frame;
    sfd->clock.sources[SFD_CLOCK_USER] = 0;
    sfd->clock.sources[SFD_CLOCK_EXTERNAL] = sfd_time_external;
    clock->skip_hook = 0;
    SFTIM_InitTcode(&clock->timecode);
    SFTIM_InitTtu(&clock->times[SFD_TIME_CURRENT], 0);
    SFTIM_InitTtu(&clock->times[SFD_TIME_START], SFD_TIME_NEVER);
    SFTIM_InitTtu(&clock->times[SFD_TIME_LATEST], SFD_TIME_UNSEEN);
    SFTIM_InitTtu(&clock->times[SFD_TIME_END], SFD_TIME_UNSEEN);
    SFTIM_InitTtu(&clock->times[SFD_TIME_SKIPPED], SFD_TIME_UNSEEN);
    SFTIM_InitTtu(&clock->times[SFD_TIME_FIRST], SFD_TIME_NEVER);
    clock->av_offset = 0;
    clock->av_unit = 0;
    clock->first_pts = -1;
    clock->first_audio_pts = SFD_TIME_UNSEEN;
    clock->unk_160 = 0;
    clock->concat_time = 0;
    clock->concat_count = 0;
    for (i = 0; i < SFD_CONCAT_HISTORY; i++) {
        clock->concat_history[i] = 0;
    }
    clock->samples_rate = 1;
    clock->samples_joined = 0;
    clock->samples_put = 0;
    clock->samples_taken = 0;
    for (i = 0; i < SFD_CONCAT_SAMPLES; i++) {
        clock->samples[i] = 0;
    }
    clock->frame_time = SFD_NO_TIME_YET;
    clock->frame_unit = SFD_NO_UNIT;
    clock->latest_time = SFD_NO_TIME_YET;
    clock->latest_unit = SFD_NO_UNIT;
    clock->time = SFD_TIME_NOT_PLAYING;
    clock->time_unit = SFD_NO_UNIT;
    clock->interval_last = SFD_NO_TIME_YET;
    clock->interval = INT_MAX;
    clock->interval_most = 0;
    clock->interval_least = INT_MAX;
    clock->unk_2a4 = 0;
    clock->vsync_time = 0;
    clock->speed = SFD_NORMAL_SPEED;
    clock->display_count = 0;
    clock->display_time = 0;
    clock->display_unit = SFD_NO_UNIT;
    clock->sync_count = SYNC_COUNT_UNSET;
    clock->sync_last = NOT_JUDGED;
    clock->sync_due = 0;
    clock->sync_time = NOT_JUDGED;
    clock->vsync_due_time = DUE_TIME_UNSTARTED;
    clock->time_base = clock->vsync_time;
    clock->external = 0;
    clock->external_last = SFD_NO_TIME_YET;
    clock->external_time = 0;
    clock->external_unit = SFD_NO_UNIT;
    clock->external_wrap = -1;
    clock->external_value = 0;
    clock->hook_state.unk_0 = 0;
    clock->hook_state.unk_4 = 0;
    clock->hook_state.unk_8 = 0;
}

int SFTIM_GetTimeSub(SfdHandle *sfd, int *time, int *unit)
{
    *time = sfd->clock.time;
    *unit = sfd->clock.time_unit;
    if (*unit == SFD_NO_UNIT) {
        return 0;
    }
    if (*unit == sfd->clock.av_unit) {
        *time += sfd->clock.av_offset;
        return 0;
    }
    if (sfd->clock.times[SFD_TIME_FIRST].valid != 0) {
        *time += UTY_MulAbDivC(sfd->clock.times[SFD_TIME_FIRST].time, *unit,
                               sfd->clock.times[SFD_TIME_FIRST].unit);
    }
    return 0;
}

// read the selected clock source and schedule a server pass
static void sfd_time_update(SfdHandle *sfd)
{
    int time;
    int unit;
    int lock;
    SfdTimeFunc source;
    SFLIB_LockCs(&lock);
    source = sfd->clock.sources[SFSET_GetCond(sfd, SFD_COND_CLOCK)];
    if (source == 0) {
        source = sfd_time_none;
    }
    source(sfd, &time, &unit);
    SFLIB_UnlockCs(&lock);
    if (sfd->clock.time != time || sfd->clock.time_unit != unit) {
        if (SFSET_GetCond(sfd, SFD_COND_VSYNC_CLOCK) == 1) {
            sfd->clock.time_base = sfd->clock.vsync_time;
        } else {
            sfd->clock.time_base = sfd->clock.external_time;
        }
        sfd->clock.time = time;
        sfd->clock.time_unit = unit;
    }
    sfd->exec = 1;
}

__inline int sfd_time_check_due(SfdHandle *sfd, int time, int unit)
{
    int due;
    if (sfd->conds[SFD_COND_DISPLAY_ALWAYS] != 0) {
        return 1;
    }
    SFTIM_IsExecTime(sfd, time, unit, &due, sfd->conds[SFD_COND_DISPLAY_DELAY]);
    return due;
}

#define SFD_ERR_GET_TIME ((int)0xff000121)

int SFD_GetTime(SfdHandle *sfd, int *time, int *unit)
{
    if (SFLIB_CheckHn(sfd) != 0) {
        return SFLIB_SetErr(0, SFD_ERR_GET_TIME);
    }
    return SFTIM_GetTimeSub(sfd, time, unit);
}

int sfd_frame_check_due(SfdHandle *sfd, SfdFrameInfo *frame)
{
    if (frame == 0) {
        return 0;
    }
    return sfd_time_check_due(sfd, frame->shown_time, frame->time_unit);
}

void SFTIM_VbIn(void)
{
    int i;
    SFLIB_libwork.clock.count++;
    for (i = 0; i < SFD_HANDLES; i++) {
        SfdHandle *sfd = SFLIB_libwork.handles[i];
        if (SFLIB_CheckHn(sfd) != -1) {
            if (sfd->stat == SFD_STAT_PLAYING && sfd->paused == 0 &&
                sfd->counts.auto_paused == 0) {
                sfd->clock.vsync_time += sfd->clock.speed;
            }
            if (sfd->clock.vsync_due_time != DUE_TIME_UNSTARTED &&
                sfd->wanted_stat == SFD_STAT_PLAYING) {
                sfd->clock.vsync_due_time += sfd->clock.speed;
            }
            if (SFSET_GetCond(sfd, SFD_COND_VSYNC_CLOCK) == 1) {
                sfd_time_update(sfd);
            }
        }
    }
}
