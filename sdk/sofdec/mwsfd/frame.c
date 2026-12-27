// convert decoded SFD frames and Sofdec header metadata into game frames

#include <cri_mwsfd.h>
#include <sj.h>
#include <string.h>
#include "sofdec/mpv/mpv.h"
#include "sofdec/mwsfd/frame.h"
#include "sofdec/mwsfd/handle.h"
#include "sofdec/mwsfd/library.h"
#include "sofdec/mwsfd/sfx.h"
#include "sofdec/sfd/clock.h"
#include "sofdec/sfd/condition.h"
#include "sofdec/sfd/frame.h"
#include "sofdec/sfd/sfd.h"
#include "sofdec/sfd/video.h"
#include "sofdec/sfh/header.h"
#include "sofdec/sfx/sfx.h"
#include "sofdec/sud.h"
#include "sofdec/uty.h"
#include "sofdec/mwsfd/frame/text.inc"

// the SfhVideoFormat.alpha values MWSFD composes, named for their SFX_COMPO_
#define FULL_ALPHA 1
#define ALPHA3_A 3
#define ALPHA3_B 6
// the color type of a video to convert through SFX_TABLE_USER's table
#define USER_TABLE_COLOR_TYPE 3
// size in bytes of the start code preceding picture user data
#define USER_DATA_OFFSET 4
#define CUR_FRM_API 1 // for MwsfdHandle.frame_api

int mwPlyIsNextFrmReady(MwsfdHandle *ply);
__declspec(noinline) static int mwsffrm_header_max_frames(SfhHandle *sfh);

static int mwsffrm_compo_of_alpha(int alpha)
{
    switch (alpha) {
    case FULL_ALPHA:
        return SFX_COMPO_FULL_ALPHA;
    case ALPHA3_A:
        return SFX_COMPO_ALPHA3_A;
    case ALPHA3_B:
        return SFX_COMPO_ALPHA3_B;
    default:
        return SFX_COMPO_OPAQUE;
    }
}

static int mwl_convPtypeFromSFD(int ptype)
{
    switch (ptype) {
    case SFD_PICTURE_I:
        return SFD_PICTURE_I;
    case SFD_PICTURE_P:
        return SFD_PICTURE_P;
    case SFD_PICTURE_B:
        return SFD_PICTURE_B;
    case SFD_PICTURE_D:
        return SFD_PICTURE_D;
    default:
        mwsfd_error(PTYPE_INVALID_TEXT);
        return SFD_PICTURE_I;
    }
}

static int mwsffrm_buffer_format_from_sfd(int buffmt)
{
    int result;
    switch (buffmt) {
    case 1:
        result = 1;
        break;
    case 2:
        result = 2;
        break;
    default:
        result = SFD_BUFFER_PLANAR;
        break;
    }
    return result;
}

static void mwsffrm_set_user_data(SfdFrameInfo *frame, MwsfdFrmObj *out,
                                  MwsfdHandle *ply)
{
    // @hack spelling: cache the user data pointer, size and ply->user_buffer
    // before the tests. each read could move to its first use
    unsigned char *data = frame->user_data->data;
    int size = frame->user_data->len;
    MwsfdUserDataBuffer *buffer = ply->user_buffer;
    if (mwsfd_picture_user_data_enabled() != 1) {
        out->user_data = NULL;
        out->user_size = 0;
        return;
    }
    if (buffer == &ply->own_user_buffer) {
        out->user_data = NULL;
        out->user_size = 0;
        return;
    }
    if (data != NULL && size > USER_DATA_OFFSET) {
        data += USER_DATA_OFFSET;
        size -= USER_DATA_OFFSET;
    }
    out->user_data = data;
    out->user_size = size;
}

static int mwsffrm_DecideFrmType(SfdFrameInfo *frame, unsigned char *sudps,
                                 int sudps_size)
{
    int type = MWSFD_FRAME_WHOLE;
    switch (frame->format.pstruct) {
    case SFD_TOP_FIELD:
    case SFD_BOTTOM_FIELD:
        type = MWSFD_FRAME_FIELDS;
        break;
    case SFD_FRAME_PICTURE:
        if (frame->format.progressive == 0) {
            type = MWSFD_FRAME_FIELDS;
        }
        break;
    default:
        mwsfd_error(PSTRUCT_INVALID_TEXT);
        break;
    }
    if (mwsfd_picture_user_data_enabled() == 1 &&
        sud_has_flag_d(sudps, sudps_size) == 1) {
        return MWSFD_FRAME_FIELDS;
    }
    return type;
}

static void mwsffrm_save_format(MwsfdHandle *ply, SfdFrameInfo *frame)
{
    MwsfdPictureFormat *format = &ply->format;
    format->pstruct = frame->format.pstruct;
    format->chroma_format = frame->format.chroma_format;
    format->progressive = frame->format.progressive;
    format->unk_c = frame->format.unk_25;
    format->unk_10 = frame->format.unk_26;
    format->chromapos[0] = frame->chromapos[0];
    format->chromapos[1] = frame->chromapos[1];
    format->unk_1c = 0;
}

