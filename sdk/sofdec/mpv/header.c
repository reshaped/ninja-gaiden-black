// MPEG-1 headers, user data and slice dispatch

#include <limits.h>
#include <sj.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "sofdec/mpv/header.h"
#include "sofdec/mpv/macroblock.h"
#include "sofdec/mpv/mpv.h"
#include "sofdec/sfd/error.h"
#include "sofdec/sfd/frame.h"
#include "sofdec/uty.h"
#include "sofdec/mpv/header/text.inc"

// one extra-information flag and its payload byte
#define EXTRA_BITS 9
// includes the reserved coding type zero
#define PICTURE_TYPES (SFD_PICTURE_D + 1)
// reconstruction modes. MPV_COND_RECONSTRUCT selects one of two intra rows
#define ROW_INTRA 0
#define ROW_FORWARD 2
#define ROW_BACKWARD 3
#define ROW_SKIPPED 4
#define ROW_BIDIRECTIONAL 5
#define ROWS 6
#define LAYOUT_PLANAR 0 // all other formats use layout 1
#define LAYOUTS 2

const MpvSliceFunc mpv_slice_decoders[PICTURE_TYPES] = {
    NULL,
    mpv_decode_intra_slice,
    mpv_decode_predicted_slice,
    mpv_decode_bidirectional_slice,
    (MpvSliceFunc)mpv_decode_d_slice,
};

MpvMacroblockFunc mpv_reconstruct_table[ROWS][LAYOUTS][PICTURE_TYPES] = {0};

signed char *mpv_scan;

unsigned char *mpv_default_intra_matrix;

void mpv_init_enter(void)
{
}

void mpv_init_leave(void)
{
}

void mpv_finish_enter(void)
{
}

void mpv_finish_leave(void)
{
}

void mpv_reconstruct_init(void)
{
    int layout;
    int type;
    for (layout = 0; layout < LAYOUTS; layout++) {
        for (type = 0; type < PICTURE_TYPES; type++) {
            mpv_reconstruct_table[ROW_SKIPPED][layout][type] = NULL;
        }
    }
    memset(mpv_reconstruct_table[ROW_INTRA], 0,
           sizeof(mpv_reconstruct_table[0]) * 2);
    for (layout = 0; layout < LAYOUTS; layout++) {
        for (type = 0; type < PICTURE_TYPES; type++) {
            mpv_reconstruct_table[ROW_FORWARD][layout][type] = NULL;
        }
    }
    for (layout = 0; layout < LAYOUTS; layout++) {
        for (type = 0; type < PICTURE_TYPES; type++) {
            mpv_reconstruct_table[ROW_BACKWARD][layout][type] = NULL;
        }
    }
    for (layout = 0; layout < LAYOUTS; layout++) {
        for (type = 0; type < PICTURE_TYPES; type++) {
            mpv_reconstruct_table[ROW_BIDIRECTIONAL][layout][type] = NULL;
        }
    }
    mpv_reconstruct_table[ROW_SKIPPED][LAYOUT_PLANAR][SFD_PICTURE_I] =
        (MpvMacroblockFunc)mpv_skip_by_copy;
    mpv_reconstruct_table[ROW_SKIPPED][LAYOUT_PLANAR][SFD_PICTURE_P] =
        (MpvMacroblockFunc)mpv_skip_by_copy;
    mpv_reconstruct_table[ROW_INTRA][LAYOUT_PLANAR][SFD_PICTURE_I] =
        mpv_reconstruct_intra;
    mpv_reconstruct_table[ROW_INTRA][LAYOUT_PLANAR][SFD_PICTURE_P] =
        mpv_reconstruct_intra;
    mpv_reconstruct_table[ROW_INTRA][LAYOUT_PLANAR][SFD_PICTURE_B] =
        mpv_reconstruct_intra;
    mpv_reconstruct_table[ROW_INTRA][LAYOUT_PLANAR][SFD_PICTURE_D] =
        mpv_reconstruct_intra;
    mpv_reconstruct_table[ROW_INTRA + 1][LAYOUT_PLANAR][SFD_PICTURE_I] =
        mpv_reconstruct_intra;
    mpv_reconstruct_table[ROW_INTRA + 1][LAYOUT_PLANAR][SFD_PICTURE_P] =
        mpv_reconstruct_intra;
    mpv_reconstruct_table[ROW_INTRA + 1][LAYOUT_PLANAR][SFD_PICTURE_B] =
        mpv_reconstruct_intra;
    mpv_reconstruct_table[ROW_INTRA + 1][LAYOUT_PLANAR][SFD_PICTURE_D] =
        mpv_reconstruct_intra;
    mpv_reconstruct_table[ROW_SKIPPED][LAYOUT_PLANAR][SFD_PICTURE_B] =
        (MpvMacroblockFunc)mpv_skip_by_last_prediction;
    mpv_reconstruct_table[ROW_FORWARD][LAYOUT_PLANAR][SFD_PICTURE_P] =
        mpv_reconstruct_forward;
    mpv_reconstruct_table[ROW_FORWARD][LAYOUT_PLANAR][SFD_PICTURE_B] =
        mpv_reconstruct_forward;
    mpv_reconstruct_table[ROW_BACKWARD][LAYOUT_PLANAR][SFD_PICTURE_B] =
        mpv_reconstruct_backward;
    mpv_reconstruct_table[ROW_BIDIRECTIONAL][LAYOUT_PLANAR][SFD_PICTURE_B] =
        mpv_reconstruct_bidirectional;
}

