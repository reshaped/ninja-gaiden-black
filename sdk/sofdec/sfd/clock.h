// each SFD timestamp pairs a tick count with a frequency in ticks per second.
// the video track uses the selected clock source for presentation timing
#ifndef SOFDEC_SFD_CLOCK_H
#define SOFDEC_SFD_CLOCK_H

#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif

struct SfdFrameInfo;
struct SfdHandle;
struct SfdVsyncClock;

// the clock sources. SFD_COND_CLOCK selects one
#define SFD_CLOCK_NONE 0 // no time: once the handle plays, all is due
#define SFD_CLOCK_VSYNC 1 // the vertical blanks, at the handle's speed
#define SFD_CLOCK_AUDIO 2 // the audio track's player
// not to be picked, since its source sets no time while the handle plays
#define SFD_CLOCK_USER_FRAME 3
#define SFD_CLOCK_USER 4 // the game's, from SFD_SetUsrTimeFn
#define SFD_CLOCK_EXTERNAL 5 // the game's, from sfd_set_external_time
#define SFD_CLOCK_SOURCES 6

#define SFD_PTS_RATE 90000 // the unit of MPEG's time stamps
#define SFD_MILLISECOND_UNIT 1000
#define SFD_MICROSECOND_UNIT 1000000
#define SFD_NO_UNIT 1 // the time beside it is a code, or not set yet

// the times a source gives in SFD_NO_UNIT
#define SFD_TIME_NOT_PLAYING (-1) // before the handle plays
#define SFD_TIME_NO_CLOCK (-2) // every picture is due

// times not known yet
#define SFD_NO_TIME_YET (-5)
#define SFD_TIME_UNSEEN (-1) // below every time
#define SFD_TIME_NEVER INT_MAX // above every time

#define SFD_FPS_UNIT 1000 // a frame rate is frames a second times this
#define SFD_NORMAL_SPEED 1000 // a speed is in thousandths of normal
#define SFD_FRAME_RATE_CODES 9 // MPEG's codes, 1 to 8, and 0 for none

// drop-frame timecodes skip SFD_DROPPED_FRAMES numbers at the start of each
// minute unless the minute number is a multiple of SFD_KEPT_MINUTES
#define SFD_DROPPED_FRAMES 2
#define SFD_KEPT_MINUTES 10

// set *time and *unit on ADXM's vsync thread with the SFD lock held. the caller
// ignores the return value. with SFD_NO_UNIT, SfdClock.vsync_due_time controls
// display unless *time is SFD_TIME_NO_CLOCK, which makes every picture due
typedef int (*SfdTimeFunc)(struct SfdHandle *sfd, int *time, int *unit);
// game clock callback. set *count to the tick count and *unit to ticks per
// second. value comes from sfd_set_external_time
typedef int (*SfdExternalTimeFunc)(int value, int *count, int *unit);
// returns nonzero to skip a picture as late. coding_type is its SFD_PICTURE_
// type. time runs from the first picture decoded, on through joined movies
typedef int (*SfdSkipHook)(struct SfdHandle *sfd, int coding_type, int time,
                           int unit);

typedef struct SfdClockTime {
    __int64 time;
    __int64 unit;
} SfdClockTime;

// an MPEG timecode, and how far after it a picture shows
typedef struct SfdTimecode {
    int rate; // the frame rate code
    int drop; // 1 where frame numbers are skipped
    int hours;
    int minutes;
    int seconds;
    int frames;
    int temporal_reference; // the picture's, in frames after the timecode
    short shown; // the fields the picture shows past its own two
    short field; // field offset after temporal_reference frames (two per frame)
} SfdTimecode;

// a timecode, and the time it stands for
typedef struct SfdTime {
    int valid;
    SfdTimecode timecode;
    int time;
    int unit;
} SfdTime;

// SFD_TIME_START holds the first timecode. all other SfdClock.times entries are
// relative to it. SFD_TIME_START and SFD_TIME_LATEST reset for each joined
// movie
#define SFD_TIME_START 0 // the first timecode's
#define SFD_TIME_LATEST 1 // the greatest of the pictures read
#define SFD_TIME_END 2 // SFD_TIME_LATEST at the stream's end code
#define SFD_TIME_CURRENT 3 // the last picture header's
// the last picture skipped before one was decoded
#define SFD_TIME_SKIPPED 4
// the first picture decoded, or its group's start where B pictures may show
// before it
#define SFD_TIME_FIRST 5
#define SFD_TIMES 6

// extra fields displayed beyond the usual two, and the total extra fields
// displayed before this picture
typedef struct SfdReferenceFields {
    short shown;
    short before;
} SfdReferenceFields;

