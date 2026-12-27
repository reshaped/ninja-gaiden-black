// Sofdec players decode video ahead of playback, play the soundtrack and
// deliver each frame at its presentation time
#ifndef CRI_MWSFD_H
#define CRI_MWSFD_H

#include "sofdec/sfd/frame.h"

#ifdef __cplusplus
extern "C" {
#endif

struct MwsfdHandle;

// playback states
#define MWE_PLY_STAT_STOP 0
#define MWE_PLY_STAT_PREP 1
#define MWE_PLY_STAT_PLAYING 2
#define MWE_PLY_STAT_PLAYEND 3
#define MWE_PLY_STAT_ERROR 4

// input formats
#define MWSFD_FTYPE_SFD 1 // video and audio
#define MWSFD_FTYPE_MPV 2 // raw MPEG video
#define MWSFD_FTYPE_SILENT_SFD 3 // a Sofdec stream without audio

#define MWSFD_FRAME_POOL_MAX 14 // maximum decoded frames queued

// presentation modes
#define MWSFD_FRAME_WHOLE 0
#define MWSFD_FRAME_FIELDS 2 // as two interlaced fields

typedef struct MwsfdInitPrm {
    float vhz; // vertical blanks per second
    // latency above two delays presentation by vsyncs * (latency - 2) vertical
    // blanks
    int vsyncs;
    int latency;
    int server; // 1 for adxm_exec_main, 0 for the ADXM idle thread
    // unused in this build
    int unk_10;
    int unk_14;
    int unk_18;
    int unk_1c;
} MwsfdInitPrm;

// player creation parameters
typedef struct MwsfdCrePrm {
    int ftype; // MWSFD_FTYPE_ value
    int max_bps; // peak bitrate in bits per second
    int max_width; // maximum dimensions in pixels
    int max_height;
    int nfrm_pool_wk; // number of frames to decode ahead
    int seconds; // read-ahead time in seconds, minimum one
    unsigned char *work; // must last until mwPlyDestroy
    int work_size; // at least mwPlyCalcWorkCprmSfd bytes
    int compo_mode; // SFX_COMPO_AUTO uses the movie header
    int buffmt; // SFD_BUFFER_PLANAR or its alias 0
    int unk_28;
    int unk_2c;
} MwsfdCrePrm;

// decoded frame and timing information
typedef struct MwsfdFrmObj {
    unsigned char *image; // null when no frame is due
    int unk_4; // a copy of run_frame
    int buffer_format; // SFD_BUFFER_PLANAR
    int width; // in pixels
    int height;
    int mb_width; // in macroblocks
    int mb_height;
    int ptype; // SFD_PICTURE_ value
    int fps; // frames per second times 1000
    // time since the first movie started, in frames and ticks. time_unit gives
    // the number of ticks per second
    int run_frame;
    int run_time;
    int time_unit;
    int movie; // zero-based movie index in a linked sequence
    int movie_frame; // frame and tick counts within this movie
    int movie_time;
    int faults; // decoding faults
    int recoveries; // faults the decoder recovered from
    unsigned char *user_data; // always null with user_size zero
    int user_size;
    int frame_type; // MWSFD_FRAME_WHOLE or MWSFD_FRAME_FIELDS
    SfdFrameFormat format;
    unsigned char *sudps; // optional SUDPS block
    int sudps_size;
} MwsfdFrmObj;

// subtitle start and duration in ticks, with tunit ticks per second
typedef struct MwsfdSubtitle {
    int is_new; // zero for a repeat of the previous subtitle
    int size; // full byte length, even after a truncated copy
    int tunit;
    int intime;
    int durtime;
} MwsfdSubtitle;

// initialize MWSFD, ADXT and stream joints. later calls keep the first settings
void mwPlyInitSfdFx(MwsfdInitPrm *iprm);
// work buffer size in bytes for the given player parameters
int mwPlyCalcWorkCprmSfd(MwsfdCrePrm *cprm);
// create a stopped player. invalid parameters, insufficient work space or a
// full player pool return null
struct MwsfdHandle *mwPlyCreateSofdec(MwsfdCrePrm *cprm);
// stop and release the player. null is harmless
void mwPlyDestroy(struct MwsfdHandle *ply);

// unless an active player is required below, an inactive player raises an error
// report and returns zero or null when applicable

// stop current playback and queue a filename shorter than 256 characters. the
// server opens it later, so check mwPlyGetStat for failures
void mwPlyStartFname(struct MwsfdHandle *ply, const char *name);
void mwSfdStop(struct MwsfdHandle *ply);
// 1 pauses and 0 resumes. pausing again advances one frame
void mwPlyPause(struct MwsfdHandle *ply, int on);
// current MWE_PLY_STAT_ value
int mwPlyGetStat(struct MwsfdHandle *ply);
// volume uses the same units as ADXT_SetOutVol
void mwPlySetOutVol(struct MwsfdHandle *ply, int volume);
// 1 enables audio playback
void mwPlySetAudioSw(struct MwsfdHandle *ply, int on);
// select an audio channel
void mwPlySetAudioCh(struct MwsfdHandle *ply, int channel);
// return the player's SFD handle
void *mwPlyGetSfdHn(struct MwsfdHandle *ply);
// null for a movie type without audio
void *mwPlyGetAdxtHn(struct MwsfdHandle *ply);

// release each frame with mwPlyRelCurFrm before requesting the next. when no
// frame is due, only frame->image changes to null
void mwPlyGetCurFrm(struct MwsfdHandle *ply, MwsfdFrmObj *frame);
void mwPlyRelCurFrm(struct MwsfdHandle *ply);
// convert the frame into the buffer at address. requires an active player and
// the dimensions set by MWSFSFX_SetOutBufSize
#ifdef NGB_ARM64
void mwsfsfx_convert_frame(struct MwsfdHandle *ply, MwsfdFrmObj *frame,
                           __UINTPTR_TYPE__ address);
#else
void mwsfsfx_convert_frame(struct MwsfdHandle *ply, MwsfdFrmObj *frame,
                           int address);
#endif
// output row pitch in bytes and buffer height
void MWSFSFX_SetOutBufSize(struct MwsfdHandle *ply, int pitch, int height);

// select a subtitle channel on an active player
void mwsfd_set_subtitle_channel(struct MwsfdHandle *ply, int channel);
// copy up to size bytes and return 1 for the current subtitle. if none is due,
// clear *subtitle and return 0. only SFX_COMPO_AUTO and SFX_COMPO_UPPER_HALF
// support subtitles
int mwsfd_get_subtitle(struct MwsfdHandle *ply, void *buffer, int size,
                       MwsfdSubtitle *subtitle);

#ifdef __cplusplus
}
#endif

#endif