void mpv_set_user_data_sj(MpvHandle *mpv, int level, SJ_OBJ *sj,
                          MpvUserDataFunc func, void *object)
{
    MpvUserDataOutput *output = &mpv->user_data[level];
    output->sj = sj;
    output->func = func;
    output->object = object;
}

void mpv_set_picture_user_buffer(MpvHandle *mpv, unsigned char *buffer,
                                 int size)
{
    mpv->buffer = buffer;
    mpv->buffer_size = size;
    mpv->buffer_used = 0;
}

void mpv_get_picture_user_data(MpvHandle *mpv, unsigned char **buffer,
                               int *size)
{
    if (buffer != NULL) {
        *buffer = mpv->buffer;
    }
    if (size != NULL) {
        *size = mpv->buffer_used;
    }
}

// MPEG-2 has an extension immediately after the first sequence header. return
// zero until the next start code is available
static int mpv_detect_mpeg(MpvHandle *mpv, SJCK *chunk)
{
    unsigned char *p;
    int kind;
    if (mpv->mpeg != 0) {
        return mpv->mpeg;
    }
    p = MPV_SearchDelim(chunk->data, chunk->len, MPV_DELIM_SEQUENCE);
    if (p != NULL) {
        p += MPV_START_CODE_BYTES;
        p = MPV_SearchDelim(p, chunk->len - (p - chunk->data), MPV_DELIM_ALL);
        if (p != NULL) {
            kind = MPV_CheckDelim(p);
            if (kind & MPV_DELIM_EXTENSION) {
                mpv->mpeg = MPV_MPEG_2;
            } else if (kind != 0) {
                mpv->mpeg = MPV_MPEG_1;
            }
        }
    }
    return mpv->mpeg;
}

// group time code fields from low to high. a marker bit follows seconds
#define TIME_CODE_BITS 25
#define TIME_PICTURES_BITS 6
#define TIME_SECONDS_BITS 6
#define TIME_MINUTES_BITS 6
#define TIME_HOURS_BITS 5
#define LOW_BITS(n) ((1 << (n)) - 1)

