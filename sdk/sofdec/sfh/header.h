// SFH reads the Sofdec header in place from the caller's buffer. it identifies
// the encoder, the multiplexing format and the individual streams
#ifndef SOFDEC_SFH_HEADER_H
#define SOFDEC_SFH_HEADER_H

#include "sofdec/mps/mps.h"

#ifdef __cplusplus
extern "C" {
#endif

// the states of a handle
#define SFH_STAT_INVALID (-1) // SFH_IsSfdHeader found no Sofdec header
#define SFH_STAT_FREE 0
#define SFH_STAT_OPEN 1 // not judged yet
#define SFH_STAT_SOFDEC 2 // it found one

// the version of the tool that made a stream. the queries refuse a header of
// any version but SFH_VERSION_OLD, SFH_VERSION_FEATURES and those after it
#define SFH_VERSION(major, minor) ((major) * 100 + (minor))
#define SFH_VERSION_OLD SFH_VERSION(1, 7)
#define SFH_VERSION_FEATURES SFH_VERSION(1, 10) // the first with features

#define SFH_HEADER_SIZE 2048
#define SFH_ELEMENTS 26 // the streams a header has room for

// the kinds of stream, each by its first MPEG stream id
#define SFH_STREAM_PRIVATE MPS_STREAM_PRIVATE_1
#define SFH_STREAM_AUDIO MPS_STREAM_AUDIO_FIRST
#define SFH_STREAM_VIDEO MPS_STREAM_VIDEO_FIRST

// an audio stream
typedef struct SfhAudioFormat {
    unsigned char id;
    unsigned char codec; // 1 for MPEG audio, the only one with a layer
    unsigned char layer;
    unsigned char channels;
    int sample_rate;
    unsigned char features; // 1 where the header holds its features
} SfhAudioFormat;

// a video stream
typedef struct SfhVideoFormat {
    unsigned char id;
    unsigned char codec;
    unsigned short bit_rate;
    unsigned char picture_size[3]; // 12 bits of width, then 12 of height
    unsigned char picture_rate; // an MPEG frame rate code
    // 1 where the header holds its features, which are the fields below
    unsigned char features;
    unsigned char color_type;
    unsigned char picture_type;
    unsigned char fixed : 1;
    unsigned char : 3;
    unsigned char fixed_shc : 1;
    unsigned char : 3;
    unsigned char expand;
    unsigned char gop_n; // the pictures in a group
    unsigned char gop_m; // the pictures from one I or P picture to the next
    unsigned char alpha; // the kind of alpha the pictures carry
} SfhVideoFormat;

// one stream the header lists
typedef struct SfhElement {
    char filename[12];
    char timestamp[12];
    union {
        unsigned char id; // an MPEG stream id, whose kind picks the format
        SfhAudioFormat audio;
        SfhVideoFormat video;
    } format;
    unsigned char unk_28[24];
} SfhElement;

typedef struct SfhMux {
    int header_size;
    unsigned char pack_type;
    unsigned char unk_5[3];
    short length_bytes; // the bytes of a packet's length field
    short pad_a;
    int pack_size;
} SfhMux;

typedef struct SfhStreams {
    unsigned char count; // total stream count
    unsigned char audio;
    unsigned char video;
    unsigned char private_streams;
    int byte_rate;
    int max_audio_length;
    int max_video_length;
    int max_frames;
} SfhStreams;

// the header as the stream holds it. its texts have no terminator
typedef struct SfhHeader {
    // it begins with MPEG's pack and packet headers. SFH reads none of it
    unsigned char unk_0[32];
    char name[24]; // of the format
    unsigned char version_major; // of the tool, as is version_minor
    unsigned char version_minor;
    unsigned char unk_3a[38];
    char tool[32]; // the tool's name and version
    SfhMux mux;
    unsigned char unk_90[32];
    SfhStreams streams;
    unsigned char unk_c4[188];
    SfhElement elements[SFH_ELEMENTS];
} SfhHeader;

typedef struct SfhHandle {
    int stat; // an SFH_STAT_
    const SfhHeader *header; // the caller's bytes
    unsigned int size; // of the caller's bytes
    int version; // the tool's SFH_VERSION, or 0 before SFH_IsSfdHeader
} SfhHandle;

// give SFH its handles, which it keeps for good. a second call does nothing
void SFH_Init(int count, SfhHandle *handles);
// open a handle on header, which must last as long as the handle. it returns
// null when none is free
SfhHandle *SFH_Create(const SfhHeader *header, int size);
// free sfh. call it once for each SFH_Create, as open handles are counted
void SFH_Destroy(SfhHandle *sfh);
// set *is_sfd to 1, and return 1, where sfh holds a whole Sofdec header whose
// tool has a version. otherwise set it to 0, and return 0. the queries read
// nothing before this
int SFH_IsSfdHeader(SfhHandle *sfh, int *is_sfd);
// give the tool's version. the header holds it in numbers and in the text of
// tool, and the later of the two is given. it returns 1, or 0 with both 0 where
// the header isn't Sofdec's or the text gives none.
//
// where the text ends with the major number, minor is read from what follows it
// in memory
int SFH_AnlyHdrToolVer(SfhHandle *sfh, int *major, int *minor);

// each query returns 1 if the header supplies the requested value. otherwise it
// returns 0 and sets the value to 0, or to -1 for a type, a codec, N, M or
// alpha. a query that takes a stream id also returns 0 if the header doesn't
// list the id or the stream is of the wrong kind

// set *found to 1 if any element has this stream ID, else 0. return 1 for a
// readable header even when the ID is absent, or 0 for an unreadable header
int SFH_IsExistStmId(SfhHandle *sfh, unsigned char id, int *found);
// set *has to 1 if the header lists features for this audio or video stream,
// else 0. a return value of 0 leaves *has unchanged
int SFH_IsEffFtrInf(SfhHandle *sfh, unsigned char id, int *has);

// these give SfhMux's fields
int SFH_AnlyHdrSiz(SfhHandle *sfh, int *size);
int SFH_AnlyPackType(SfhHandle *sfh, int *type);
int SFH_AnlyPketSizLen(SfhHandle *sfh, int *bytes);
int SFH_AnlyPackSiz(SfhHandle *sfh, int *size);
// these give SfhStreams' fields
int SFH_AnlyNumElemTot(SfhHandle *sfh, int *count);
int SFH_AnlyNumElemAud(SfhHandle *sfh, int *count);
int SFH_AnlyNumElemVid(SfhHandle *sfh, int *count);
int SFH_AnlyNumElemPrv(SfhHandle *sfh, int *count);
// an SFH_VERSION_OLD header gives none
int SFH_AnlyByteRate(SfhHandle *sfh, int *rate);
int SFH_AnlyMaxPlyLenAud(SfhHandle *sfh, int *length);
int SFH_AnlyMaxPlyLenVid(SfhHandle *sfh, int *length);
int SFH_AnlyMaxFrmNum(SfhHandle *sfh, int *count);

// these give SfhAudioFormat's fields
int SFH_AnlyElemCodecAud(SfhHandle *sfh, unsigned char id, int *codec);
int SFH_AnlyElemLayer(SfhHandle *sfh, unsigned char id, int *layer);
int SFH_AnlyElemChNum(SfhHandle *sfh, unsigned char id, int *channels);
int SFH_AnlyElemSmpHz(SfhHandle *sfh, unsigned char id, int *rate);
// these give SfhVideoFormat's fields up to its features
int SFH_AnlyElemCodecVid(SfhHandle *sfh, unsigned char id, int *codec);
// a rate of 0xffff, for none, reads as 0
int SFH_AnlyElemBitRate(SfhHandle *sfh, unsigned char id, int *rate);
int SFH_AnlyElemPicSz(SfhHandle *sfh, unsigned char id, int *width,
                      int *height);
// *rate is frames per 1,000 seconds. a code MPEG doesn't define reads as 0
int SFH_AnlyElemPicRate(SfhHandle *sfh, unsigned char id, int *rate);
// these give a video stream's features. an N or M above 63 reads as -1
int SFH_AnlyFtrColType(SfhHandle *sfh, unsigned char id, int *type);
int SFH_AnlyFtrPicType(SfhHandle *sfh, unsigned char id, int *type);
int SFH_AnlyFtrFixFlg(SfhHandle *sfh, unsigned char id, int *fixed);
int SFH_AnlyFtrShcFixFlg(SfhHandle *sfh, unsigned char id, int *fixed);
int SFH_AnlyFtrExpand(SfhHandle *sfh, unsigned char id, int *expand);
int SFH_AnlyFtrGopN(SfhHandle *sfh, unsigned char id, int *n);
int SFH_AnlyFtrGopM(SfhHandle *sfh, unsigned char id, int *m);
// the kind of alpha, from tool version 2.10 on
int sfh_get_video_alpha(SfhHandle *sfh, unsigned char id, int *alpha);

#ifdef __cplusplus
}
#endif

#endif
