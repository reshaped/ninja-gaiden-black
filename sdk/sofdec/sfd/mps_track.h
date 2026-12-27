// the MPS track routes packets by stream ID to internal streams or a
// caller-supplied stream joint
#ifndef SOFDEC_SFD_MPS_TRACK_H
#define SOFDEC_SFD_MPS_TRACK_H
#include <sj.h>

#include "sofdec/mps/mps.h"
#include "sofdec/sfd/stream.h"

#ifdef __cplusplus
extern "C" {
#endif

struct SfdHandle;
struct SfdHookState;

// number of stream IDs eligible for an SJ, from MPS_STREAM_FIRST through 0xff
#define SFD_MPS_IDS (0x100 - MPS_STREAM_FIRST)

typedef struct SfdMpsAudioPacket {
    __int64 time; // timestamp in 90 kHz ticks or MPS_NO_STAMP
    int size;
} SfdMpsAudioPacket;

// called before each audio packet write. return SFD_MPS_HOOK_HOLD to retry the
// same packet on the next pass. this build never installs the hook
typedef int (*SfdMpsAudioHook)(struct SfdHookState *state,
                               SfdMpsAudioPacket *packet);
#define SFD_MPS_HOOK_HOLD (-1)

// each stream kind numbers its channels from 0, as in MpsPacket.channel
typedef struct SfdMpsWork {
    MpsHandle *mps;
    // highest video and audio stream counts in the system headers
    int videos;
    int audios;
    int pad_c;
    // earliest audio timestamps in 90 kHz ticks, initially _I64_MAX. a seek
    // restores audio_time from the first movie and leaves audio_time_now
    // unchanged
    __int64 audio_time;
    __int64 audio_time_now;
    int joins; // end codes passed during concatenated playback
    int video_last; // the last packet's stream, or INT_MAX
    int audio_last;
    int video_first; // the first packet's stream, or -1
    int audio_first;
    int video; // the stream the track writes, or -1
    int audio;
    // 1 from an end code to the next pack, system header or packet. nothing
    // reads it
    int at_end;
    SJ_OBJ *streams[SFD_MPS_IDS]; // by id from MPS_STREAM_FIRST, or null
    SfdMpsStreamFunc func; // or null
    void *object;
    // bytes skipped since the last end code, including the code itself. -1 if
    // no end code has appeared since the last packet
    int skipped;
} SfdMpsWork;

// both calls require a handle with a system track

// divert packets with this stream ID to sj. pass a null sj to restore normal
// routing. a full SJ stalls the whole system stream.
//
// the optional func(object, id) runs after each copy. the last func and object
// apply to every ID. IDs below MPS_STREAM_FIRST have no effect. return 0 or a
// handle error
int sfd_mps_set_stream_sj(struct SfdHandle *sfd, int id, SJ_OBJ *sj,
                          SfdMpsStreamFunc func, void *object);
// number of joins the system track has passed
int sfd_mps_joins(struct SfdHandle *sfd);

#ifdef __cplusplus
}
#endif

#endif