static int mpv_read_gop(MpvHandle *mpv, SJ_OBJ *sj)
{
    MpvPicture *picture = &mpv->picture;
    unsigned int cache;
    unsigned int next;
    int position;
    char *p;
    unsigned int code;
    unsigned int time;
    mpv->user_data_level = MPV_LEVEL_GROUP;
    picture->groups++;
    mpv->reference_pictures = 0;
    mpv->other_pictures = 0;
    picture->display_order = 0;
    sj->vtbl->GetChunk(sj, SJ_LIN_DATA, INT_MAX, &mpv->chunk);
    MPV_BITS_START(mpv->chunk.data);
    MPV_GET_WORD(code);
    MPV_GET_BITS(time, TIME_CODE_BITS);
    picture->pictures = time & LOW_BITS(TIME_PICTURES_BITS);
    time >>= TIME_PICTURES_BITS;
    picture->seconds = time & LOW_BITS(TIME_SECONDS_BITS);
    time >>= TIME_SECONDS_BITS + 1;
    picture->minutes = time & LOW_BITS(TIME_MINUTES_BITS);
    time >>= TIME_MINUTES_BITS;
    picture->hours = time & LOW_BITS(TIME_HOURS_BITS);
    time >>= TIME_HOURS_BITS;
    picture->drop = time;
    MPV_GET_BIT(mpv->closed_gop);
    MPV_GET_BIT(mpv->broken_link);
    mpv_sj_consume(sj, &mpv->chunk, MPV_BYTES_USED(mpv->chunk.data, position));
    return 0;
}

// motion code width including sign, before the residual
#define MOTION_BITS 5
#define GET_MOTION_CODE(motion)                                                \
    do {                                                                       \
        MPV_GET_BIT((motion)->code.full_pel);                                  \
        MPV_GET_BITS(code, 3);                                                 \
        code--;                                                                \
        (motion)->code.shift = 32 - MOTION_BITS - code;                        \
        (motion)->code.r_size = code;                                          \
        (motion)->code.f = 1 << code;                                          \
    } while (0)

// select slice and reconstruction functions from the picture header
static int mpv_read_picture(MpvHandle *mpv, SJ_OBJ *sj)
{
    MpvPicture *picture = &mpv->picture;
    unsigned int cache;
    unsigned int next;
    int position;
    char *p;
    unsigned int code;
    int type;
    int layout;
    mpv->user_data_level = MPV_LEVEL_PICTURE;
    sj->vtbl->GetChunk(sj, SJ_LIN_DATA, INT_MAX, &mpv->chunk);
    MPV_BITS_START(mpv->chunk.data);
    MPV_GET_WORD(code);
    MPV_GET_BITS(picture->temporal_reference, 10);
    MPV_GET_BITS(code, 3);
    picture->coding_type = code;
    MPV_GET_BITS(mpv->vbv_delay, 16);
    type = picture->coding_type;
    if (type == SFD_PICTURE_I || type == SFD_PICTURE_P) {
        mpv->reference_pictures++;
        mpv->other_pictures = 0;
        picture->display_order = mpv->reference_pictures << 16;
    } else {
        mpv->other_pictures++;
        picture->display_order =
            ((mpv->reference_pictures - 1) << 16) | mpv->other_pictures;
    }
    if (type == SFD_PICTURE_P || type == SFD_PICTURE_B) {
        GET_MOTION_CODE(&mpv->motion[0]);
        if (type == SFD_PICTURE_B) {
            GET_MOTION_CODE(&mpv->motion[1]);
        }
    }
    // @bug memory: nonplanar layouts leave the reconstruction callback null
    layout = mpv->params[MPV_COND_BUFFER_FORMAT] != SFD_BUFFER_PLANAR;
    // @bug memory: coding type zero selects a null slice decoder. types 5
    // through 7 index past the table
    mpv->decode_slice = mpv_slice_decoders[type];
    mpv->reconstruct_skipped = mpv_reconstruct_table[ROW_SKIPPED][layout][type];
    mpv->reconstruct_intra =
        mpv_reconstruct_table[mpv->params[MPV_COND_RECONSTRUCT]][layout][type];
    mpv->reconstruct_predicted[MPV_PREDICTED_INDEX(MPVVLC_MB_BACKWARD)] =
        mpv_reconstruct_table[ROW_BACKWARD][layout][type];
    mpv->reconstruct_predicted[MPV_PREDICTED_INDEX(MPVVLC_MB_FORWARD)] =
        mpv_reconstruct_table[ROW_FORWARD][layout][type];
    mpv->reconstruct_predicted[MPV_PREDICTED_INDEX(MPVVLC_MB_BACKWARD |
                                                   MPVVLC_MB_FORWARD)] =
        mpv_reconstruct_table[ROW_BIDIRECTIONAL][layout][type];
    mpv->reconstruct_predicted[0] =
        mpv->reconstruct_predicted[MPV_PREDICTED_INDEX(MPVVLC_MB_FORWARD)];
    while ((int)cache < 0) {
        MPV_SKIP_BITS(EXTRA_BITS);
        if (mpv->chunk.len <= MPV_BYTES_USED(mpv->chunk.data, position)) {
            // @bug logic: neither SJ line gets this chunk back. the ring loses
            // that capacity until reset
            return MPV_END_OF_INPUT;
        }
    }
    MPV_SKIP_BITS(1);
    mpv_sj_consume(sj, &mpv->chunk, MPV_BYTES_USED(mpv->chunk.data, position));
    return 0;
}

