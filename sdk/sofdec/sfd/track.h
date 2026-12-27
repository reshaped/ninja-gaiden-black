// each of nine tracks reads one stream and writes up to three. during
// preparation, standby and playback the server calls SFD_TRACK_EXEC on every
// track
#ifndef SOFDEC_SFD_TRACK_H
#define SOFDEC_SFD_TRACK_H
#include <sj.h>

#include "sofdec/sfd/stream.h"

#ifdef __cplusplus
extern "C" {
#endif

struct SfdCreateParam;
struct SfdHandle;

// the handle's tables select active tracks. each optional postprocessing track
// sits between its decoder and the corresponding output
#define SFD_TRACK_SUPPLY 0 // takes the bytes the game supplies
#define SFD_TRACK_SYSTEM 1 // splits the system stream with MPS
#define SFD_TRACK_VIDEO 2 // decodes the video with MPV
#define SFD_TRACK_AUDIO 3 // decodes the audio with ADXT
#define SFD_TRACK_VIDEO_POST 4
#define SFD_TRACK_AUDIO_POST 5
#define SFD_TRACK_VIDEO_OUT 6 // hands the game its frames
#define SFD_TRACK_AUDIO_OUT 7 // starts, stops and pauses the player
#define SFD_TRACK_PRIVATE 8 // holds the SJs of the private channels
#define SFD_TRACKS 9
#define SFD_NO_TRACK SFD_TRACKS
#define SFD_TRACK_KINDS 15 // the tables SFD_Init reads

// the system track has three output slots. other tracks use only slot 0
#define SFD_OUTPUT_VIDEO 0
#define SFD_OUTPUT_AUDIO 1
#define SFD_OUTPUT_PRIVATE 2
#define SFD_OUTPUT 0
#define SFD_TRACK_OUTPUTS 3

// indices in each track's function table. this build never calls
// SFD_TRACK_FINISH, SFD_TRACK_STANDBY or SFD_TRACK_SEEK
typedef enum SfdTrackCall {
    SFD_TRACK_INIT, // once, at SFD_Init, with a null handle
    SFD_TRACK_FINISH,
    SFD_TRACK_EXEC,
    SFD_TRACK_CREATE,
    SFD_TRACK_DESTROY,
    SFD_TRACK_STANDBY,
    SFD_TRACK_START,
    SFD_TRACK_STOP,
    SFD_TRACK_PAUSE, // first is an SFD_PAUSE_ kind
    SFD_TRACK_GET_WRITE,
    SFD_TRACK_ADD_WRITE,
    SFD_TRACK_GET_READ,
    SFD_TRACK_ADD_READ,
    SFD_TRACK_SEEK,
    SFD_TRACK_CALLS
} SfdTrackCall;

// first and second depend on the operation. third is always 0. return 0 or an
// error code
typedef int (*SfdTrackFunc)(struct SfdHandle *sfd, void *first, void *second,
                            int third);

typedef struct SfdTrackTables {
    const SfdTrackFunc *tables[SFD_TRACKS]; // null for absent tracks
} SfdTrackTables;

#define SFD_END_UNSEEN (-1)

typedef struct SfdTrack {
    int prepared;
    int ended;
    void *work; // state set by SFD_TRACK_CREATE
    const SfdTrackFunc *funcs; // or null for an absent track
    int input; // the stream it reads, or SFD_NO_STREAM
    // output stream IDs or SFD_NO_STREAM for unused slots
    int outputs[SFD_TRACK_OUTPUTS];
    // input byte count through the end code, or SFD_END_UNSEEN. only the system
    // and video tracks set this
    int end_at;
    int unk_24[8];
} SfdTrack;

// private track state
typedef struct SfdOutputWork {
    int unk_0; // set to 0. nothing reads it
    SfdStreamOutput outputs[SFD_STREAM_OUTPUTS_MAX];
} SfdOutputWork;

// function tables in track order. this build has no postprocessing tables
extern const SfdTrackFunc SFD_tr_in_mem[SFD_TRACK_CALLS];
extern const SfdTrackFunc SFD_tr_sd_mps[SFD_TRACK_CALLS];
extern const SfdTrackFunc SFD_tr_vd_mpv[SFD_TRACK_CALLS];
extern const SfdTrackFunc SFD_tr_ad_adxt[SFD_TRACK_CALLS];
extern const SfdTrackFunc SFD_tr_vo_manu[SFD_TRACK_CALLS];
extern const SfdTrackFunc SFD_tr_ao_auto_p[SFD_TRACK_CALLS];
extern const SfdTrackFunc sfd_private_track[SFD_TRACK_CALLS];

// copy all SFD_TRACK_KINDS pointers and initialize each track kind up to the
// first null pointer. return the first error or 0
int SFTRN_Init(const SfdTrackFunc **kinds, const SfdTrackFunc *const *tables);
// link the tracks from prm using sfd->tracks. the supply feeds the system
// track, which distributes packets. without a system track the supply feeds the
// first available track in video, audio, private order. disable video and audio
// when their tracks have no input.
//
// return 0 or an error if the supply has no destination. tracks must point to
// sfd->tracks. work is unused
int SFTRN_InitHn(struct SfdHandle *sfd, SfdTrack *tracks,
                 struct SfdCreateParam *prm, void *work);
// call each active track in order. stop at the first error and return it, or
// return 0 if all calls succeed
int SFTRN_CallTrSetup(struct SfdHandle *sfd, int call);
// return the selected track's result or 0 if the track is absent
int SFTRN_CallTrtTrif(struct SfdHandle *sfd, int track, int call, void *first,
                      void *second);
// return 1 if the track is present
int SFTRN_IsSetup(struct SfdHandle *sfd, int track);
void SFTRN_SetPrepFlg(struct SfdHandle *sfd, int track, int prepared);
int SFTRN_GetPrepFlg(struct SfdHandle *sfd, int track);
void SFTRN_SetTermFlg(struct SfdHandle *sfd, int track, int ended);
int SFTRN_GetTermFlg(struct SfdHandle *sfd, int track);

// copy packets for the private channel to sj and call notify after each copy if
// supplied. channels 1 and 2 carry private streams without Sofdec headers.
// channel 0 receives the pack containing the saved Sofdec header. a full SJ on
// channel 1 or 2 stalls the entire system stream.
//
// id must be below SFD_STREAM_OUTPUTS_MAX. return 0 or an error for an invalid
// handle or a missing private stream
int sfd_set_output_sj(struct SfdHandle *sfd, int id, SJ_OBJ *sj,
                      SfdOutputFunc notify);

#ifdef __cplusplus
}
#endif

#endif
