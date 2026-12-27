// decoder handles, shared tables and library defaults

#include <stddef.h>
#include <string.h>
#include "sofdec/mpv/header.h"
#include "sofdec/mpv/macroblock.h"
#include "sofdec/mpv/mpv.h"
#include "sofdec/sfd/error.h"
#include "sofdec/sfd/frame.h"
#include "sofdec/uty.h"
#include "sofdec/mpv/handle/text.inc"
#include "sofdec/mpv/handle/values.inc"

// extra clamp entries on either side of the byte range
#define CLAMP_MARGIN 0x180
#define CLAMP_TABLE_SIZE (CLAMP_MARGIN + 256 + CLAMP_MARGIN)
// shared decoder state, VLC tables and clamp table
#define TABLES_SIZE                                                            \
    (sizeof(MpvSharedWork) + MPVVLC_WORK_SIZE + CLAMP_TABLE_SIZE)

// last handle checked, unused
static MpvHandle *mpv_last_checked;
static int mpv_handle_count;
static MpvHandle *mpv_handles;

static __inline int mpv_init_check(void)
{
    if (MPVVLC_IsVlcSizErr() != 0) {
        return MPVERR_SetCode(NULL, MPV_ERR_VLC_SIZE);
    }
    if (mpv_check_version(MPV_VERSION_NUMBER_TEXT, MPV_OBJECT_SIZE,
                          MPV_PICTURE_SIZE) != 0) {
        return MPVERR_SetCode(NULL, MPV_ERR_VERSION);
    }
    return 0;
}

// library, compiler and SDK versions
const char mpv_version_text[77] = {
#include "sofdec/mpv/handle/mpv_version_text.inc"
};

// default options followed by one unused word
const int mpv_initial_params[MPV_CONDITIONS + 1] = {
#include "sofdec/mpv/handle/mpv_initial_params.inc"
};

const int mpvlib_siz_mpvwork = MPVWORK_SIZE;
const int mpvlib_siz_mpvobj = MPV_OBJECT_SIZE;
const int mpvlib_siz_mpvixa = TABLES_SIZE;

const int unread_3e7c18 = UNREAD_WORD;

const char *mpv_version = NULL;

// inherited by each new handle
int mpv_default_params[MPV_CONDITIONS] = {0};

unsigned char *mpv_handles_end = NULL;
unsigned char *mpv_shared_tables = NULL; // TABLES_SIZE bytes

// indexed by sample + CLAMP_MARGIN
unsigned char mpv_clamp_table[CLAMP_TABLE_SIZE];

unsigned char *mpv_clamp; // points to sample zero

static void mpv_handle_set_pointers(MpvHandle *mpv)
{
    MpvSharedWork *shared = (MpvSharedWork *)mpv_shared_tables;
    MpvReconstruction *reconstruct = &mpv->reconstruct;
    mpv->code_tables[0] = mpv_first_coefficient_codes;
    mpv->code_tables[1] = mpv_coefficient_codes_11 - MPV_CODES_11_BELOW;
    mpv->code_tables[2] = mpv_coefficient_codes_13 - MPV_CODES_13_14_BELOW;
    mpv->code_tables[3] = mpv_coefficient_codes_14 - MPV_CODES_13_14_BELOW;
    mpv->code_tables[4] = mpv_coefficient_codes_15;
    mpv->code_tables[5] = mpv_coefficient_codes_16;
    mpv->code_tables[6] = mpv_coefficient_codes_17;
    mpv->prefix_lengths = shared->prefix_lengths;
    mpv->shared_codes = shared->codes;
    mpv->dc_masks = (short *)shared->dc_size_masks;
    mpv->clamp = mpv_clamp;
    reconstruct->clamp = mpv->clamp;
    reconstruct->residual = mpv->residual[0];
    reconstruct->prediction = mpv->predictions[0];
    reconstruct->backward_prediction =
        reconstruct->prediction + MPV_BLOCKS * MPV_COEFFICIENTS;
    mpv->block_samples[0] = mpv->residual[2];
    mpv->block_samples[1] = mpv->residual[3];
    mpv->block_samples[2] = mpv->residual[4];
    mpv->block_samples[3] = mpv->residual[5];
    mpv->block_samples[4] = mpv->residual[0];
    mpv->block_samples[5] = mpv->residual[1];
}