// SJ tags store one numeric field for precision or three for the code tag
#define TAG_NAME_BYTES 7
#define TAG_HEAD_BYTES 0x10 // bytes before the numeric fields
#define TAG_NUMBER_BYTES 8
#define DC_PRECISE 3 // full-precision DC

// return -1 for sequence code tags 8 and 9
static int mpv_read_sequence_tags(MpvHandle *mpv, unsigned char *data, int size)
{
    int result = 0;
    int i;
    data += MPV_START_CODE_BYTES;
    size -= MPV_START_CODE_BYTES;
    // @bug memory: parsing a truncated tag can read beyond the SJ chunk
    for (i = 0; i < size; i++) {
        if (strncmp((char *)&data[i], PRECISION_TAG_TEXT, TAG_NAME_BYTES) ==
            0) {
            mpv->dc_precise =
                atoi((char *)&data[i + TAG_HEAD_BYTES]) != 0 ? DC_PRECISE : 0;
        }
        if (strncmp((char *)&data[i], CODE_TAG_TEXT, TAG_NAME_BYTES) == 0) {
            mpv->code_tag[0] = atoi((char *)&data[i + TAG_HEAD_BYTES]);
            mpv->code_tag[1] =
                atoi((char *)&data[i + TAG_HEAD_BYTES + TAG_NUMBER_BYTES]);
            mpv->code_tag[2] =
                atoi((char *)&data[i + TAG_HEAD_BYTES + 2 * TAG_NUMBER_BYTES]);
        }
        if (MPV_CheckDelim(&data[i]) != 0) {
            break;
        }
    }
    if (mpv->code_tag[0] == 8) {
        result = -1;
    }
    if (mpv->code_tag[0] == 9) {
        result = -1;
    }
    return result;
}

int mpv_sj_find_start(SJ_OBJ *sj)
{
    SJCK chunk;
    unsigned char *found = NULL;
    int kind;
    sj->vtbl->GetChunk(sj, SJ_LIN_DATA, INT_MAX, &chunk);
    while (chunk.len >= MPV_START_CODE_BYTES) {
        found = MPV_SearchDelim(chunk.data, chunk.len, MPV_DELIM_ALL);
        if (found != NULL) {
            break;
        }
        mpv_sj_consume(sj, &chunk, chunk.len - (MPV_START_CODE_BYTES - 1));
        sj->vtbl->GetChunk(sj, SJ_LIN_DATA, INT_MAX, &chunk);
    }
    if (found == NULL) {
        sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &chunk);
        return 0;
    }
    kind = MPV_CheckDelim(found);
    mpv_sj_consume(sj, &chunk, found - chunk.data);
    return kind;
}

int mpv_sj_move(SJ_OBJ *sj, int side, int size)
{
    SJCK chunk;
    sj->vtbl->GetChunk(sj, side, size, &chunk);
    sj->vtbl->PutChunk(sj, side == SJ_LIN_FREE ? SJ_LIN_DATA : SJ_LIN_FREE,
                       &chunk);
    return chunk.len;
}