static void mwsffrm_set_sudps(SfdFrameInfo *frame, MwsfdFrmObj *out)
{
    // @hack redundant: sud_find_sudps already clears found and found_size
    unsigned char *found = NULL;
    int found_size = 0;
    // @hack spelling: data and size read the user data before the code clears
    // out->sudps and out->sudps_size. both reads could follow those stores
    unsigned char *data = frame->user_data->data;
    int size = frame->user_data->len;
    out->sudps = NULL;
    out->sudps_size = 0;
    if (data == NULL || size <= USER_DATA_OFFSET) {
        return;
    }
    sud_find_sudps(data + USER_DATA_OFFSET, size - USER_DATA_OFFSET, &found,
                   &found_size);
    if (found == NULL || found_size <= 0) {
        return;
    }
    out->sudps = found;
    out->sudps_size = found_size;
}

static void mwsffrm_use_cur_frm_api(MwsfdHandle *ply)
{
    if (ply->frame_api == 0) {
        ply->frame_api = CUR_FRM_API;
    } else if (ply->frame_api != CUR_FRM_API) {
        mwsfd_error(FRAME_API_MIXED_TEXT);
    }
}

void mwPlyRelCurFrm(MwsfdHandle *ply)
{
    SfdFrameInfo *frame;
    int got, released;
    SfdHandle *sfd;
    if (mwsfd_handle_used(ply) != 1) {
        mwsfd_error(RELEASE_FRAME_HANDLE_INVALID_TEXT);
        return;
    }
    // @hack spelling: locals copy ply->frame, frames_got and frames_released
    // before mwsffrm_use_cur_frm_api. each read could move to its use
    frame = ply->frame;
    got = ply->frames_got;
    released = ply->frames_released;
    mwsffrm_use_cur_frm_api(ply);
    sfd = mwPlyGetSfdHn(ply);
    if (got > released) {
        SFD_RelFrm(sfd, frame);
        ply->frames_released++;
        ply->frames_got = ply->frames_released;
    }
}

static int mwsffrm_header_compo_mode(SfhHandle *sfh)
{
    int alpha;
    if (sfh_get_video_alpha(sfh, SFH_STREAM_VIDEO, &alpha) != 1) {
        return SFX_COMPO_OPAQUE;
    }
    return mwsffrm_compo_of_alpha(alpha);
}

void mwsffrm_reset_headers(MwsfdHandle *ply)
{
    int i;
    ply->headers_seen = 0;
    ply->last_movie = 0;
    ply->header_next = 0;
    for (i = 0; i < MWSFD_HEADERS; i++) {
        ply->headers[i].used = 0;
        ply->headers[i].movie = 0;
        ply->headers[i].user_table = 0;
        ply->headers[i].max_frames = 0;
        ply->headers[i].compo_mode = SFX_COMPO_OPAQUE;
    }
}

static int mwsffrm_header_uses_user_table(SfhHandle *sfh)
{
    int found, color;
    int result = 0;
    if (SFH_IsExistStmId(sfh, SFH_STREAM_VIDEO, &found) != 1 || found != 1) {
        return 0;
    }
    if (SFH_AnlyFtrColType(sfh, SFH_STREAM_VIDEO, &color) != 1) {
        return 0;
    }
    if (color == USER_TABLE_COLOR_TYPE) {
        result = 1;
    }
    return result;
}

void mwsffrm_fill_frame(MwsfdHandle *ply, SfdFrameInfo *frame, MwsfdFrmObj *out)
{
    // @hack spelling: locals hold the SFD handle and frame members before
    // SFD_GetFps. after that call, the stores could read straight from frame
    SfdHandle *sfd = ply->sfd;
    unsigned char *image = frame->image;
    int buffer_format = mwsffrm_buffer_format_from_sfd(frame->buffer_format);
    int width = frame->width;
    int height = frame->height;
    int mb_width = frame->mb_width;
    int mb_height = frame->mb_height;
    int ptype = mwl_convPtypeFromSFD(frame->coding_type);
    int run_time = frame->run_time;
    int time_unit = frame->time_unit;
    int movie = frame->movie;
    int movie_time = frame->movie_time;
    int faults = frame->faults;
    int recoveries = frame->recoveries;
    int fps;
    int run_frame, movie_frame;
    if (SFD_GetFps(sfd, &fps) != 0) {
        mwsfd_error(FPS_FAILED_TEXT);
    }
    run_frame = UTY_MulAbDivC(run_time, fps, time_unit * SFD_FPS_UNIT);
    movie_frame = UTY_MulAbDivC(movie_time, fps, time_unit * SFD_FPS_UNIT);
    out->image = image;
    out->buffer_format = buffer_format;
    out->width = width;
    out->height = height;
    out->mb_width = mb_width;
    out->mb_height = mb_height;
    out->ptype = ptype;
    out->fps = fps;
    out->run_frame = run_frame;
    out->run_time = run_time;
    out->time_unit = time_unit;
    out->movie = movie;
    out->movie_frame = movie_frame;
    out->movie_time = movie_time;
    out->faults = faults;
    out->recoveries = recoveries;
    mwsffrm_set_user_data(frame, out, ply);
    mwsffrm_set_sudps(frame, out);
    out->frame_type = mwsffrm_DecideFrmType(frame, out->sudps, out->sudps_size);
    out->format = frame->format;
}