static void mpv_picture_init(MpvPicture *picture)
{
    int i;
    for (i = 0; i < 1; i++) {
        picture->words[i] = 0;
    }
    picture->width = 0;
    picture->height = 0;
    picture->mb_width = 0;
    picture->mb_height = 0;
    picture->frame_rate = 0;
    picture->temporal_reference = 0;
    picture->coding_type = 0;
    picture->drop = 0;
    picture->hours = 0;
    picture->minutes = 0;
    picture->seconds = 0;
    picture->pictures = 0;
    picture->groups = 0;
    picture->sequences = 0;
    picture->pstruct = SFD_FRAME_PICTURE;
    picture->chroma_format = 1;
    picture->chromapos[0] = 1;
    picture->chromapos[1] = 1;
    picture->bit_rate = 0;
    picture->vbv_size = 0;
    picture->unk_50 = -1;
    picture->unk_52 = -1;
    picture->shown = 0;
    picture->progressive = -1;
    picture->unk_56 = -1;
    picture->unk_57 = -1;
    picture->second_field = 0;
    picture->aspect_ratio = 1;
    picture->constrained = 0;
    picture->unk_5b = 0;
    picture->unk_5c = 0;
    picture->unk_5d = 0xff;
    picture->unk_5e = -1;
    picture->unk_5f = -1;
    picture->unk_60 = -1;
    picture->unk_61 = 0;
    picture->unk_62 = 0xff;
    picture->unk_63 = 0xff;
    picture->unk_64 = 0xff;
    picture->display_order = 0;
}

void MPV_GetDctCnt(MpvHandle *mpv, int *first, int *second)
{
    *first = mpv->idct.counts[0];
    *second = mpv->idct.counts[1];
}

__inline int MPVLIB_CheckHn(MpvHandle *mpv)
{
    mpv_last_checked = mpv;
    if (mpv == NULL) {
        return -1;
    }
    if (mpv->state != MPV_STAT_USED) {
        return -1;
    }
    return 0;
}

// initialize the clamp table and optionally copy it to the work buffer
static void mpv_clamp_init(unsigned char *copy)
{
    unsigned char *p;
    int i;
    memset(mpv_clamp_table, 0, CLAMP_MARGIN);
    p = &mpv_clamp_table[CLAMP_MARGIN];
    for (i = 0; i < 256; i++) {
        *p++ = i;
    }
    memset(p, 0xff, CLAMP_MARGIN);
    mpv_clamp = &mpv_clamp_table[CLAMP_MARGIN];
    if (copy != NULL) {
        mpv_words_copy((int *)copy, (int *)mpv_clamp_table,
                       sizeof(mpv_clamp_table) / sizeof(int));
        mpv_clamp = copy + CLAMP_MARGIN;
    }
}

static void mpv_set_work(int count, unsigned char *work)
{
    MpvHandle *handles =
        (MpvHandle *)(((unsigned int)work + MPV_WORK_ALIGNMENT - 1) &
                      ~(MPV_WORK_ALIGNMENT - 1));
    unsigned char *handles_end;
    UTY_MemsetDword(handles, 0, (count + 1) * MPV_WORK_PAGE / sizeof(int));
    handles_end = (unsigned char *)(handles + count);
    mpv_words_copy(mpv_default_params, mpv_initial_params, MPV_CONDITIONS);
    mpv_handles_end = handles_end;
    mpv_handles = handles;
    // the tables fit in the cleared buffer because handles occupy less than a
    // page each
    mpv_shared_tables = handles_end + MPV_WORK_PAGE - TABLES_SIZE;
    mpv_handle_count = count;
}

void MPV_Finish(void)
{
    mpv_finish_enter();
    mpv_finish_leave();
}