static void mpv_read_slice(MpvHandle *mpv, SJ_OBJ *sj)
{
    unsigned int cache;
    unsigned int next;
    int position;
    char *p;
    unsigned int code;
    int row;
    sj->vtbl->GetChunk(sj, SJ_LIN_DATA, INT_MAX, &mpv->chunk);
    MPV_BITS_START(mpv->chunk.data);
    MPV_GET_WORD(code);
    // the final byte gives a one-based row number
    row = (unsigned char)code - 1;
    mpv->macroblock = mpv->picture.mb_width * row - 1;
    mpv->y = row;
    mpv->x = -1;
    MPV_GET_BITS(mpv->quantizer, MPV_QUANTIZER_BITS);
    mpv_reset_motion_predictors(&mpv->motion[0]);
    mpv_reset_motion_predictors(&mpv->motion[1]);
    mpv_reset_dc_predictors(mpv);
    while ((int)cache < 0) {
        MPV_SKIP_BITS(EXTRA_BITS);
        if (mpv->chunk.len <= MPV_BYTES_USED(mpv->chunk.data, position)) {
            // @bug logic: the chunk is lost as in mpv_read_picture
            return;
        }
    }
    MPV_SKIP_BITS(1);
    // resume decoding in the last byte of the header
    mpv->start_bit = position & 7;
    position -= position & 7;
    mpv_sj_consume(sj, &mpv->chunk, MPV_BYTES_USED(mpv->chunk.data, position));
    mpv->decode_slice(mpv, sj);
}

#define MACROBLOCK_SHIFT 4
#define MACROBLOCK_SIDE (1 << MACROBLOCK_SHIFT) // in pels
#define NON_INTRA_WEIGHTS 0x10101010

static int mpv_read_sequence_header(MpvHandle *mpv, SJ_OBJ *sj)
{
    MpvPicture *picture = &mpv->picture;
    unsigned int cache;
    unsigned int next;
    int position;
    char *p;
    unsigned int code;
    unsigned int flag;
    unsigned int weight;
    int i;
    mpv->user_data_level = MPV_LEVEL_SEQUENCE;
    mpv->scan = mpv_scan;
    picture->sequences++;
    mpv->reference_pictures = 0;
    mpv->other_pictures = 0;
    picture->display_order = 0;
    sj->vtbl->GetChunk(sj, SJ_LIN_DATA, INT_MAX, &mpv->chunk);
    MPV_BITS_START(mpv->chunk.data);
    MPV_GET_WORD(code);
    MPV_GET_BITS(picture->width, 12);
    MPV_GET_BITS(picture->height, 12);
    MPV_GET_BITS(mpv->aspect_ratio_code, 4);
    MPV_GET_BITS(code, 4);
    picture->frame_rate = code;
    MPV_GET_BITS(mpv->bit_rate_code, 18);
    MPV_SKIP_BITS(1);
    MPV_GET_BITS(mpv->vbv_size_code, 10);
    MPV_GET_BIT(mpv->constrained_code);
    // matrix entries arrive in zigzag order
    MPV_GET_BIT(flag);
    if (flag != 0) {
        for (i = 0; i < MPV_COEFFICIENTS; i++) {
            MPV_GET_BITS(weight, 8);
            mpv->intra_matrix[mpv->scan[i]] = weight;
        }
    } else {
        mpv_words_copy((int *)mpv->intra_matrix,
                       (int *)mpv_default_intra_matrix,
                       sizeof(mpv->intra_matrix) / sizeof(int));
    }
    MPV_GET_BIT(flag);
    if (flag != 0) {
        for (i = 0; i < MPV_COEFFICIENTS; i++) {
            MPV_GET_BITS(weight, 8);
            mpv->matrix[mpv->scan[i]] = weight;
        }
    } else {
        UTY_MemsetDword(mpv->matrix, NON_INTRA_WEIGHTS,
                        sizeof(mpv->matrix) / sizeof(int));
    }
    picture->mb_width =
        (picture->width + MACROBLOCK_SIDE - 1) >> MACROBLOCK_SHIFT;
    picture->mb_height =
        (picture->height + MACROBLOCK_SIDE - 1) >> MACROBLOCK_SHIFT;
    mpv->last_macroblock = picture->mb_height * picture->mb_width - 1;
    picture->bit_rate = mpv->bit_rate_code;
    picture->vbv_size = mpv->vbv_size_code;
    picture->aspect_ratio = mpv->aspect_ratio_code;
    picture->constrained = mpv->constrained_code;
    mpv_sj_consume(sj, &mpv->chunk, MPV_BYTES_USED(mpv->chunk.data, position));
    return 0;
}