void mwsffrm_picture_planes(unsigned char *image, int width, int height,
                            MwsfdPicturePlanes *out)
{
    MpvFrame picture;
    sfd_picture_planes(image, width, height, &picture);
    out->planes[0] = picture.planes[MPV_PLANE_Y];
    out->planes[1] = picture.planes[MPV_PLANE_CB];
    out->planes[2] = picture.planes[MPV_PLANE_CR];
    out->pitches[0] = picture.luma_pitch;
    out->pitches[1] = picture.chroma_pitch;
    out->pitches[2] = picture.chroma_pitch;
}

static void mwsffrm_header_callback(MwsfdHandle *ply, void *data, int size)
{
    SfhHandle *sfh;
    int is_sfd;
    int user_table, max_frames, compo_mode, next;
    ply->headers_seen++;
    // @bug logic: a rejected header increments headers_seen without consuming a
    // slot. each rejection puts subsequent lookups one slot further ahead
    if (size < SFH_HEADER_SIZE || data == NULL) {
        return;
    }
    sfh = SFH_Create(data, size);
    if (sfh == NULL) {
        return;
    }
    if (SFH_IsSfdHeader(sfh, &is_sfd) != 1 || is_sfd != 1) {
        SFH_Destroy(sfh);
        return;
    }
    user_table = mwsffrm_header_uses_user_table(sfh);
    max_frames = mwsffrm_header_max_frames(sfh);
    compo_mode = mwsffrm_header_compo_mode(sfh);
    next = ply->header_next;
    ply->headers[next].movie = ply->headers_seen - 1;
    ply->headers[next].user_table = user_table;
    ply->headers[next].max_frames = max_frames;
    ply->headers[next].compo_mode = compo_mode;
    ply->headers[next].used = 1;
    ply->header_next = (ply->header_next + 1) % MWSFD_HEADERS;
    SFH_Destroy(sfh);
}

void mwPlyGetCurFrm(MwsfdHandle *ply, MwsfdFrmObj *frame)
{
    SfdFrameInfo *due;
    SfdHandle *sfd;
    int i, n;
    if (mwsfd_handle_used(ply) != 1) {
        mwsfd_error(GET_FRAME_HANDLE_INVALID_TEXT);
        memset(frame, 0, sizeof(*frame));
        // @hack redundant: frame->image, which the memset has cleared
        frame->image = NULL;
        return;
    }
    mwsffrm_use_cur_frm_api(ply);
    sfd = mwPlyGetSfdHn(ply);
    if (sfd == NULL) {
        memset(frame, 0, sizeof(*frame));
        // @hack redundant: frame->image, which the memset has cleared
        frame->image = NULL;
        return;
    }
    SFD_GetFrm(sfd, &due);
    if (due != NULL && ply->no_frame_skip == 0) {
        n = ply->cprm.nfrm_pool_wk;
        for (i = 0; i < n; i++) {
            if (mwPlyIsNextFrmReady(ply) != 1) {
                break;
            }
            SFD_RelFrm(sfd, due);
            ply->frames_skipped++;
            SFD_GetFrm(sfd, &due);
        }
    }
    if (due != NULL) {
        ply->frames_got++;
        ply->frame = due;
        mwsffrm_save_format(ply, due);
        mwsffrm_fill_frame(ply, due, frame);
        frame->unk_4 = frame->run_frame;
        ply->last_movie = frame->movie;
        if (ply->addinf_movie < frame->movie) {
            mwsfsfx_update_addinf(ply);
        }
        ply->addinf_movie = frame->movie;
    } else {
        frame->image = NULL;
    }
}

void mwsffrm_set_header_callback(MwsfdHandle *ply)
{
    SfdHandle *sfd = ply->sfd;
    SFD_SetCond(sfd, SFD_COND_HEADER_CALLBACK, (int)mwsffrm_header_callback);
    SFD_SetCond(sfd, SFD_COND_HEADER_OBJECT, (int)ply);
}

// return 1 if the second frame in display order is due, else 0
int mwPlyIsNextFrmReady(MwsfdHandle *ply)
{
    SfdHandle *sfd;
    if (mwsfd_handle_used(ply) != 1) {
        mwsfd_error(READY_HANDLE_INVALID_TEXT);
        return 0;
    }
    sfd = mwPlyGetSfdHn(ply);
    if (sfd == NULL) {
        return 0;
    }
    return sfd_check_next_frame_due(sfd);
}

static int mwsffrm_header_max_frames(SfhHandle *sfh)
{
    int count;
    if (SFH_AnlyMaxFrmNum(sfh, &count) != 1) {
        return -1;
    }
    return count;
}
