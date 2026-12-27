// SFX picture conversion and movie metadata

#include <cri_mwsfd.h>
#include <limits.h>
#include <sj.h>
#include <stddef.h>
#include <string.h>
#include "sofdec/mwsfd/frame.h"
#include "sofdec/mwsfd/handle.h"
#include "sofdec/mwsfd/library.h"
#include "sofdec/mwsfd/sfx.h"
#include "sofdec/sfd/track.h"
#include "sofdec/sfx/sfx.h"
#include "sofdec/sud.h"
#include "sofdec/mwsfd/sfx/text.inc"

#define ADDINF_CHANNEL 2 // the private channel of the information
// MPEG-2's chroma formats
#define CHROMA_420 1
#define CHROMA_422 2
#define CHROMA_444 3

static int mwsfsfx_movie_compo_mode(MwsfdHandle *ply, MwsfdFrmObj *frame)
{
    int entry = frame->movie % MWSFD_HEADERS;
    if (ply->headers[entry].used != 1) {
        return SFX_COMPO_OPAQUE;
    }
    return ply->headers[entry].compo_mode;
}

static void mwsfsfx_set_plane(SfxFramePlane *plane, unsigned char *address,
                              int pitch, int height)
{
    plane->address = address;
    plane->pitch = pitch;
    plane->height = height;
}

// @hack spelling: the three helpers below set a result variable before the
// switch and return it once. each case could return its own value
static int mwsfsfx_pstruct(int pstruct)
{
    int value = SFD_FRAME_PICTURE;
    switch (pstruct) {
    case SFD_TOP_FIELD:
        value = SFD_TOP_FIELD;
        break;
    case SFD_BOTTOM_FIELD:
        value = SFD_BOTTOM_FIELD;
        break;
    case SFD_FRAME_PICTURE:
        value = SFD_FRAME_PICTURE;
        break;
    default:
        mwsfd_error(PSTRUCT_INVALID_TEXT);
        break;
    }
    return value;
}

static int mwsfsfx_chroma_format(int format)
{
    int value = CHROMA_420;
    switch (format) {
    case CHROMA_420:
        value = CHROMA_420;
        break;
    case CHROMA_422:
        value = CHROMA_422;
        break;
    case CHROMA_444:
        value = CHROMA_444;
        break;
    default:
        mwsfd_error(CHROMA_FORMAT_INVALID_TEXT);
        break;
    }
    return value;
}

static int mwsfsfx_chromapos(int pos)
{
    int value = 1;
    switch (pos) {
    case 0:
        value = 0;
        break;
    case 1:
        value = 1;
        break;
    default:
        mwsfd_error(CHROMAPOS_INVALID_TEXT);
        break;
    }
    return value;
}

void mwsfd_forward_error(void *object, const char *message)
{
    mwsfd_error(message);
}

int mwsfsfx_work_size(int width, int height)
{
    return SFX_WORK_SIZE(width);
}

SfxHandle *mwsfsfx_create(unsigned char *work, int size, int width, int height)
{
    return sfx_create_handle(work, size, width, height);
}

void mwsfsfx_destroy(SfxHandle *sfx)
{
    sfx_destroy_handle(sfx);
}

void mwsfsfx_set_compo_mode(MwsfdHandle *ply, int mode)
{
    sfx_set_compo(ply->sfx, mode);
}

int mwsfsfx_uses_addinf(MwsfdCrePrm *cprm)
{
    if (cprm->compo_mode == SFX_COMPO_AUTO ||
        cprm->compo_mode == SFX_COMPO_UPPER_HALF) {
        return 1;
    }
    return 0;
}

SJ_OBJ *mwsfsfx_create_addinf_sj(MwsfdHandle *ply)
{
    SJ_OBJ *sj;
    if (mwsfsfx_uses_addinf(&ply->cprm) != 1) {
        return NULL;
    }
    sj = SJRBF_Create(ply->addinf_buffer, ply->addinf_size, 0);
    if (sj == NULL) {
        mwsfd_error(ADDINF_SJ_FAILED_TEXT);
        mwPlyDestroy(ply);
        // @bug memory: null also means no ring is needed. mwPlyCreateSofdec
        // returns the destroyed player as active, installs its header callback
        // on every other player's SFD handle and leaves the server to
        // dereference its null handle
        return NULL;
    }
    return sj;
}

void mwsfsfx_destroy_addinf_sj(MwsfdHandle *ply)
{
    if (ply->addinf_sj != NULL) {
        ply->addinf_sj->vtbl->Destroy(ply->addinf_sj);
    }
}