static int mpv_skip_extension(MpvHandle *mpv, SJ_OBJ *sj)
{
    SJCK *chunk = &mpv->chunk;
    unsigned int cache;
    unsigned int next;
    int position;
    char *p;
    unsigned int code;
    sj->vtbl->GetChunk(sj, SJ_LIN_DATA, INT_MAX, chunk);
    MPV_BITS_START(chunk->data);
    MPV_GET_WORD(code);
    mpv_sj_consume(sj, chunk, MPV_BYTES_USED(mpv->chunk.data, position));
    mpv_sj_find_start(sj);
    return 0;
}

// route user data to the SJ for its header level and picture data to the extra
// buffer. return -1 for a missing terminator or rejected code tag
static int mpv_copy_user_data(MpvHandle *mpv, unsigned char *data, int size)
{
    int result = 0;
    int status = 0;
    int level = mpv->user_data_level;
    int n;
    SJ_OBJ *sj;
    SJCK chunk;
    SJCK rest;
    for (n = MPV_START_CODE_BYTES; n < size - (MPV_START_CODE_BYTES - 1); n++) {
        if (MPV_CheckDelim(data + n) != 0) {
            break;
        }
    }
    if (n == size - (MPV_START_CODE_BYTES - 1)) {
        status = -1;
    }
    if (level == MPV_LEVEL_SEQUENCE) {
        result = mpv_read_sequence_tags(mpv, data, n);
    }
    sj = mpv->user_data[level].sj;
    if (sj != NULL) {
        sj->vtbl->GetChunk(sj, SJ_LIN_FREE, n, &chunk);
        memcpy(chunk.data, data, chunk.len);
        sj->vtbl->PutChunk(sj, SJ_LIN_DATA, &chunk);
        if (chunk.len < n) {
            sj->vtbl->GetChunk(sj, SJ_LIN_FREE, n - chunk.len, &rest);
            memcpy(rest.data, data + chunk.len, rest.len);
            sj->vtbl->PutChunk(sj, SJ_LIN_DATA, &rest);
        }
        if (mpv->user_data[level].func != NULL) {
            mpv->user_data[level].func(mpv->user_data[level].object, level);
        }
    }
    if (level == MPV_LEVEL_PICTURE && mpv->buffer != NULL) {
        mpv->buffer_used = n < mpv->buffer_size ? n : mpv->buffer_size;
        memcpy(mpv->buffer, data, mpv->buffer_used);
    }
    if (result == 0) {
        result = status;
    }
    return result;
}

// skip to the next start code selected by mask
static int mpv_next_start(MpvHandle *mpv, SJ_OBJ *sj, int mask)
{
    int recover = mpv->params[MPV_COND_RECOVER];
    int result;
    int kind;
    SJCK chunk;
    if (mpv->missed_delimiter != 0) {
        SfdErrorInfo *error;
        mpv->missed_delimiter = 0;
        mpv->missed_delimiters++;
        error = &mpv->error;
        error->fault_count++;
        if (recover == 0) {
            return MPV_MISSED_DELIMITER;
        }
        error->recover_count++;
    }
    result = recover != 0 ? MPV_END_OF_INPUT : MPV_MISSED_DELIMITER;
    for (kind = mpv_sj_find_start(sj); kind != 0;
         kind = mpv_sj_find_start(sj)) {
        if (mask & kind) {
            result = 0;
            break;
        }
        sj->vtbl->GetChunk(sj, SJ_LIN_DATA, MPV_START_CODE_BYTES, &chunk);
        sj->vtbl->PutChunk(sj, SJ_LIN_FREE, &chunk);
        if (chunk.len != MPV_START_CODE_BYTES) {
            break;
        }
    }
    return result;
}

static int mpv_read_user_data(MpvHandle *mpv, SJ_OBJ *sj)
{
    unsigned int cache;
    unsigned int next;
    int position;
    char *p;
    unsigned int code;
    int result;
    sj->vtbl->GetChunk(sj, SJ_LIN_DATA, INT_MAX, &mpv->chunk);
    MPV_BITS_START(mpv->chunk.data);
    MPV_GET_WORD(code);
    result = mpv_copy_user_data(mpv, mpv->chunk.data, mpv->chunk.len);
    mpv_sj_consume(sj, &mpv->chunk, MPV_BYTES_USED(mpv->chunk.data, position));
    mpv_sj_find_start(sj);
    return result;
}

