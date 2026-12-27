// each SFD handle decodes one movie. sfd_exec_handle advances playback one
// server pass at a time
#ifndef SOFDEC_SFD_SFD_H
#define SOFDEC_SFD_SFD_H
#include <sj.h>

#include "sofdec/sfd/audio.h"
#include "sofdec/sfd/clock.h"
#include "sofdec/sfd/condition.h"
#include "sofdec/sfd/error.h"
#include "sofdec/sfd/frame.h"
#include "sofdec/sfd/header.h"
#include "sofdec/sfd/info.h"
#include "sofdec/sfd/mps_track.h"
#include "sofdec/sfd/stream.h"
#include "sofdec/sfd/track.h"
#include "sofdec/sfd/video.h"

#ifdef __cplusplus
extern "C" {
#endif

// a negative state records an error
#define SFD_STAT_FREE 0
#define SFD_STAT_STOPPED 1
#define SFD_STAT_PREPARING 2
#define SFD_STAT_STANDBY 3
#define SFD_STAT_PLAYING 4
#define SFD_STAT_PAUSED 5 // nothing in this build sets it
#define SFD_STAT_FINISHED 6

// the first frame request selects the API for the handle
#define SFD_FRAME_API_NONE 0 // no frame API selected
#define SFD_FRAME_API_FRAMES 1 // by SFD_GetFrm and SFD_RelFrm
#define SFD_FRAME_API_IDS 2 // by id. nothing in this build sets it

// round each buffer address up to this boundary
#define SFD_ALIGNMENT 32
#define SFD_ALIGNED(p)                                                         \
    ((unsigned char *)(((int)(p) + SFD_ALIGNMENT - 1) & ~(SFD_ALIGNMENT - 1)))
// minimum workspace for a handle plus alignment padding
#define SFD_WORK_SIZE (sizeof(SfdHandle) + SFD_ALIGNMENT)

typedef struct SfdCreateParam {
    SfdTrackTables *tables;
    // consecutive stream buffers with room for alignment. SFD_Create rounds
    // this pointer up to SFD_ALIGNMENT in the caller's record
    unsigned char *buffer;
    // bytes per stream, or 0 for streams without storage. the last 2048 bytes
    // of the video buffer mirror the start of its ring, so a nonzero size must
    // exceed 2048
    int sizes[SFD_STREAMS];
    // bytes per sector. the system ring uses as many whole sectors as fit in
    // its buffer. any remaining bytes mirror the start of the ring
    int sector_size;
    int nfrm_pool_wk; // frames to decode ahead
    int max_width;
    int max_height;
    int buffer_format; // SFD_BUFFER_PLANAR
    unsigned char *work; // storage for the handle
    // all handles must use the same work_size, from SFD_WORK_SIZE to twice that
    // many bytes
    int work_size;
} SfdCreateParam;

// movie header fields start at 0 except for fixed and counts
typedef struct SfdMovieInfo {
    int width;
    int height;
    int mb_width; // in macroblocks
    int mb_height;
    int bit_rate; // units of 400 bits/s, or MPV_BIT_RATE_VARIABLE
    int picture_rate; // the frame rate code, 1 to 8
    int mux_rate; // units of 50 bytes/s
    int fixed; // 1 for fixed rate or until a header specifies the rate type
    int vbv_size; // in bytes
    // stream counts start at SFD_HEADER_UNREAD. the system headers supply any
    // audio and video counts missing from the Sofdec header
    SfdStreamCounts counts;
    int unk_30[4];
} SfdMovieInfo;

typedef struct SfdCounts {
    int decoded; // pictures
    int skipped;
    int dct_counts[2]; // MPV_GetDctCnt always reports 0
    // empty pictures skipped under SFD_COND_DECODE_EMPTY
    int empty_b_skipped;
    int empty_p_skipped;
    int frames_got; // the frames handed out
    int frames_released; // the frames given back
    int auto_paused; // 1 while SFD_COND_AUTO_PAUSE pauses the handle
    int auto_pauses;
    // 1 if the last video pass ran out of pictures before end of stream
    int video_starved;
    int no_free_picture; // 1 if no decode slot was free
    int unk_30; // set to 0. nothing reads it
    int pad_34;
    // system stream byte counts. stray bytes fall outside packets. the sector
    // starting at a skipped end code doesn't count as stray
    __int64 system_written;
    __int64 system_read;
    __int64 system_stray;
    __int64 video_written; // to the video stream
    __int64 video_read;
    // bytes skipped on the way to a start code. ignore a run if its first three
    // bytes, or all bytes of a shorter run, are zero
    __int64 video_skipped;
    __int64 audio_in_written; // to the audio stream
    __int64 audio_in_read;
    __int64 audio_dropped; // after a seek
    // bytes written to and read from the ADXT player's ring
    union {
        struct {
            __int64 written;
            __int64 read;
        } totals;
        int words[6]; // what sfd_counts_init clears
    } audio_sj;
    int unk_98[4];
} SfdCounts;

// elapsed times per operation, in sfd_get_time ticks
typedef struct SfdTimer {
    __int64 total;
    __int64 least; // _I64_MAX before the first sample
    __int64 most;
    int count;
    int pad_1c;
} SfdTimer;

typedef struct SfdTimers {
    SfdTimer decode[SFD_PICTURE_D + 1]; // by picture type
    SfdTimer server; // each run of the handle's server
    __int64 start; // when the first frame was handed out
    __int64 end; // when the handle last finished
    __int64 unit; // ticks per second for start and end
    int frames; // the frames handed out from start to end
    float rate; // average frames per second
} SfdTimers;

typedef struct SfdHandle {
    SfdCreateParam prm;
    int exec; // 1 to have the server run the handle
    int stat; // current SFD_STAT_* value
    int wanted_stat; // requested state
    int paused; // 1 while the game pauses the handle
    int pauses; // manual plus automatic pauses
    int frame_api; // selected SFD_FRAME_API_* value
    int next_frame_id; // what sfd_take_frame_id returns next
    int finish_requested; // nonzero ends play. nothing in this build sets it
    int unk_64[5];
    SfdFileHeader header;
    SfdMovieInfo movie;
    int pad_94c;
    SfdCounts counts;
    SfdErrorInfo error;
    int conds[SFD_CONDITIONS];
    int conds_default[SFD_CONDITIONS]; // restored by SFD_Stop
    int pad_d2c;
    SfdClock clock;
    unsigned char unk_12f0[0x20];
    SfdStream streams[SFD_STREAMS];
    SfdFrameSlot frames[SFD_FRAMES];
    SfdTrack tracks[SFD_TRACKS];
    int pad_2194;
    // per-track state
    SfdMpsWork system;
    unsigned char unk_22f8[0xb0];
    SfdVideoWork video;
    SfdAdxtWork audio;
    unsigned char unk_3498[0x64];
    SfdAudioOutput audio_out;
    int unk_3514;
    SfdOutputWork private_out;
    int unk_354c;
    SfdInfoSlot info;
    SfdTimers timers;
} SfdHandle;

// the conditions the library starts with
extern const int SFPLY_cond_dfl[SFD_CONDITIONS];

// call SFD_SetMpvPara and SFD_SetAdxtPara just before creation. the tracks use
// the saved settings, which SFD_Destroy overwrites with the destroyed handle's
// settings.
//
// return a stopped handle, or null if all slots are occupied, storage is
// missing or inadequate, or track setup fails. a failed setup leaves earlier
// allocations in place. a null prm->work, oversized work_size or mismatch with
// the first work_size fails silently. the separate work argument is unused
SfdHandle *SFD_Create(SfdCreateParam *prm, void *work);

// through SFD_SetConcatPlay, these calls reject null and free handles. unless
// stated otherwise, they return 0 on success

// free the handle and return the first track teardown error. later tracks keep
// their resources if teardown fails
int SFD_Destroy(SfdHandle *sfd);
// start playback once ready. SFD_PLAY_HEADERS stops at standby
int SFD_Start(SfdHandle *sfd);
// rebuild the handle for another movie. if the handle is still stopped, a
// pending SFD_Start survives this call.
//
// restore the defaults saved by SFD_SetCond. discard the supply and any SJs
// assigned to private channels or stream IDs. reinstall saved callbacks and
// reselect the clock if a clock callback was set.
//
// if track creation fails during the rebuild, even SFD_Destroy rejects the
// handle and the library loses the slot
int SFD_Stop(SfdHandle *sfd);
// return the result of sfd_streams_set_supply
int sfd_set_supply(SfdHandle *sfd, SfdStreamSupply *supply);
// mark the end of input
int SFD_TermSupply(SfdHandle *sfd);
// run one server pass unless the handle is idle
int sfd_exec_handle(SfdHandle *sfd);
// in standby or playback, set *frame to the earliest waiting picture if due.
// otherwise set it to null. repeated calls return the same frame until
// SFD_RelFrm
int SFD_GetFrm(SfdHandle *sfd, SfdFrameInfo **frame);
// release the last frame selected by SFD_GetFrm, even if it isn't due. any
// other frame reports an error on sfd. frame must be nonnull
int SFD_RelFrm(SfdHandle *sfd, SfdFrameInfo *frame);
// play the supplied movies back to back until SFD_Stop
int SFD_SetConcatPlay(SfdHandle *sfd);

// the remaining calls that take sfd assume a handle in use

int sfd_is_concat_play(SfdHandle *sfd); // 1 or 0
// return 1 to continue past the end code, as in concatenated playback
int sfd_skips_system_end(SfdHandle *sfd);
int sfd_skips_sequence_end(SfdHandle *sfd);
// add a completed movie's duration to concat_time in the movie's timecode units
void SFCON_UpdateConcatTime(SfdHandle *sfd, int time);
// queue one movie's sample count. the new rate applies to all queued counts.
// return 1 on success or 0 if the queue already holds SFD_CONCAT_SAMPLES
// entries
int sfd_concat_put_samples(SfdHandle *sfd, int samples, int rate);
// return 1 with the oldest sample count and the current rate. an empty queue
// sets *samples to -1 and returns 0 without changing *rate
int sfd_concat_get_samples(SfdHandle *sfd, int *samples, int *rate);
// round a * b / c to the nearest integer. the intermediate product and rounding
// adjustment must fit in __int64. if c is 0, return _I64_MIN when a and b
// differ in sign, otherwise _I64_MAX
__int64 sfd_scale64(__int64 a, __int64 b, __int64 c);

// return 1 if the next server step for sfd has no work, otherwise 0
int sfd_is_idle(SfdHandle *sfd);
int sfd_all_idle(void); // 1 if all handles in use are idle
// return 1 during a rebuild in SFD_Stop or SFD_Destroy
int sfd_resetting(void);
// count decoded or skipped pictures and run the corresponding
// SFD_COND_DECODE_CALLBACK or SFD_COND_SKIP_CALLBACK
void SFPLY_AddDecPic(SfdHandle *sfd, int count, int coding_type);
void SFPLY_AddSkipPic(SfdHandle *sfd, int count, int coding_type);
// clear the frame hook for SFD_Init. this also reports a spurious error. the
// library keeps the first error code, so later failures cannot replace it
void SFPLY_Init(void);

#ifdef __cplusplus
}
#endif

#endif