#define SFD_REFERENCE_FIELDS 64 // the pictures SfdClock.references holds

// the state of sfd_mps_audio_hook and sfd_rebuild_hook. nothing in this build
// sets either hook, so the state stays 0
typedef struct SfdHookState {
    int unk_0; // sfd_rebuild keeps the state where this isn't 0
    // nothing reads these two
    int unk_4;
    int unk_8;
} SfdHookState;

#define SFD_MOVAVE_HISTORY 60 // the most drifts the audio clock averages
#define SFD_MOVAVE_DEFAULT 10

// the audio clock. it runs the movie's time on the system's clock, and corrects
// it as it drifts from the audio's
typedef struct SfdAudioClock {
    int on; // 0 gives the audio's time unchanged
    int pastat; // 1 while paused
    // 1 once the audio moves after a start or a pause, or has ended
    int adjmode;
    int audio_decoding; // 1 until the player has decoded to the end
    int movave_count; // the drifts averaged, 1 to SFD_MOVAVE_HISTORY
    int movave_index;
    int movave_history[SFD_MOVAVE_HISTORY];
    // the times at the last sync: the audio's, the system's and the movie's
    SfdClockTime master_time;
    SfdClockTime help_time;
    SfdClockTime out_time;
    // average drift threshold. a limit below one audio tick can cause division
    // by 0 in sfd_audio_clock_sync
    SfdClockTime average_limit;
    // a drift past this puts the movie's time at the audio's
    SfdClockTime excess_limit;
    // how far movie time starts ahead of audio time, both at first and after
    // each pause
    SfdClockTime first_offset;
    SfdClockTime next_offset;
    // the movie's time was base_time when the system's was base_system
    __int64 base_system; // or -1 before the audio starts
    __int64 base_time;
    __int64 mt_max; // the latest audio time seen
    // counts and extremes for the clock's log, which nothing turns on
    int adj_limit;
    int adj_front;
    int adj_rear;
    int resethist;
    int excesserr;
    int movave_1st;
    int movave_2nd;
    int diff_l_max;
    int diff_l_min;
    int diff_a_max;
    int diff_a_min;
    int pad_1bc;
} SfdAudioClock;

#define SFD_CONCAT_HISTORY 32 // the totals SfdClock.concat_history holds
#define SFD_CONCAT_SAMPLES 32 // the counts SfdClock.samples holds

typedef struct SfdClock {
    SfdTimeFunc sources[SFD_CLOCK_SOURCES]; // by SFD_CLOCK_, each or null
    SfdSkipHook skip_hook; // or null for SFD's own test
    SfdTimecode timecode; // the last read
    SfdTime times[SFD_TIMES]; // by SFD_TIME_ index
    // the movie's start, which SFTIM_GetTimeSub adds to a time in av_unit
    int av_offset;
    int av_unit;
    int pad_14c;
    // the time stamp the video starts at, or -1 before one is read
    __int64 first_pts;
    // earliest audio timestamp minus audio_time from the information block, or
    // SFD_TIME_UNSEEN without a block
    __int64 first_audio_pts;
    int unk_160; // set to 0. nothing reads it
    // a concatenated run: the length of the movies joined, in SFD_TIME_START's
    // unit, and their count
    int concat_time;
    int concat_count;
    int concat_history[SFD_CONCAT_HISTORY]; // nothing reads it
    // ring of per-movie sample counts. the audio track writes each count and
    // the video track consumes it
    int samples_rate; // samples a second, as last put
    int samples_joined; // total samples in entries consumed by the video track
    int samples_put; // sample count entries written
    int samples_taken; // sample count entries consumed
    int samples[SFD_CONCAT_SAMPLES];
    // presentation time of the last frame selected for output, even if it isn't
    // due yet, or SFD_NO_TIME_YET
    int frame_time;
    int frame_unit;
    // the latest shown time of a picture decoded, or SFD_NO_TIME_YET
    int latest_time;
    int latest_unit;
    int time; // the clock's, as last taken from its source
    int time_unit;
    int interval_last; // the last I picture's time, or SFD_NO_TIME_YET
    // the gap expected between I pictures, or INT_MAX before the first gap. it
    // rises to a longer gap at once, and falls toward a shorter one
    int interval;
    int interval_most; // the longest gap
    int interval_least; // the shortest
    int unk_2a4; // set to 0. nothing reads it
    // the time the vertical blanks have run while the handle played unpaused,
    // in SfdVsyncClock.rate
    volatile int vsync_time;
    int speed; // SFD_NORMAL_SPEED for normal
    // the pictures reported shown, and the last one's time. nothing in this
    // build reports any
    int display_count;
    int display_time;
    int display_unit;
    // for sources other than SFD_CLOCK_VSYNC, the due test identifies pictures
    // by time in ten-thousandths of a second

    // count pictures late by at least SFD_COND_DRAW_MARGIN since the last
    // update to sync_due. testing sync_last or sync_time again leaves the count
    // alone
    int sync_count;
    float sync_last; // the last picture counted
    int sync_due; // 1 or 0, as last given for a picture within the margin
    float sync_time; // time of the picture that last set sync_due
    // fallback due time in SfdVsyncClock.rate ticks for a source reporting
    // SFD_NO_UNIT. stays at -1 until a due test in SFD_NO_UNIT or a frame step
    // starts it. vertical blanks then advance it while playback is requested,
    // even during a pause
    volatile int vsync_due_time;
    // what vsync_time was when the clock's time last changed. while
    // SFD_COND_VSYNC_CLOCK is 0, it is what external_time was
    int time_base;
    // the game's clock
    SfdExternalTimeFunc external; // or null
    volatile int external_last; // its last count, or SFD_NO_TIME_YET
    volatile int external_time; // the ticks run while the handle played
    volatile int external_unit;
    volatile int external_wrap; // the count it wraps to 0 after
    int external_value; // what it is called with
    int pad_2ec;
    SfdAudioClock audio;
    // by temporal reference modulo SFD_REFERENCE_FIELDS
    SfdReferenceFields references[SFD_REFERENCE_FIELDS];
    SfdHookState hook_state;
} SfdClock;