int mpv_decode_slices(MpvHandle *mpv, SJ_OBJ *sj)
{
    SJCK chunk;
    int result;
    mpv->countdown = mpv->params[MPV_COND_COUNTDOWN];
    mpv->slice_faults = 0;
    for (;;) {
        if (mpv->stop != 0) {
            return 0;
        }
        result = mpv_next_start(mpv, sj, MPV_DELIM_ALL);
        if (result != 0) {
            return MPVERR_SetCode(mpv, result);
        }
        sj->vtbl->GetChunk(sj, SJ_LIN_DATA, INT_MAX, &chunk);
        sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &chunk);
        if (chunk.len < MPV_START_CODE_BYTES) {
            break;
        }
        if ((MPV_CheckDelim(chunk.data) & MPV_DELIM_SLICE) == 0) {
            break;
        }
        mpv_read_slice(mpv, sj);
        if (mpv->macroblock >= mpv->last_macroblock) {
            break;
        }
    }
    if (mpv->macroblock != mpv->last_macroblock) {
        mpv->error.fault_count++;
    }
    if (mpv->slice_faults != 0) {
        mpv->error.fault_count += mpv->slice_faults;
    }
    return 0;
}

int MPV_DecodePicAtr(MpvHandle *handle, SJ_OBJ *sj)
{
    MpvHandle *mpv = handle;
    SJCK chunk;
    SJCK first;
    int result;
    int kind;
    // @hack redundant: the volatile header type is never read
    volatile int last_header;
    if (MPVLIB_CheckHn(mpv) != 0) {
        return MPVERR_SetCode(NULL, MPV_ERR_GET_PIC_ATR);
    }
    mpv->buffer_used = 0;
    sj->vtbl->GetChunk(sj, SJ_LIN_DATA, INT_MAX, &chunk);
    sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &chunk);
    first = chunk;
    if (mpv_detect_mpeg(mpv, &first) == MPV_MPEG_2) {
        return mpv_decode_mpeg2_header(mpv, sj);
    }
    last_header = 0;
    for (;;) {
        SJCK start;
        result = mpv_next_start(mpv, sj, MPV_DELIM_ALL);
        if (result != 0) {
            return MPVERR_SetCode(mpv, result);
        }
        sj->vtbl->GetChunk(sj, SJ_LIN_DATA, INT_MAX, &start);
        sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &start);
        if (start.len < MPV_START_CODE_BYTES) {
            break;
        }
        kind = MPV_CheckDelim(start.data);
        if (kind == 0 || (kind & (MPV_DELIM_SLICE | MPV_DELIM_FIRST_SLICE))) {
            break;
        }
        if (kind & MPV_DELIM_END) {
            result = MPV_END_OF_SEQUENCE;
            break;
        }
        switch (kind) {
        case MPV_DELIM_SEQUENCE:
            last_header = MPV_DELIM_SEQUENCE;
            mpv_read_sequence_header(mpv, sj);
            break;
        case MPV_DELIM_GROUP:
            last_header = MPV_DELIM_GROUP;
            mpv_read_gop(mpv, sj);
            break;
        case MPV_DELIM_PICTURE:
            last_header = MPV_DELIM_PICTURE;
            mpv_read_picture(mpv, sj);
            break;
        case MPV_DELIM_EXTENSION:
            mpv_skip_extension(mpv, sj);
            break;
        case MPV_DELIM_USER_DATA:
            mpv_read_user_data(mpv, sj);
            break;
        }
    }
    return result;
}

int mpv_decode_chunk(MpvHandle *mpv, SJCK *chunk, int *used)
{
    SJ_OBJ *sj = SJMEM_Create(chunk->data, chunk->len);
    int result;
    if (sj == NULL) {
        return -1;
    }
    result = MPV_DecodePicAtr(mpv, sj);
    *used = chunk->len - sj->vtbl->GetNumData(sj, SJ_LIN_DATA);
    sj->vtbl->Destroy(sj);
    return result;
}