int mwsfsfx_attach_addinf_sj(MwsfdHandle *ply)
{
    SJ_OBJ *sj;
    struct SfdHandle *sfd;
    if (ply->cprm.ftype == MWSFD_FTYPE_MPV) {
        return 0;
    }
    sj = ply->addinf_sj;
    if (sj == NULL) {
        return 0;
    }
    sfd = ply->sfd;
    if (sfd_set_output_sj(sfd, ADDINF_CHANNEL, sj, NULL) != 0) {
        return -1;
    }
    return 0;
}

void mwsfsfx_reset_addinf(MwsfdHandle *ply)
{
    ply->addinf_read = 0;
    ply->additional_info.data = NULL;
    ply->additional_info.len = 0;
    ply->addinf_movie = -1;
}

void mwsfsfx_reset_addinf_sj(MwsfdHandle *ply)
{
    SJ_OBJ *sj = ply->addinf_sj;
    if (sj != NULL) {
        sj->vtbl->Reset(sj);
    }
}

// give SFX its block of the information, or none
static void mwsfsfx_set_sfxinf(MwsfdHandle *ply)
{
    SJCK info, found;
    SfxHandle *sfx = ply->sfx;
    if (ply->additional_info.data == NULL) {
        sfx_set_info(sfx, NULL, 0);
        return;
    }
    info.data = ply->additional_info.data;
    info.len = ply->additional_info.len;
    if (SJ_SearchTag(&info, SFX_TAG_TEXT, SFX_END_TAG_TEXT, &found) == NULL) {
        sfx_set_info(sfx, NULL, 0);
        return;
    }
    sfx_set_info(sfx, found.data, found.len);
}

// undo mwsfsfx_attach_addinf_sj. it returns 0, or -1 when SFD refuses
int mwsfsfx_detach_addinf_sj(MwsfdHandle *ply)
{
    if (ply->cprm.ftype == MWSFD_FTYPE_MPV) {
        return 0;
    }
    if (ply->addinf_sj == NULL) {
        return 0;
    }
    if (sfd_set_output_sj(ply->sfd, ADDINF_CHANNEL, NULL, NULL) != 0) {
        return -1;
    }
    return 0;
}

void mwsfsfx_init(void)
{
    sfx_init_library();
    sfx_set_error_func(mwsfd_forward_error, NULL);
}

static void mwsfsfx_set_frame_compo_mode(MwsfdHandle *ply, MwsfdFrmObj *frame)
{
    int mode = ply->compo_mode;
    if (mode == SFX_COMPO_AUTO) {
        mode = mwsfsfx_movie_compo_mode(ply, frame);
        // @hack redundant: mwsfsfx_movie_compo_mode never returns -1. the
        // fallback to SFX_COMPO_OPAQUE is unreachable, so a single store to
        // compo_mode_now would suffice
        if (mode != -1) {
            ply->compo_mode_now = mode;
        } else {
            ply->compo_mode_now = SFX_COMPO_OPAQUE;
        }
        mode = ply->compo_mode_now;
    }
    sfx_set_compo(ply->sfx, mode);
}

// return 1 to select SFX_TABLE_USER. use the C flag from the frame's SUDPS
// block if present, otherwise use the movie header
int mwsfsfx_uses_user_table(MwsfdHandle *ply, MwsfdFrmObj *frame)
{
    int user_table;
    int entry = frame->movie % MWSFD_HEADERS;
    // @hack spelling: both arms store the header result in user_table, then a
    // SUDPS block overwrites it. the alternative returns the SUDPS answer first
    // and the header test after it
    if (ply->headers[entry].used == 1 && ply->headers[entry].user_table == 1) {
        user_table = 1;
    } else {
        user_table = 0;
    }
    if (frame->sudps != NULL) {
        user_table = sud_has_flag_c(frame->sudps, frame->sudps_size) == 1;
    }
    return user_table;
}

static void mwsfsfx_set_planes(MwsfdFrmObj *frame, SfxFrame *sfx_frame)
{
    MwsfdPicturePlanes picture;
    int width = frame->width;
    int height = frame->height;
    sfx_frame->width = width;
    sfx_frame->height = height;
    if (frame->buffer_format != SFD_BUFFER_PLANAR) {
        mwsfsfx_set_plane(&sfx_frame->planes[0], frame->image, width, height);
        return;
    }
    mwsffrm_picture_planes(frame->image, width, height, &picture);
    mwsfsfx_set_plane(&sfx_frame->planes[0], picture.planes[0],
                      picture.pitches[0], height);
    mwsfsfx_set_plane(&sfx_frame->planes[1], picture.planes[1],
                      picture.pitches[1], height / 2);
    mwsfsfx_set_plane(&sfx_frame->planes[2], picture.planes[2],
                      picture.pitches[2], height / 2);
}

