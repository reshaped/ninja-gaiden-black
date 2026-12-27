// a frame slot holds one decoded picture and its metadata
#ifndef SOFDEC_SFD_FRAME_H
#define SOFDEC_SFD_FRAME_H
#include <sj.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SFD_FRAMES 16

// the states of a slot
#define SFD_SLOT_FREE 0
// from when SFD_GetFrm finds its frame, due or not, until SFD_RelFrm
#define SFD_SLOT_HELD 1

// MPEG's picture coding types
#define SFD_PICTURE_I 1
#define SFD_PICTURE_P 2
#define SFD_PICTURE_B 3
#define SFD_PICTURE_D 4

// the only SfdCreateParam.buffer_format that MPV can decode into: Y, Cb and Cr
// each in a plane of its own, as sfd_picture_planes lays them out
#define SFD_BUFFER_PLANAR 3

// MPEG-2's picture structures
#define SFD_TOP_FIELD 1
#define SFD_BOTTOM_FIELD 2
#define SFD_FRAME_PICTURE 3

// a picture's presentation time stamp, in ticks of 90 kHz, or -1 for none. only
// the first picture after a stamp has one, and in this build no picture does
typedef struct SfdPts {
    __int64 time;
} SfdPts;

// what a picture's headers said, which MWSFD hands on to the game whole. the
// unk_ fields are copies of MpvPicture's. only unk_25 and unk_26 are read
typedef struct SfdFrameFormat {
    int mpeg; // an MPV_MPEG_ standard
    int pad_4;
    SfdPts pts;
    int pstruct; // an MPEG-2 picture structure
    int chroma_format; // as MpvPicture's
    int bit_rate; // MpvPicture rate in 400 bit/s units or MPV_BIT_RATE_VARIABLE
    int vbv_size; // MpvPicture buffer size in 2048-byte units
    // MpvPicture's unk_50 and unk_52. nothing reads them
    short unk_20;
    short unk_22;
    signed char progressive; // at 0, MWSFD shows the frame as two fields
    signed char unk_25; // for MwsfdPictureFormat.unk_c
    signed char unk_26; // for MwsfdPictureFormat.unk_10
    unsigned char aspect_ratio; // the sequence header's code
    unsigned char constrained; // the sequence header's flag
    unsigned char unk_29[10]; // MpvPicture's flags. nothing reads them
    unsigned char pad_33;
    int pad_34;
} SfdFrameFormat;

// a picture SFD hands out. its times are in units of 1 / time_unit second
typedef struct SfdFrameInfo {
    int width;
    int height;
    int mb_width; // in macroblocks
    int mb_height;
    int coding_type; // an SFD_PICTURE_
    int shown_time; // when it is due, on the handle's clock
    int time_unit;
    int buffer_format; // the handle's
    unsigned char *image;
    // MPV fault and recovery counts include those of the reference pictures
    // used for prediction. an out-of-order picture and each following picture
    // before the next I picture count one extra fault each
    int faults;
    int recoveries;
    int movie; // its movie's place in a joined run, from 0
    int movie_time; // from its movie's first timecode
    int run_time; // movie_time plus the durations of preceding movies
    // the user data after its picture header, from the start code on. it is
    // empty unless sfd_set_user_data_pool has given a pool
    SJCK *user_data;
    int chromapos[2]; // as MpvPicture's
    int pad_44;
    SfdFrameFormat format;
} SfdFrameInfo;

typedef struct SfdFrameSlot {
    int stat; // an SFD_SLOT_
    int pad_4;
    SfdFrameInfo frame;
} SfdFrameSlot;

#ifdef __cplusplus
}
#endif

#endif
