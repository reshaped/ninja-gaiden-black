// Sofdec header metadata includes the producer, packet layout and audio and
// video formats
#ifndef SOFDEC_SFD_HEADER_H
#define SOFDEC_SFD_HEADER_H

#include "sofdec/sfh/header.h"

#ifdef __cplusplus
extern "C" {
#endif

struct SfdHandle;

// the streams of each kind that a movie has
typedef struct SfdStreamCounts {
    int audio;
    int video;
    int private_streams;
} SfdStreamCounts;

typedef struct SfdHeaderStreams {
    int elements; // the streams the header lists
    SfdStreamCounts counts;
    int max_audio_length;
    int max_video_length; // SFD takes it as milliseconds
    int max_frames;
} SfdHeaderStreams;

typedef struct SfdAudioHeader {
    int codec;
    int layer;
    int channels;
    int sample_rate;
} SfdAudioHeader;

typedef struct SfdVideoHeader {
    int codec;
    int bit_rate;
    int width;
    int height;
    int picture_rate;
    int has_features; // 1 where the header gives the fields below, else 0
    int color;
    int picture_type;
    int fixed;
    int fixed_shc;
    int expand;
    int gop_n;
    int gop_m;
} SfdVideoHeader;

#define SFD_HEADER_UNREAD (-1)

// missing fields default to SFD_HEADER_UNREAD unless noted. without an audio
// stream, leave audio unchanged. if has_features is 0, leave the video fields
// following has_features unchanged
typedef struct SfdFileHeader {
    int valid; // 1 once a header is read
    int major; // the tool's version, or 0
    int minor;
    int byte_rate; // or 0
    int header_size;
    int pack_type;
    // the length field's bytes, MPS_LENGTH_BYTES if the header doesn't say
    int length_bytes;
    int pack_size;
    SfdHeaderStreams streams;
    // the first stream id of each kind, or 0
    int private1_id;
    int private2_id;
    int audio_id;
    int video_id;
    SfdAudioHeader audio;
    SfdVideoHeader video;
    int raw_size;
    unsigned char raw[SFH_HEADER_SIZE]; // the header itself, raw_size bytes
} SfdFileHeader;

void SFHDS_Init(void); // set SFH up
// mark header as not read. SFHDS_InitFhd clears its version too
void SFHDS_InitFhd(SfdFileHeader *header);
void SFHDS_FinishFhd(SfdFileHeader *header);

// the calls below don't check sfd, which must be in use

// return the version of the tool that made the movie, as SFH_VERSION, or 0
// before a header is read
int SFHDS_GetMuxVerNum(struct SfdHandle *sfd);
#define SFD_NO_COLOR_TYPE (-1)
// return the color type, or SFD_NO_COLOR_TYPE where no header has given one
int SFHDS_GetColType(struct SfdHandle *sfd);
// read again the header that sfd's information block keeps, for a seek. sfd
// must have a system track. it does nothing without a block, or once the first
// of a run of joined movies has ended
void SFHDS_ReprocessHdr(struct SfdHandle *sfd);
// data must point to the private packet payload inside the pack because this
// call reads the preceding headers. channel is MpsPacket.channel. return 1 if
// the size bytes belong to a Sofdec header, else 0
//
// notify SFD_COND_HEADER_CALLBACK of every header. set *kept to 1 only when sfd
// saves the header, else 0. sfd keeps the first header
int SFHDS_SetHdr(struct SfdHandle *sfd, int channel, const unsigned char *data,
                 int size, int *kept);

#ifdef __cplusplus
}
#endif

#endif