static void mwsfsfx_set_format(MwsfdHandle *ply, SfxFrame *sfx_frame)
{
    sfx_frame->pstruct = mwsfsfx_pstruct(ply->format.pstruct);
    sfx_frame->chroma_format = mwsfsfx_chroma_format(ply->format.chroma_format);
    sfx_frame->progressive = ply->format.progressive;
    sfx_frame->unk_6c = ply->format.unk_c;
    sfx_frame->unk_70 = ply->format.unk_10;
    sfx_frame->chromapos[0] = mwsfsfx_chromapos(ply->format.chromapos[0]);
    sfx_frame->chromapos[1] = mwsfsfx_chromapos(ply->format.chromapos[1]);
}

void MWSFSFX_SetOutBufSize(MwsfdHandle *ply, int pitch, int height)
{
    SfxHandle *sfx;
    if (mwsfd_handle_used(ply) != 1) {
        mwsfd_error(OUT_SIZE_HANDLE_INVALID_TEXT);
        return;
    }
    sfx = ply->sfx;
    sfx_set_out_size(sfx, pitch, height);
    sfx_set_unk_10(sfx, 0);
}

static void mwsfsfx_read_addinf(MwsfdHandle *ply)
{
    SJCK found, chunk, taken;
    SJ_OBJ *sj = ply->addinf_sj;
    int size = sj->vtbl->GetNumData(sj, SJ_LIN_DATA);
    // @hack spelling: all four paths set addinf_read. one store before the
    // first test could cover them
    if (size == 0) {
        ply->addinf_read = 1;
        ply->additional_info.data = NULL;
        ply->additional_info.len = 0;
        return;
    }
    // nothing takes data from the ring before it is emptied, so its data starts
    // at its buffer's first byte
    chunk.data = ply->addinf_buffer;
    chunk.len = size;
    if (SJ_SearchTag(&chunk, ADDITIONAL_INFO_TAG_TEXT,
                     ADDITIONAL_INFO_END_TAG_TEXT, &found) == NULL) {
        ply->addinf_read = 1;
        ply->additional_info.data = NULL;
        ply->additional_info.len = 0;
    } else if (ply->addinf_copy != NULL) {
        memcpy(ply->addinf_copy, found.data, found.len);
        ply->additional_info.data = ply->addinf_copy;
        ply->additional_info.len = found.len;
        ply->addinf_read = 1;
        sj->vtbl->GetChunk(sj, SJ_LIN_DATA, INT_MAX, &taken);
        sj->vtbl->PutChunk(sj, SJ_LIN_FREE, &taken);
        sj->vtbl->Reset(sj);
    } else {
        ply->additional_info.data = found.data;
        ply->additional_info.len = found.len;
        ply->addinf_read = 1;
        mwsfsfx_detach_addinf_sj(ply);
    }
}

void mwsfsfx_set_picture(MwsfdHandle *ply, MwsfdFrmObj *frame,
                         SfxFrame *sfx_frame)
{
    int format;
    switch (frame->buffer_format) {
    case 1:
        format = 1;
        break;
    case 2:
        format = 2;
        break;
    case SFD_BUFFER_PLANAR:
        format = SFD_BUFFER_PLANAR;
        break;
    default:
        mwsfd_error(BUFFER_FORMAT_INVALID_TEXT);
        format = SFD_BUFFER_PLANAR;
        break;
    }
    sfx_frame->buffer_format = format;
    mwsfsfx_set_planes(frame, sfx_frame);
    sfx_frame->movie_frame = frame->movie_frame;
    {
        unsigned char *info;
        int info_size;
        sfx_get_info(ply->sfx, &info, &info_size);
        sfx_frame->sfx_info.data = info;
        sfx_frame->sfx_info.len = info_size;
    }
    sfx_frame->unk_58 = 0;
    sfx_frame->unk_5c = 0;
    mwsfsfx_set_format(ply, sfx_frame);
    sfx_frame->sudps = frame->sudps;
    sfx_frame->sudps_size = frame->sudps_size;
    sfx_frame->user_table = mwsfsfx_uses_user_table(ply, frame);
    sfx_frame->compo = mwsfsfx_movie_compo_mode(ply, frame);
    mwsfsfx_set_frame_compo_mode(ply, frame);
}

void mwsfsfx_update_addinf(MwsfdHandle *ply)
{
    if (ply->addinf_sj != NULL) {
        mwsfsfx_read_addinf(ply);
        mwsfsfx_set_sfxinf(ply);
    }
}
