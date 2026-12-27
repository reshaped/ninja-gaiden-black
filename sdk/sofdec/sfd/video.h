// MPV decoding state, pictures and buffers for video and user data
#ifndef SOFDEC_SFD_VIDEO_H
#define SOFDEC_SFD_VIDEO_H

#include "sofdec/mpv/mpv.h"
#include "sofdec/sfd/clock.h"
#include "sofdec/sfd/frame.h"
#include "sofdec/sfd/stream.h"

#ifdef __cplusplus
extern "C" {
#endif

struct SfdHandle;

// the most frames to decode ahead into. the reference frames hold pictures too,
// so only SFD_PICTURES less SFD_REFERENCE_FRAMES of them are used
#define SFD_FRAME_POOL 16
#define SFD_PICTURES 16
#define SFD_REFERENCE_FRAMES 2

// the size of a 4:2:0 picture, in units of 64 bytes. width is in pixels, and a
// multiple of 16. rows counts macroblocks. each plane's pitch is rounded up to
// 32 bytes
#define SFD_PICTURE_UNITS(width, rows)                                         \
    (((width) / 2 + 31) / 32 * ((rows) * 16 / 2) +                             \
     ((width) + 31) / 32 * (rows) * 8)
// the bytes a frame's buffer needs for that size, with room to align it
#define SFD_PICTURE_BYTES(units) ((units) * 64 + 32)
// the bytes a frame's buffer needs, for a picture's size in pixels
#define SFD_PICTURE_SIZE(width, height)                                        \
    SFD_PICTURE_BYTES(                                                         \
        SFD_PICTURE_UNITS(((width) + 15) / 16 * 16, ((height) + 15) / 16))

// the states of a picture. a decoded one waits until its frame is given back. a
// reference is kept for the pictures predicted from it
#define SFD_PICTURE_FREE 0
#define SFD_PICTURE_DECODING 1
#define SFD_PICTURE_DECODED 2
#define SFD_PICTURE_REFERENCE 3
#define SFD_PICTURE_DECODED_REFERENCE 4 // both

#define SFD_NO_FRAME_ID (-1)
#define SFMPVF_ENDED (-1) // none waits, and none will

typedef struct SfdVideoParam {
    int chroma_width;
    int chroma_height;
    int luma_width; // the largest picture that the frames hold
    int luma_height;
    unsigned char *references; // SFD_SetMpvPara doesn't read it
    int output_width;
    int output_height;
    int nfrm_pool_wk; // the frames to decode ahead, 1 to SFD_FRAME_POOL
    unsigned char *output; // SFD_SetMpvPara doesn't read it
} SfdVideoParam;

typedef struct SfdPicture {
    int state; // an SFD_PICTURE_ state
    int unk_4; // always 0. SFMPVF_AllocFrm takes a picture only at 0
    unsigned char *data; // its frame's buffer
    SfdTime time; // its timecode, from SFD_TIME_START
    // what its SfdFrameInfo takes
    int shown_time;
    int time_unit;
    int faults;
    int recoveries;
    int movie;
    int movie_time;
    int run_time;
    SJCK *user_data;
    // SFD_NO_FRAME_ID, unless it is handed out under SFD_FRAME_API_IDS
    int frame_id;
    MpvPicture header;
    int pad_dc;
    SfdPts pts;
} SfdPicture;

// the frames counted from a time stamp, to time later pictures without one
typedef struct SfdStampCount {
    // temporal reference the group's frames count from: the stamped picture's
    // in that picture's group, and 0 in later groups
    int reference;
    int frames_before; // from the stamped picture to the group's start
    // the most frames from reference to a picture of the group
    int group_frames;
    int pad_c;
    SfdPtsEntry last; // the stamp
} SfdStampCount;

#define SFD_USER_DATA_BLOCKS 16 // the most blocks for pictures
// the blocks to give beyond SfdCreateParam.nfrm_pool_wk: MPV's, and one for the
// picture in each reference frame
#define SFD_USER_DATA_EXTRA_BLOCKS (1 + SFD_REFERENCE_FRAMES)

// the memory that keeps the pictures' user data. MPV copies each picture's into
// the first block, and the track then copies it to the picture's own
typedef struct SfdUserDataPool {
    unsigned char *base;
    int count; // the blocks, MPV's too
    int size; // of a block, in bytes
    unsigned char *next; // MPV's block
    int next_size; // the bytes MPV copied there
    SJCK blocks[SFD_USER_DATA_BLOCKS]; // by picture
} SfdUserDataPool;

// the references the decoder has. P pictures need one, and B pictures both
#define SFD_REFERENCES_NONE 2
#define SFD_REFERENCES_ONE 3
#define SFD_REFERENCES_BOTH 5

typedef struct SfdVideoWork {
    MpvHandle *decoder;
    SfdVideoParam sizes;
    unsigned char *frames[SFD_REFERENCE_FRAMES];
    unsigned char *pool[SFD_FRAME_POOL]; // the frames decoded ahead
    SfdPicture *picture; // what SFD_GetFrm last found, or null
    // an SFD_REFERENCES_. a closed group makes it SFD_REFERENCES_BOTH. a broken
    // link, or a skipped I or P picture, makes it SFD_REFERENCES_NONE. each
    // picture decoded moves it one on
    int reference_state;
    // the MPV_DELIM_ kinds of start code to resume at. the bytes before the
    // next of them are skipped
    int resume_codes;
    int decode_ended; // 1 once the stream's end is decoded
    // 1 where the last picture waiting shows before any still to come. it is
    // set at a sequence header, a group start or an end code, and cleared once
    // a picture is decoded
    int flush;
    int late_skips; // the pictures skipped as late since the last decoded
    int movies_ended; // the joined movies whose end is read
    MpvPicture header; // the picture header last read
    int groups; // its count of groups, or -1
    int group_started; // 1 where it is its group's first
    // the bytes that SFD_COND_VBV_PREFILL waits for, or INT_MAX until the first
    // sequence header
    int prefill_bytes;
    SfdStampCount stamp;
    // outside SFD_BUFFER_PLANAR, the past and the future reference frame, by
    // index of frame_planes. each I or P picture swaps them
    int past_frame;
    int future_frame;
    MpvFrame frame_planes[SFD_REFERENCE_FRAMES];
    // the reference pictures: past is the one shown first, and future the I or
    // P picture last taken
    SfdPicture *past;
    SfdPicture *future;
    SfdPicture *first_field; // one that awaits its second field, or null
    // 1 where the last picture was skipped, so its second field is too
    int last_skipped;
    int header_pending; // 1 from a header read until a picture is decoded
    // 1 from a picture out of order to the next I picture. it counts as a fault
    // of each picture between
    int out_of_order;
    int picture_count; // the pictures laid out for the movie, free ones too
    int pad_17c;
    SfdPicture pictures[SFD_PICTURES];
    SfdUserDataPool user_data;
    int pad_1094;
    SfdPts last_pts; // the picture header's
} SfdVideoWork;

// keep the sizes, the SFD_REFERENCE_FRAMES frames and the pool's nfrm_pool_wk
// for the video tracks made from now on. the buffers must outlast those tracks,
// and each needs SFD_PICTURE_SIZE bytes. destroying a track replaces what is
// kept with what that track was made from
void SFD_SetMpvPara(SfdVideoParam *sizes, unsigned char **frames,
                    unsigned char **pool);
// set *planes to where a picture's Y, Cb and Cr lie at data, one after another.
// each pitch is rounded up to 32 bytes, and the rows to macroblocks
void sfd_picture_planes(unsigned char *data, int width, int height,
                        MpvFrame *planes);

// these four take only a handle that has a video track

// set MPV's condition id of sfd's decoder, or the library's for a null sfd. id
// must be below MPV_CONDITIONS. MPV_COND_LUMA_OFFSET always becomes 0. it
// returns 0, or an error reported to sfd, or refuses sfd
int SFD_SetMpvCond(struct SfdHandle *sfd, int id, int value);
// copy as many decoder conditions as fit in size bytes to values. return the
// number copied. the caller must supply a valid handle
int sfd_get_decoder_options(struct SfdHandle *sfd, int *values, int size);
// set the first count decoder conditions, up to MPV_CONDITIONS. sfd must be
// valid
void sfd_set_decoder_options(struct SfdHandle *sfd, int *values, int count);
// store picture user data in count blocks of size bytes at data. the pool must
// outlive sfd. null data or a zero size or count disables storage.
//
// count must cover SfdCreateParam.nfrm_pool_wk plus SFD_USER_DATA_EXTRA_BLOCKS.
// return 0 or an error for an undersized pool or invalid handle
int sfd_set_user_data_pool(struct SfdHandle *sfd, unsigned char *data,
                           int count, int size);

// the calls below take only a handle that has a video track.
// sfd_check_next_frame_due alone checks that sfd is in use. a call that takes a
// picture ignores a null one

// return the picture of a frame or of an id, or a picture's frame, or null
SfdPicture *sfd_picture_of_frame(struct SfdHandle *sfd, SfdFrameInfo *frame);
SfdPicture *sfd_picture_by_id(struct SfdHandle *sfd, int id);
SfdFrameSlot *sfd_frame_of_picture(struct SfdHandle *sfd, SfdPicture *picture);
// set and return decode_ended
void SFMPVF_TermDec(struct SfdHandle *sfd);
int SFMPVF_IsTermDec(struct SfdHandle *sfd);
void SFMPVF_SetGopStat(struct SfdHandle *sfd, int flush);
// return the pictures waiting to be shown, or SFMPVF_ENDED
int SFMPVF_GetNumFrm(struct SfdHandle *sfd);
// return the earliest picture waiting, or null. a picture that waits alone is
// held back until decode_ended or flush is set. one still to be decoded may
// show before it
SfdPicture *SFMPVF_HoldFrm(struct SfdHandle *sfd);
// make a free picture SFD_PICTURE_DECODING and return it, or null for none
SfdPicture *SFMPVF_AllocFrm(struct SfdHandle *sfd);
void SFMPVF_FreeFrm(SfdPicture *picture); // SFD_PICTURE_FREE
void SFMPVF_StbyFrm(SfdPicture *picture); // SFD_PICTURE_DECODED
void sfd_picture_set_decoded_reference(SfdPicture *picture);
// take back a picture that has been shown, which may still be a reference
void sfd_picture_release(SfdPicture *picture);
// make a picture no reference, which may still wait to be shown
void sfd_picture_drop_reference(SfdPicture *picture);
// return the next frame id. they count from 0, and past INT_MAX start again
int sfd_take_frame_id(struct SfdHandle *sfd);

// return 1 if the second waiting picture is due and the first can be dropped.
// until decoding ends, at least three pictures must be waiting. return 0
// outside playback and report an error for an unused handle
int sfd_check_next_frame_due(struct SfdHandle *sfd);

#ifdef __cplusplus
}
#endif

#endif
