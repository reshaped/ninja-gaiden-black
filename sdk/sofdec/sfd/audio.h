// the audio output track forwards playback controls to the ADXT player
#ifndef SOFDEC_SFD_AUDIO_H
#define SOFDEC_SFD_AUDIO_H
#include <cri_adxt.h>
#include <sj.h>

#ifdef __cplusplus
extern "C" {
#endif

struct SfdHandle;

// what an audio track's player, and the ring it reads, are made from
typedef struct SfdAudioParam {
    int sj_size; // the bytes of the ring
    int sj_extra; // sj_buffer's bytes past the ring, for chunks that wrap
    unsigned char *sj_buffer;
    int max_channels;
    int unk_10; // nothing reads it
    int work_size; // the bytes of work, which ADXT_Create takes
    unsigned char *work;
} SfdAudioParam;

// copy as much of the input as fits in the player's ring. after a seek, discard
// input as needed to align audio with video. set *used to the number of bytes
// consumed from data, up to size
typedef void (*SfdAdxtSupplyFunc)(struct SfdHandle *sfd, char *data, int size,
                                  int *used);

typedef struct SfdAdxtWork {
    ADX_TALK *adxt;
    SJ_OBJ *sj; // the ring the player reads
    SfdAudioParam prm;
    // the greatest movie time the player has given, in units of 1 / time_unit
    // second, or SFD_TIME_NOT_PLAYING
    int time;
    int time_unit;
    int awaits_start; // 1 pauses player and clock until the track starts
    // the samples of the SFD_PAUSE_STEPs since the last resume, less those that
    // ADXT has dropped
    int step_samples;
    int seeked; // 1 once a seek has put an ADX header in the ring
    // samples dropped since the seek minus samples of silence inserted before
    // the audio
    int samples_dropped;
    SfdAdxtSupplyFunc supply;
    // above 0 to use no information block. nothing in this build sets it
    int ignores_info;
    // the frequency last given to ADXT_SetSvrFreq, or SFD_NO_SVR_FREQ
    int svr_freq;
    int supplied; // the bytes copied to the ring
    int unk_4c; // set to 0. nothing reads it
} SfdAdxtWork;
#define SFD_NO_SVR_FREQ (-1)

typedef void (*SfdAudioSetPanFunc)(struct SfdHandle *sfd, int channel, int pan);
typedef int (*SfdAudioGetPanFunc)(struct SfdHandle *sfd, int channel);
typedef void (*SfdAudioSetVolFunc)(struct SfdHandle *sfd, int volume);
typedef int (*SfdAudioGetVolFunc)(struct SfdHandle *sfd);
typedef void (*SfdAudioSetSpeedFunc)(struct SfdHandle *sfd, int speed);

// the audio output track's work. the audio track fills it with its own calls
typedef struct SfdAudioOutput {
    void *rna;
    SfdAudioSetPanFunc set_pan;
    SfdAudioGetPanFunc get_pan;
    SfdAudioSetVolFunc set_vol;
    SfdAudioGetVolFunc get_vol;
    SfdAudioSetSpeedFunc set_speed; // or null
} SfdAudioOutput;

// a player's ADXT_STAT_ when last asked the time, for the audio clock's log
extern int sfd_adxt_last_stat;

// save *prm for future audio tracks. sj_buffer and work must outlive those
// tracks and allow room to align both pointers up to SFD_ALIGNMENT. destroying
// a track restores its creation parameters
void SFD_SetAdxtPara(SfdAudioParam *prm);

// set the player's volume, from 0 for full to -999, in tenths of a decibel. a
// handle without audio is left alone, and one that isn't in use is refused
void sfd_set_out_vol(struct SfdHandle *sfd, int volume);
// set the player's speed, in thousandths of normal, which shifts its pitch. a
// handle without audio is left alone. sfd must be in use
void sfd_audio_out_set_speed(struct SfdHandle *sfd, int speed);

#ifdef __cplusplus
}
#endif

#endif
