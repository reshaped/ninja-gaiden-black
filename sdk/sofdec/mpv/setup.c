// shared decoder tables and per-picture setup

#include <string.h>
#include "sofdec/dct.h"
#include "sofdec/mpv/header.h"
#include "sofdec/mpv/macroblock.h"
#include "sofdec/mpv/mpv.h"

#define LUMA_BLOCKS 4
#define SUBTRACT_AT(mpv)                                                       \
    ((mpv)->params[MPV_COND_LUMA_OFFSET] != 0 ? LUMA_BLOCKS : -1)

static MpvSharedWork *mpv_shared;

const MpvMacroblockFunc mpv_macroblock_decoder_table[2] = {
    mpv_decode_intra_macroblock,
    mpv_decode_predicted_macroblock,
};

const int mpv_dc_size_masks[8] = {
#include "sofdec/mpv/setup/mpv_dc_size_masks.inc"
};

// zigzag order expressed as row-major indices
const signed char mpv_zigzag[MPV_COEFFICIENTS] = {
#include "sofdec/mpv/setup/mpv_zigzag.inc"
};

// default intra matrix in row-major order
const signed char mpv_default_intra_matrix_rows[MPV_COEFFICIENTS] = {
#include "sofdec/mpv/setup/mpv_default_intra_matrix_rows.inc"
};

// for each nibble count leading zeros plus one. the trailing 16 bytes are zero
const int mpv_prefix_lengths[8] = {
#include "sofdec/mpv/setup/mpv_prefix_lengths.inc"
};

MpvPredictor mpv_predictors[8] = {0};

MpvPredictor mpv_predictors_copy[8] = {0};

const MpvMacroblockFunc *mpv_macroblock_decoders = NULL;

// default intra matrix in IDCT order
unsigned char mpv_default_intra_matrix_table[MPV_COEFFICIENTS] = {0};

const MpvBlockDecodeFunc *mpv_block_decoders_in_use;

void mpv_words_copy(int *to, const int *from, unsigned int count)
{
    unsigned int n;
    int a;
    int b;
    int c;
    int d;
    for (n = count & 15; n != 0; n--) {
        *to++ = *from++;
    }
    for (n = count >> 4; n != 0; n--) {
        a = *from++;
        b = *from++;
        c = *from++;
        d = *from++;
        to[0] = a;
        to[1] = b;
        to[2] = c;
        to[3] = d;
        a = *from++;
        b = *from++;
        c = *from++;
        d = *from++;
        to[4] = a;
        to[5] = b;
        to[6] = c;
        to[7] = d;
        a = *from++;
        b = *from++;
        c = *from++;
        d = *from++;
        to[8] = a;
        to[9] = b;
        to[10] = c;
        to[11] = d;
        a = *from++;
        b = *from++;
        c = *from++;
        d = *from++;
        to[12] = a;
        to[13] = b;
        to[14] = c;
        to[15] = d;
        to += 16;
    }
}

#define MACROBLOCK_SIDE 16
// row alignment in bytes
#define PITCH_UNIT 32

void mpv_set_current_frame(MpvHandle *mpv)
{
    MpvFrame *current = &mpv->current;
    int width = (mpv->picture.width + MACROBLOCK_SIDE - 1) / MACROBLOCK_SIDE *
                MACROBLOCK_SIDE;
    int height = mpv->picture.height;
    unsigned char *base = mpv->request.output;
    int luma_units = (width + PITCH_UNIT - 1) / PITCH_UNIT;
    int chroma_units;
    int mb_rows;
    current->luma_pitch = luma_units * PITCH_UNIT;
    chroma_units = (width / 2 + PITCH_UNIT - 1) / PITCH_UNIT;
    current->chroma_pitch = chroma_units * PITCH_UNIT;
    mb_rows = (height + MACROBLOCK_SIDE - 1) / MACROBLOCK_SIDE;
    current->planes[MPV_PLANE_CB] =
        base + mb_rows * luma_units * (MACROBLOCK_SIDE * PITCH_UNIT);
    current->planes[MPV_PLANE_CR] =
        current->planes[MPV_PLANE_CB] +
        mb_rows * MACROBLOCK_SIDE / 2 * chroma_units * PITCH_UNIT;
    current->planes[MPV_PLANE_Y] = base;
}

void mpv_predictors_init(void)
{
    mpv_predictors[0] = mpv_predict_full_pel;
    mpv_predictors[1] = mpv_predict_half_x;
    mpv_predictors[2] = mpv_predict_half_y;
    mpv_predictors[3] = mpv_predict_half_xy;
    mpv_predictors[4] = mpv_predict_full_pel;
    mpv_predictors[5] = mpv_predict_half_x;
    mpv_predictors[6] = mpv_predict_half_y;
    // at MPV_PREDICTOR_INDEX(1, 1, 1), from_below points one sample to the
    // right, so half_y averages opposite corners
    mpv_predictors[7] = mpv_predict_half_y;
}

static void mpv_set_prediction_blocks(MpvHandle *mpv)
{
    unsigned char *to = mpv->predictions[0];
    int i;
    mpv->prediction_blocks.subtract_at = SUBTRACT_AT(mpv);
    for (i = 0; i < MPV_BLOCKS; i++) {
        mpv->prediction_blocks.block[i].to = to;
    }
    for (i = 0; i < MPV_BLOCKS; i++) {
        mpv->prediction_blocks.block[i].pitch = MPV_BLOCK_SIDE;
    }
}

