// each SFD handle has an error record. invalid handle calls record and return a
// function-specific error through the library. a handle stays active from
// SFD_Create to SFD_Destroy unless SFD_Stop fails to rebuild it
#ifndef SOFDEC_SFD_ERROR_H
#define SOFDEC_SFD_ERROR_H

#ifdef __cplusplus
extern "C" {
#endif

struct SfdHandle;

// a supply has no SJ, or its kind is SFD_SUPPLY_RING and it has no bytes
#define SFD_ERR_SUPPLY_INVALID ((int)0xff000408)
// a stream's size leaves no bytes for its ring besides the extra ones
#define SFD_ERR_RING_TOO_SMALL ((int)0xff00040c)
// the audio track couldn't make its ADXT player
#define SFD_ERR_NO_ADXT_PLAYER ((int)0xff000c04)
// SFD_SetMpvPara received no pool, a frame count outside 1..SFD_FRAME_POOL or a
// null frame
#define SFD_ERR_NO_FRAME_POOL ((int)0xff000f15)
// the movie's pictures are larger than the frames SFD_SetMpvPara was given
#define SFD_ERR_PICTURE_TOO_LARGE ((int)0xff000f17)
// nothing in this build reports it
#define SFD_ERR_OUTPUT_TOO_SMALL ((int)0xff000f18)
// the video stream has less room than a sector, and holds no whole picture
#define SFD_ERR_VIDEO_STREAM_FULL ((int)0xff000f1c)
// no picture matches the frame id supplied for release
#define SFD_ERR_FRAME_ID_UNKNOWN ((int)0xff000f1f)

// told of each code reported, with the object SFD_SetErrFn was given
typedef void (*SfdErrorFunc)(void *object, int code);

// a record of errors. MPV keeps one of the same form
typedef struct SfdErrorInfo {
    SfdErrorFunc func; // or null
    void *object;
    // 0 for none. SFD keeps the first code reported, and SFD_Stop clears a
    // handle's. MPV keeps the last
    int code;
    // stream faults MPV reported and the number it recovered from
    int fault_count;
    int recover_count;
} SfdErrorInfo;

void SFLIB_InitErrInf(SfdErrorInfo *error); // clear error, its function too
// report code to sfd, or to the library for a null sfd, and return it. an error
// makes sfd's state negative, and the server then runs sfd no more. a code of 0
// is no error
int SFLIB_SetErr(struct SfdHandle *sfd, int code);
// have func told of sfd's errors, or of the library's for a null sfd. it
// returns 0, or refuses sfd
int SFD_SetErrFn(struct SfdHandle *sfd, SfdErrorFunc func, void *object);

#ifdef __cplusplus
}
#endif

#endif