// the frame rates of MPEG's codes, in SFD_FPS_UNIT
extern const int sfd_frame_rates[SFD_FRAME_RATE_CODES];

// zero the vertical blank counter. rate is the vertical blank frequency in
// thousandths of a hertz
void SFTIM_Init(struct SfdVsyncClock *clock, int rate);
// start the clock of a new handle. clock must be &sfd->clock
void SFTIM_InitHn(struct SfdHandle *sfd, SfdClock *clock);
// count a vertical blank, on ADXM's vsync thread. it runs each handle's
// vsync_time and vsync_due_time on by its speed, as their comments say. under
// SFD_COND_VSYNC_CLOCK it also takes the handle's time from its source, and
// asks the server to run the handle
void SFTIM_VbIn(void);

// each call below that starts with SFD_ returns 0, or an error code for a
// handle that isn't in use. so does sfd_set_external_time

// give the clock's time as last taken. it returns 0
int sfd_time_now(struct SfdHandle *sfd, int *time, int *unit);
// return movie time in *time and *unit. pass through SFD_NO_UNIT unchanged. for
// a clock in av_unit, add av_offset. otherwise add the time of SFD_TIME_FIRST
// if known. return 0
int SFTIM_GetTimeSub(struct SfdHandle *sfd, int *time, int *unit);
// SFTIM_GetTimeSub for a handle in use
int SFD_GetTime(struct SfdHandle *sfd, int *time, int *unit);
// return 1 during playback and after it finishes, including error states.
// otherwise set *time to SFD_TIME_NOT_PLAYING and *unit to SFD_NO_UNIT and
// return 0
int SFTIM_ChkRegularTime(struct SfdHandle *sfd, int *time, int *unit);
// set *fps to frames per second times SFD_FPS_UNIT, or -1 before the sequence
// header is read or if the handle is unused
int SFD_GetFps(struct SfdHandle *sfd, int *fps);
// set *length and *unit to the time a frame lasts. *length is 0 until the
// sequence header is read
void SFTIM_GetTimeOneFrmVideo(struct SfdHandle *sfd, int *length, int *unit);
void SFTIM_SetSpeed(struct SfdHandle *sfd, int speed);
int SFTIM_GetSpeed(struct SfdHandle *sfd);
// register func at the SFD_CLOCK_ index without selecting that source
void SFTIM_SetTimeFn(struct SfdHandle *sfd, SfdTimeFunc func, int index);
// make func SFD_CLOCK_USER's source, and pick that where func isn't null
int SFD_SetUsrTimeFn(struct SfdHandle *sfd, SfdTimeFunc func);
// select SFD_CLOCK_EXTERNAL and register func with value. its count wraps to 0
// after wrap. a null func restores SFD_CLOCK_VSYNC
//
// selecting the external source clears SFD_COND_VSYNC_CLOCK, which disables
// clock updates in this build
int sfd_set_external_time(struct SfdHandle *sfd, SfdExternalTimeFunc func,
                          int wrap, int value);
