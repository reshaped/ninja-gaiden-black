// the optional information block retains the first movie's metadata across
// SFD_Stop. no handle receives one in this build
#ifndef SOFDEC_SFD_INFO_H
#define SOFDEC_SFD_INFO_H

#include "sofdec/sfd/clock.h"
#include "sofdec/sfd/header.h"

#ifdef __cplusplus
extern "C" {
#endif

struct SfdHandle;

// how the block and each part of it begin
typedef struct SfdInfoPart {
    int set; // 1 once the part is final
    int byte_rate; // in bytes a second. 0 for a video of variable rate
    int fixed; // 1 where that rate is fixed
} SfdInfoPart;

#define SFD_MPS_HEADER_SIZE 176

// saved header runs for MPS to decode again after a seek. video keeps the start
// of the last run whose system header listed video streams. audio keeps the
// start of the last run listing audio alone
typedef struct SfdMpsHeaders {
    unsigned char video[SFD_MPS_HEADER_SIZE];
    unsigned char audio[SFD_MPS_HEADER_SIZE];
    int video_size;
    int audio_size;
} SfdMpsHeaders;

// fields videos through audio_first copy their counterparts in SfdMpsWork and
// SfdClock
typedef struct SfdInfoSystem {
    SfdInfoPart part;
    int videos;
    int audios;
    int pad_14;
    __int64 first_pts;
    __int64 audio_time;
    int video_first;
    int audio_first;
    SfdMpsHeaders headers;
} SfdInfoSystem;

#define SFD_SEQUENCE_HEADER_SIZE 512

// the first sequence header, and what follows it
typedef struct SfdSequenceHeader {
    unsigned char data[SFD_SEQUENCE_HEADER_SIZE];
    int size;
} SfdSequenceHeader;

typedef struct SfdInfoVideo {
    SfdInfoPart part;
    SfdTime start; // the clock's SFD_TIME_START
    SfdSequenceHeader sequence;
} SfdInfoVideo;

typedef struct SfdInfoAudio {
    SfdInfoPart part;
    int channels;
    int sample_rate;
    int samples;
} SfdInfoAudio;

typedef struct SfdInfo {
    // the tracks' rate, final once each that plays has set its part
    SfdInfoPart part;
    SfdFileHeader header;
    SfdInfoSystem system;
    unsigned char unk_a38[0x98];
    SfdInfoVideo video;
    SfdInfoAudio audio;
    unsigned char unk_d24[0x84];
    // bytes per second. prefer the supplied rate, then supplied size divided by
    // supplied duration, then the track rate. finally calculate the rate using
    // measured values for any missing inputs
    int byte_rate;
    // measured size in bytes and duration in ticks at measured_unit ticks per
    // second. both start at 0 and are filled in at the end of the movie
    int measured_size;
    int measured_duration;
    int measured_unit;
    int video_on; // 1 where the movie has video, or -1 until known
    int audio_on;
    int unk_dc0;
    // what the caller says of the movie, each 0 where it doesn't
    int given_size;
    int given_duration; // in units of 1 / given_unit second
    int given_unit;
    int given_byte_rate;
    int size_offset; // the bytes before a movie that starts at a skip time
} SfdInfo;

#define SFD_INFO_NO_TIME (-3)

typedef struct SfdInfoSlot {
    SfdInfo *info; // or null
    int unk_4; // set to 0. nothing reads it
    // video skip target in ticks from the first timecode, with unit ticks per
    // second. this build leaves it at SFD_INFO_NO_TIME
    int time;
    int unit;
} SfdInfoSlot;

void sfd_info_slot_init(SfdInfoSlot *slot);

// attach an information block or supply movie metadata. without a block the
// metadata is discarded. each call returns 0 or reports an invalid handle
int sfd_set_info(struct SfdHandle *sfd, SfdInfo *info);
int sfd_info_set_size(struct SfdHandle *sfd, int size);
int sfd_info_set_duration(struct SfdHandle *sfd, int duration, int unit);
int sfd_info_set_byte_rate(struct SfdHandle *sfd, int byte_rate);
int sfd_info_set_size_offset(struct SfdHandle *sfd, int offset);

// sfd must be in use, and isn't checked. these do nothing without a block

// say whether the movie has video and audio, where the block doesn't know
void sfd_info_set_tracks(struct SfdHandle *sfd, int video, int audio);
// fill in what the block still lacks, from what the tracks' last run showed
void sfd_info_update(struct SfdHandle *sfd);

#ifdef __cplusplus
}
#endif

#endif