static MpvHandle *mpv_handle_init(MpvHandle *mpv)
{
    MpvIdctWork *idct;
    int level;
    mpv_handle_set_pointers(mpv);
    mpv->unk_18c = 0;
    mpv_words_copy(mpv->params, mpv_default_params, MPV_CONDITIONS);
    SFLIB_InitErrInf(&mpv->error);
    mpv_reset_blocks(mpv);
    idct = &mpv->idct;
    mpv_idct_work_clear(idct);
    idct->scratch = mpv->idct_scratch;
    idct->coefficients = mpv->coefficients[0];
    idct->blocks = mpv->block_samples;
    mpv_picture_init(&mpv->picture);
    mpv->missed_delimiter = 0;
    mpv->missed_delimiters = 0;
    mpv->mpeg = 0;
    mpv->code_tag[0] = 0;
    mpv->code_tag[1] = 0;
    mpv->code_tag[2] = 0;
    mpv->dc_precise = 0;
    mpv->countdown = mpv->params[MPV_COND_COUNTDOWN];
    for (level = 0; level < MPV_LEVELS; level++) {
        mpv_set_user_data_sj(mpv, level, NULL, NULL, NULL);
    }
    mpv_set_picture_user_buffer(mpv, NULL, 0);
    mpv->stop = 0;
    mpv->state = MPV_STAT_USED;
    return mpv;
}

int MPV_Destroy(MpvHandle *mpv)
{
    if (MPVLIB_CheckHn(mpv) != 0) {
        return MPVERR_SetCode(NULL, MPV_ERR_DESTROY);
    }
    mpv_destroy_hook(mpv);
    mpv->state = MPV_STAT_FREE;
    return 0;
}

int MPV_SetCond(MpvHandle *mpv, int id, int value)
{
    int *params;
    if (id == MPV_COND_COUNTDOWN_FUNC && value == 0) {
        value = (int)mpv_callback_default;
    }
    if (mpv == NULL) {
        MpvHandle *handle = mpv_handles;
        int i;
        for (i = 0; i < mpv_handle_count; i++, handle++) {
            if (handle->state == MPV_STAT_USED) {
                handle->params[id] = value;
            }
        }
        params = mpv_default_params;
    } else {
        if (MPVLIB_CheckHn(mpv) != 0) {
            return MPVERR_SetCode(NULL, MPV_ERR_SET_COND);
        }
        params = mpv->params;
    }
    params[id] = value;
    mpv_param_hook(mpv, id, value);
    return 0;
}

int mpv_get_cond(MpvHandle *mpv, int id, int *value)
{
    int *params;
    if (mpv == NULL) {
        params = mpv_default_params;
    } else {
        if (MPVLIB_CheckHn(mpv) != 0) {
            return MPVERR_SetCode(NULL, MPV_ERR_GET_COND);
        }
        params = mpv->params;
    }
    *value = params[id];
    return 0;
}

int MPV_Init(int count, unsigned char *work)
{
    unsigned char *shared;
    int result;
    int i;
    mpv_version = mpv_version_text;
    result = mpv_init_check();
    if (result != 0) {
        if (result == MPV_ERR_SECTION_ORDER) {
            return result;
        }
        for (;;) {
        }
    }
    mpv_set_work(count, work);
    shared = mpv_shared_tables;
    MPVERR_Init();
    mpv_reconstruct_init();
    mpv_init_enter();
    mpv_tables_init(shared + sizeof(MpvSharedWork), shared);
    mpv_shared_init_tables((MpvSharedWork *)shared);
    mpv_predictors_init();
    mpv_predictors_copy_init();
    mpv_shared_init_transform((MpvSharedWork *)shared);
    mpv_clamp_init(shared + sizeof(MpvSharedWork) + MPVVLC_WORK_SIZE);
    for (i = 0; i < mpv_handle_count; i++) {
        mpv_handles[i].state = MPV_STAT_FREE;
    }
    mpv_init_leave();
    return 0;
}

MpvHandle *MPV_Create(void)
{
    MpvHandle *mpv = mpv_handles;
    int i;
    for (i = 0; i < mpv_handle_count; i++, mpv++) {
        if (mpv->state == MPV_STAT_FREE) {
            mpv = mpv_handle_init(mpv);
            mpv->create_hook_result = mpv_create_hook(mpv);
            return mpv;
        }
    }
    return NULL;
}