void mpv_set_block_pitches(MpvHandle *mpv)
{
    mpv->blocks.subtract_at = SUBTRACT_AT(mpv);
    mpv->blocks.block[0].pitch = mpv->request.references[1].chroma_pitch;
    mpv->blocks.block[1].pitch = mpv->request.references[1].chroma_pitch;
    mpv->blocks.block[2].pitch = mpv->request.references[1].luma_pitch;
    mpv->blocks.block[3].pitch = mpv->request.references[1].luma_pitch;
    mpv->blocks.block[4].pitch = mpv->request.references[1].luma_pitch;
    mpv->blocks.block[5].pitch = mpv->request.references[1].luma_pitch;
}

void mpv_set_subtract_at(MpvHandle *mpv)
{
    mpv->blocks.subtract_at = mpv->prediction_blocks.subtract_at =
        SUBTRACT_AT(mpv);
}

void mpv_predictors_copy_init(void)
{
    mpv_predictors_copy[0] = mpv_predict_full_pel;
    mpv_predictors_copy[1] = mpv_predict_half_x;
    mpv_predictors_copy[2] = mpv_predict_half_y;
    mpv_predictors_copy[3] = mpv_predict_half_xy;
    mpv_predictors_copy[4] = mpv_predict_full_pel;
    mpv_predictors_copy[5] = mpv_predict_half_x;
    mpv_predictors_copy[6] = mpv_predict_half_y;
    mpv_predictors_copy[7] = mpv_predict_half_y;
}

void mpv_reset_blocks(MpvHandle *mpv)
{
    dct_clear(mpv->prediction.unk_0);
    mpv_set_prediction_blocks(mpv);
}

void mpv_shared_init_transform(MpvSharedWork *shared)
{
    mpv_shared = shared;
    mpv_idct_init();
    mpv_idct_scale_set(shared->scale);
    mpv_macroblock_decoders = mpv_macroblock_decoder_table;
}

void mpv_set_macroblock_decoders(MpvHandle *mpv)
{
    mpv->idct_all = mpv_idct_macroblock_all;
    mpv->idct_coded = mpv_idct_macroblock_coded;
    mpv->scale = mpv_shared->scale;
    mpv->decode[0] = mpv_macroblock_decoders[0];
    mpv->decode[1] = mpv_macroblock_decoders[1];
}

// map row-major indices to IDCT order
static void mpv_scan_and_default_intra_matrix_fill(const signed char *places,
                                                   signed char *scan,
                                                   unsigned char *matrix)
{
    int i;
    for (i = 0; i < MPV_COEFFICIENTS; i++) {
        scan[i] = places[mpv_zigzag[i]];
        matrix[places[i]] = mpv_default_intra_matrix_rows[i];
    }
}

// the shared tables also bias the pointers for 15-, 16- and 17-bit codes
#define CODES_15_17_BELOW MPV_CODES_13_14_BELOW

#define CODE_SHIFT(length) (32 - (length))

static void mpv_shared_set_code_tables(MpvSharedWork *shared)
{
    mpv_words_copy(shared->dc_size_masks, mpv_dc_size_masks,
                   sizeof(shared->dc_size_masks) / sizeof(int));
    memcpy(shared->prefix_lengths, mpv_prefix_lengths,
           sizeof(shared->prefix_lengths));
    shared->codes[0].table = mpv_coefficient_codes_11 - MPV_CODES_11_BELOW;
    shared->codes[0].shift = CODE_SHIFT(11);
    shared->codes[1].table = mpv_coefficient_codes_13 - MPV_CODES_13_14_BELOW;
    shared->codes[1].shift = CODE_SHIFT(13);
    shared->codes[2].table = mpv_coefficient_codes_14 - MPV_CODES_13_14_BELOW;
    shared->codes[2].shift = CODE_SHIFT(14);
    shared->codes[3].table = mpv_coefficient_codes_15 - CODES_15_17_BELOW;
    shared->codes[3].shift = CODE_SHIFT(15);
    shared->codes[4].table = mpv_coefficient_codes_16 - CODES_15_17_BELOW;
    shared->codes[4].shift = CODE_SHIFT(16);
    shared->codes[5].table = mpv_coefficient_codes_17 - CODES_15_17_BELOW;
    shared->codes[5].shift = CODE_SHIFT(17);
}

void mpv_set_block_decoders(MpvHandle *mpv)
{
    const MpvBlockDecodeFunc *decoders = mpv_block_decoders_in_use;
    if (mpv->code_tag[0] != 8) {
        if (mpv->dc_precise == 0) {
            mpv->decode_intra_block = decoders[0];
        } else {
            mpv->decode_intra_block = decoders[1];
        }
        mpv->decode_block = decoders[2];
        mpv->unk_1340 = 0;
    }
    if (mpv->dc_precise == 0) {
        mpv->dc_table_luma = mpv_dc_size_luminance;
        mpv->dc_table_chroma = mpv_dc_size_chrominance;
    } else {
        mpv->dc_table_luma = mpv_dc_size_luminance_precise;
        mpv->dc_table_chroma = mpv_dc_size_chrominance_precise;
    }
}

static void mpv_scan_init(MpvSharedWork *shared)
{
    signed char indices[MPV_COEFFICIENTS];
    signed char places[MPV_COEFFICIENTS];
    int i;
    for (i = 0; i < MPV_COEFFICIENTS; i++) {
        indices[i] = i;
    }
    mpv_idct_permute(indices, places);
    mpv_scan_and_default_intra_matrix_fill(places, shared->scan,
                                           mpv_default_intra_matrix_table);
    mpv_default_intra_matrix = mpv_default_intra_matrix_table;
    mpv_scan = shared->scan;
}

void mpv_shared_init_tables(MpvSharedWork *shared)
{
    mpv_scan_init(shared);
    mpv_shared_set_code_tables(shared);
    mpv_use_block_decoders();
}