int SFD_SetUsrIsSkipFn(struct SfdHandle *sfd, SfdSkipHook hook);
// tell the clock of a pause, an SFD_PAUSE_ kind. SFD_PAUSE_STEP moves its times
// on by a frame, and the others do nothing
void SFTIM_Pause(struct SfdHandle *sfd, int kind);
// return 1 where a picture at time is due to show, else 0. it is due
// SFD_COND_DISPLAY_DELAY before the clock reaches it, or at once under
// SFD_COND_DISPLAY_ALWAYS. while the clock's time is in SFD_NO_UNIT, the delay
// doesn't count. a test may change vsync_due_time and the sync_ fields
int sfd_time_check_due(struct SfdHandle *sfd, int time, int unit);
// the same for frame's shown_time. a null frame is not due
int sfd_frame_check_due(struct SfdHandle *sfd, struct SfdFrameInfo *frame);
// return 1 where the video counts as ended, else 0. it counts as ended until a
// picture is decoded, and again once the clock is two NTSC blanks past the last
// frame picked
int SFTIM_IsVideoTerm(struct SfdHandle *sfd);
// report an error to sfd and return 1 where the clock has stood still past
// SFD_COND_TIMEOUT while the audio plays. else return 0
int sfd_time_check_timeout(struct SfdHandle *sfd);
// return 1 where time is no later than other, else 0
int sfd_time_not_after(int time, int unit, int other, int other_unit);

// note an I picture at time, for SFTIM_GetNextItime. a time noted twice running
// counts once
void SFTIM_UpdateItime(SfdClock *clock, int time);
// add the expected gap to the last I picture's time. if time has reached that
// estimate, use the longest gap instead. return INT_MAX if time has reached
// both estimates
int SFTIM_GetNextItime(SfdClock *clock, int time);
// return clock->first_audio_pts in unit, or SFD_TIME_UNSEEN if it is below 0
int sfd_time_audio_start(SfdClock *clock, int unit);
// return SFD_TIME_FIRST's time in unit, and set *set to 1. before a picture is
// decoded, *set is 0, and it returns SFD_TIME_SKIPPED's time, or
// SFD_TIME_UNSEEN where none was skipped
int sfd_time_first_picture(SfdClock *clock, int unit, int *set);
void SFTIM_SetStartTime(SfdClock *clock, int offset, int unit);
// give the time a timecode stands for, from 0:00:00:00. its drop counts only at
// 23.976, 29.97 and 59.94 frames a second. a rate code of 0 reports an error to
// the library and gives 0 in SFD_NO_UNIT.
//
// at 59.94, a drop timecode that the video track made from a time stamp comes
// out 2 frames late for each minute that skips numbers
void SFTIM_Tc2Time(SfdTimecode *timecode, int *time, int *unit);
// store time in entry with unit SFD_NO_UNIT and mark it invalid
void SFTIM_InitTtu(SfdTime *entry, int time);

void sfd_audio_clock_set_on(SfdAudioClock *clock, int on);
void sfd_audio_clock_set_average_limit(SfdAudioClock *clock,
                                       SfdClockTime *limit);
void sfd_audio_clock_set_excess_limit(SfdAudioClock *clock,
                                      SfdClockTime *limit);
void sfd_audio_clock_set_first_offset(SfdAudioClock *clock,
                                      SfdClockTime *offset);
void sfd_audio_clock_set_next_offset(SfdAudioClock *clock,
                                     SfdClockTime *offset);
// average count drifts. a count above SFD_MOVAVE_HISTORY writes past the
// history, and one of 0 or less is ignored
void sfd_audio_clock_set_movave_count(SfdAudioClock *clock, int count);
void sfd_audio_clock_set_pause(SfdAudioClock *clock, int on);
// move the movie's time on by step while paused. it does nothing until the
// player has decoded to the end
void sfd_audio_clock_add_step(SfdAudioClock *clock, SfdClockTime *step);
void sfd_audio_clock_set_decoding(SfdAudioClock *clock, int decoding);
// start the clock again, on and with its default limits and no offsets
void sfd_audio_clock_reset(SfdAudioClock *clock);
// set *out to the movie's time, given the audio's and the system's. *out never
// runs back, and *audio is raised to the latest seen. while the clock is off,
// or system is in SFD_NO_UNIT, *out is *audio
void sfd_audio_clock_sync(SfdAudioClock *clock, SfdClockTime *audio,
                          SfdClockTime *system, SfdClockTime *out);

#ifdef __cplusplus
}
#endif

#endif
