// MPEG-1 motion compensation and macroblock reconstruction

#include <string.h>
#include <xmmintrin.h>
#include "sofdec/mpv/macroblock.h"
#include "sofdec/mpv/mpv.h"
#include "sofdec/section.h"

#define CACHE_LINE 32 // bytes
// byte offsets into the chroma and luma planes
#define CHROMA 0
#define LUMA 1

// @bug memory: the clamp table covers -384 through 639. malformed intra DC
// values can exceed that range because the predictor is unbounded and the
// inverse transform saturates only to a signed short
#define PUT_FOUR(i)                                                            \
    t0 = clamp[residual[(i)]];                                                 \
    t1 = clamp[residual[(i) + 1]];                                             \
    t2 = clamp[residual[(i) + 2]];                                             \
    t3 = clamp[residual[(i) + 3]];                                             \
    to[(i)] = t0;                                                              \
    to[(i) + 1] = t1;                                                          \
    to[(i) + 2] = t2;                                                          \
    to[(i) + 3] = t3

// prefetch destination rows when the block starts on a cache line
static void mpv_put_intra(MpvMacroblockOutput *output, short *residual,
                          unsigned char *clamp)
{
    // @hack type: each output descriptor occupies two words, address then
    // pitch. all three output routines read it through int pointers
    int *block = (int *)output->block;
    int n;
    int row;

    for (n = 0; n < MPV_BLOCKS; n++) {
        unsigned char *to = (unsigned char *)*block++;
        int pitch = *block++;

        if (((int)to & (CACHE_LINE - 1)) == 0) {
            for (row = 0; row < MPV_BLOCK_SIDE; row++) {
                unsigned char t0, t1, t2, t3;

                _mm_prefetch((char *)to, _MM_HINT_T0);
                PUT_FOUR(0);
                PUT_FOUR(4);
                residual += MPV_BLOCK_SIDE;
                to += pitch;
            }
        } else {
            for (row = 0; row < MPV_BLOCK_SIDE; row++) {
                unsigned char t0, t1, t2, t3;

                PUT_FOUR(0);
                PUT_FOUR(4);
                residual += MPV_BLOCK_SIDE;
                to += pitch;
            }
        }
    }
}

static void mpv_put_predicted(MpvReconstruction *reconstruction,
                              MpvMacroblockOutput *output, int pattern)
{
    unsigned char *clamp = reconstruction->clamp;
    short *residual = reconstruction->residual;
    unsigned char *prediction = reconstruction->prediction;
    int *block = (int *)output->block;
    int n;
    int row;

    // test the high bit for each block in output order
    for (n = 0; n < MPV_BLOCKS; n++) {
        unsigned char *to = (unsigned char *)*block++;
        int pitch = *block++;

        if (pattern >= 0) {
            residual += MPV_BLOCK_SAMPLES;
            // @bug arithmetic: x87 quiets signaling NaNs during a double copy.
            // when byte 8 is 127 or 255 and byte 7 is 240 through 247, this
            // adds 8 to byte 7 unless the row encodes infinity
            for (row = 0; row < MPV_BLOCK_SIDE; row++) {
                *(double *)to = ((double *)prediction)[row];
                to += pitch;
            }
            prediction += MPV_BLOCK_SAMPLES;
        } else {
            // @bug memory: sums outside [-384, 639] read beyond the clamp table
            for (row = 0; row < MPV_BLOCK_SIDE; row++) {
                to[0] = clamp[prediction[0] + residual[0]];
                to[1] = clamp[prediction[1] + residual[1]];
                to[2] = clamp[prediction[2] + residual[2]];
                to[3] = clamp[prediction[3] + residual[3]];
                to[4] = clamp[prediction[4] + residual[4]];
                to[5] = clamp[prediction[5] + residual[5]];
                to[6] = clamp[prediction[6] + residual[6]];
                to[7] = clamp[prediction[7] + residual[7]];
                prediction += MPV_BLOCK_SIDE;
                residual += MPV_BLOCK_SIDE;
                to += pitch;
            }
        }
        pattern <<= 1;
    }
}

static void mpv_put_bidirectional(MpvReconstruction *reconstruction,
                                  MpvMacroblockOutput *output, int pattern)
{
    unsigned char *clamp = reconstruction->clamp;
    short *residual = reconstruction->residual;
    unsigned char *forward = reconstruction->prediction;
    unsigned char *backward = reconstruction->backward_prediction;
    int *block = (int *)output->block;
    int n;
    int row;
    int i;

    for (n = 0; n < MPV_BLOCKS; n++) {
        unsigned char *to = (unsigned char *)*block++;
        int pitch = *block++;

        if (pattern >= 0) {
            residual += MPV_BLOCK_SAMPLES;
            for (row = 0; row < MPV_BLOCK_SIDE; row++) {
                to[0] = (forward[0] + backward[0] + 1) >> 1;
                to[1] = (forward[1] + backward[1] + 1) >> 1;
                to[2] = (forward[2] + backward[2] + 1) >> 1;
                to[3] = (forward[3] + backward[3] + 1) >> 1;
                to[4] = (forward[4] + backward[4] + 1) >> 1;
                to[5] = (forward[5] + backward[5] + 1) >> 1;
                to[6] = (forward[6] + backward[6] + 1) >> 1;
                to[7] = (forward[7] + backward[7] + 1) >> 1;
                forward += MPV_BLOCK_SIDE;
                backward += MPV_BLOCK_SIDE;
                to += pitch;
            }
        } else {
            // @bug memory: sums outside [-384, 639] read beyond the clamp table
            for (row = 0; row < MPV_BLOCK_SIDE; row++) {
                for (i = 0; i < MPV_BLOCK_SIDE; i++) {
                    to[i] = clamp[((forward[i] + backward[i] + 1) >> 1) +
                                  residual[i]];
                }
                forward += MPV_BLOCK_SIDE;
                backward += MPV_BLOCK_SIDE;
                residual += MPV_BLOCK_SIDE;
                to += pitch;
            }
        }
        pattern <<= 1;
    }
}

// @bug arithmetic: if the row encodes a signaling NaN, an x87 copy can add 8 to
// the seventh sample, as in mpv_put_predicted

// two chroma rows
#define COPY_TWO_ROWS                                                          \
    first = source[0];                                                         \
    second = source[pitch];                                                    \
    source += step;                                                            \
    target[0] = first;                                                         \
    target[pitch] = second;                                                    \
    target += step
#define COPY_BLOCK                                                             \
    COPY_TWO_ROWS;                                                             \
    COPY_TWO_ROWS;                                                             \
    COPY_TWO_ROWS;                                                             \
    COPY_TWO_ROWS
// prefetch both destination rows before copying
#define FETCH_AND_COPY_TWO_ROWS                                                \
    _mm_prefetch((char *)target, _MM_HINT_T0);                                 \
    _mm_prefetch((char *)(target + pitch), _MM_HINT_T0);                       \
    COPY_TWO_ROWS
#define FETCH_AND_COPY_BLOCK                                                   \
    FETCH_AND_COPY_TWO_ROWS;                                                   \
    FETCH_AND_COPY_TWO_ROWS;                                                   \
    FETCH_AND_COPY_TWO_ROWS;                                                   \
    FETCH_AND_COPY_TWO_ROWS
// one luma row
#define COPY_ROW                                                               \
    first = source[0];                                                         \
    second = source[1];                                                        \
    source += pitch;                                                           \
    target[0] = first;                                                         \
    target[1] = second;                                                        \
    target += pitch
#define COPY_FOUR_ROWS                                                         \
    COPY_ROW;                                                                  \
    COPY_ROW;                                                                  \
    COPY_ROW;                                                                  \
    COPY_ROW
#define FETCH_AND_COPY_ROW                                                     \
    _mm_prefetch((char *)target, _MM_HINT_T0);                                 \
    COPY_ROW
#define FETCH_AND_COPY_FOUR_ROWS                                               \
    FETCH_AND_COPY_ROW;                                                        \
    FETCH_AND_COPY_ROW;                                                        \
    FETCH_AND_COPY_ROW;                                                        \
    FETCH_AND_COPY_ROW

// source and destination frames must have equal strides
static void mpv_copy_macroblock(MpvFrame *from, int *offsets, MpvFrame *to)
{
    int pitch = to->chroma_pitch / (int)sizeof(double);
    int step = pitch * 2;
    double *source;
    double *target;
    double first;
    double second;

    if ((offsets[CHROMA] & (CACHE_LINE - 1)) == 0) {
        source = (double *)(from->planes[MPV_PLANE_CB] + offsets[CHROMA]);
        target = (double *)(to->planes[MPV_PLANE_CB] + offsets[CHROMA]);
        FETCH_AND_COPY_BLOCK;
        source = (double *)(from->planes[MPV_PLANE_CR] + offsets[CHROMA]);
        target = (double *)(to->planes[MPV_PLANE_CR] + offsets[CHROMA]);
        FETCH_AND_COPY_BLOCK;
    } else {
        source = (double *)(from->planes[MPV_PLANE_CB] + offsets[CHROMA]);
        target = (double *)(to->planes[MPV_PLANE_CB] + offsets[CHROMA]);
        COPY_BLOCK;
        source = (double *)(from->planes[MPV_PLANE_CR] + offsets[CHROMA]);
        target = (double *)(to->planes[MPV_PLANE_CR] + offsets[CHROMA]);
        COPY_BLOCK;
    }
    pitch = to->luma_pitch / (int)sizeof(double);
    if ((offsets[LUMA] & (CACHE_LINE - 1)) == 0) {
        source = (double *)(from->planes[MPV_PLANE_Y] + offsets[LUMA]);
        target = (double *)(to->planes[MPV_PLANE_Y] + offsets[LUMA]);
        FETCH_AND_COPY_FOUR_ROWS;
        FETCH_AND_COPY_FOUR_ROWS;
        FETCH_AND_COPY_FOUR_ROWS;
        FETCH_AND_COPY_FOUR_ROWS;
    } else {
        source = (double *)(from->planes[MPV_PLANE_Y] + offsets[LUMA]);
        target = (double *)(to->planes[MPV_PLANE_Y] + offsets[LUMA]);
        COPY_FOUR_ROWS;
        COPY_FOUR_ROWS;
        COPY_FOUR_ROWS;
        COPY_FOUR_ROWS;
    }
}

// rewind to the first skipped macroblock
static void mpv_macroblock_rewind(MpvHandle *mpv, int increment)
{
    mpv->macroblock += 1 - increment;
    mpv->x += 1 - increment;
    while (mpv->x < 0) {
        mpv->x += mpv->picture.mb_width;
        mpv->y--;
    }
}

void mpv_reconstruct_intra(MpvHandle *mpv)
{
    MpvMacroblockOutput *output = &mpv->blocks;
    int chroma_pitch = mpv->current.chroma_pitch;
    int luma_pitch = mpv->current.luma_pitch;
    int offsets[2];
    // each chroma sample covers a 2x2 area of the luma plane
    int y = mpv->y * MPV_BLOCK_SIDE;
    int x = mpv->x * MPV_BLOCK_SIDE;

    offsets[CHROMA] = chroma_pitch * y + x;
    offsets[LUMA] = luma_pitch * (y << 1) + (x << 1);
    output->block[0].to = mpv->current.planes[MPV_PLANE_CB] + offsets[CHROMA];
    output->block[1].to = mpv->current.planes[MPV_PLANE_CR] + offsets[CHROMA];
    output->block[2].to = mpv->current.planes[MPV_PLANE_Y] + offsets[LUMA];
    output->block[3].to = output->block[2].to + MPV_BLOCK_SIDE;
    output->block[4].to = output->block[2].to + luma_pitch * MPV_BLOCK_SIDE;
    output->block[5].to = output->block[4].to + MPV_BLOCK_SIDE;
    mpv_put_intra(output, mpv->residual[0], mpv->clamp);
}

#define COPY_BYTES(target, source)                                             \
    {                                                                          \
        const unsigned char *from_byte = (const unsigned char *)&(source);     \
        unsigned char *to_byte = (unsigned char *)&(target);                   \
        for (i = 0; i < (int)sizeof(target); i++)                              \
            to_byte[i] = from_byte[i];                                         \
    }

// predict six blocks in output order and record their offsets in the reference
// frame
static void mpv_predict_macroblock(MpvHandle *mpv, unsigned char *to,
                                   int *offsets, MpvFrame *frame,
                                   MpvMotion *motion)
{
    int diagonal = mpv->params[MPV_COND_DIAGONAL_HALF_PEL];
    int chroma_pitch = frame->chroma_pitch;
    int luma_pitch = frame->luma_pitch;
    int y = mpv->y * MPV_BLOCK_SIDE;
    int x = mpv->x * MPV_BLOCK_SIDE;
    MpvPrediction *prediction;
    // shift the lower chroma row one pixel right for diagonal prediction
    int chroma_right;
    int cr_right;
    int cr_pitch;
    unsigned char *source;
    unsigned char *luma_source;
    unsigned char *luma_to;
    int i;
    int half_x;
    int pitch;
    int vector_x;
    int vector_y;
    int chroma_x;
    int chroma_y;
    int luma_offset;
    int chroma_offset;
    MpvPredictor predict_luma;
    MpvPredictor predict_chroma;

    offsets[CHROMA] = frame->chroma_pitch * y + x;
    offsets[LUMA] = frame->luma_pitch * (y << 1) + (x << 1);
    vector_x = motion->vector[0];
    vector_y = motion->vector[1];
    luma_offset =
        (vector_y >> 1) * luma_pitch + offsets[LUMA] + (vector_x >> 1);
    half_x = vector_x & 1;
    predict_luma =
        mpv_predictors[MPV_PREDICTOR_INDEX(diagonal, half_x, vector_y & 1)];
    // halve both luma vector components for the chroma grid
    chroma_x = vector_x / 2;
    chroma_y = vector_y / 2;
    chroma_offset =
        (chroma_y >> 1) * chroma_pitch + (chroma_x >> 1) + offsets[CHROMA];
    chroma_x &= 1;
    predict_chroma =
        mpv_predictors[MPV_PREDICTOR_INDEX(diagonal, chroma_x, chroma_y & 1)];

    COPY_BYTES(chroma_right, chroma_x);
    chroma_right &= diagonal;
    prediction = &mpv->prediction;
    prediction->pitch = chroma_pitch;
    prediction->to = to;
    prediction->from = frame->planes[MPV_PLANE_CB] + chroma_offset;
    prediction->from_below = prediction->from + chroma_right + chroma_pitch;
    predict_chroma(prediction);

    prediction->to = to + MPV_BLOCK_SAMPLES;
    COPY_BYTES(cr_pitch, chroma_pitch);
    COPY_BYTES(cr_right, chroma_right);
    source = frame->planes[MPV_PLANE_CR] + chroma_offset;
    prediction->from = source;
    prediction->from_below = source + cr_right + cr_pitch;
    predict_chroma(prediction);

    COPY_BYTES(pitch, luma_pitch);
    // @hack redundant: both luma setup loops run exactly once
    for (i = 0; i < 1; i++) {
        luma_to = to + MPV_BLOCK_SAMPLES * 2;
    }
    prediction->to = luma_to;
    prediction->pitch = pitch;
    for (i = 0; i < 1; i++) {
        luma_source = frame->planes[MPV_PLANE_Y] + luma_offset;
    }
    prediction->from = luma_source;
    prediction->from_below = prediction->from + (half_x & diagonal) + pitch;
    predict_luma(prediction);
    prediction->to = to + MPV_BLOCK_SAMPLES * 3;
    prediction->from += MPV_BLOCK_SIDE;
    prediction->from_below += MPV_BLOCK_SIDE;
    predict_luma(prediction);
    prediction->to = to + MPV_BLOCK_SAMPLES * 4;
    prediction->from += luma_pitch * MPV_BLOCK_SIDE - MPV_BLOCK_SIDE;
    prediction->from_below += luma_pitch * MPV_BLOCK_SIDE - MPV_BLOCK_SIDE;
    predict_luma(prediction);
    prediction->to = to + MPV_BLOCK_SAMPLES * 5;
    prediction->from += MPV_BLOCK_SIDE;
    prediction->from_below += MPV_BLOCK_SIDE;
    predict_luma(prediction);
}

void mpv_skip_by_copy(MpvHandle *mpv, int increment)
{
    int end = mpv->macroblock;
    MpvFrame *frames = mpv->request.references;
    MpvFrame *to = frames + 1;
    int offsets[2];

    mpv_macroblock_rewind(mpv, increment);
    while (mpv->macroblock < end) {
        int y = mpv->y * MPV_BLOCK_SIDE;
        int x = mpv->x * MPV_BLOCK_SIDE;

        offsets[CHROMA] = frames->chroma_pitch * y + x;
        offsets[LUMA] = frames->luma_pitch * (y << 1) + (x << 1);
        mpv_copy_macroblock(frames, offsets, to);
        if (++mpv->x >= mpv->picture.mb_width) {
            mpv->x = 0;
            mpv->y++;
        }
        mpv->macroblock++;
    }
}

void mpv_skip_by_last_prediction(MpvHandle *mpv, int increment)
{
    MpvMacroblockFunc reconstruct = mpv->reconstruct_predicted[0];
    int end = mpv->macroblock;

    mpv->pattern = 0;
    mpv_macroblock_rewind(mpv, increment);
    while (mpv->macroblock < end) {
        reconstruct(mpv);
        if (++mpv->x >= mpv->picture.mb_width) {
            mpv->x = 0;
            mpv->y++;
        }
        mpv->macroblock++;
    }
}

static void mpv_place_blocks(MpvMacroblockOutput *output, MpvHandle *mpv,
                             int *offsets)
{
    output->block[0].to = mpv->current.planes[MPV_PLANE_CB] + offsets[CHROMA];
    output->block[1].to = mpv->current.planes[MPV_PLANE_CR] + offsets[CHROMA];
    output->block[2].to = mpv->current.planes[MPV_PLANE_Y] + offsets[LUMA];
    output->block[3].to = output->block[2].to + MPV_BLOCK_SIDE;
    output->block[4].to =
        output->block[2].to + mpv->current.luma_pitch * MPV_BLOCK_SIDE;
    output->block[5].to = output->block[4].to + MPV_BLOCK_SIDE;
}

void mpv_reconstruct_forward(MpvHandle *mpv)
{
    MpvReconstruction *reconstruction = &mpv->reconstruct;
    MpvMacroblockOutput *output;
    int offsets[2];

    mpv_predict_macroblock(mpv, reconstruction->prediction, offsets,
                           &mpv->request.references[0], &mpv->motion[0]);
    output = &mpv->blocks;
    mpv_place_blocks(output, mpv, offsets);
    mpv_put_predicted(reconstruction, output, mpv->pattern);
}

void mpv_reconstruct_backward(MpvHandle *mpv)
{
    MpvReconstruction *reconstruction = &mpv->reconstruct;
    MpvMacroblockOutput *output;
    int offsets[2];

    mpv_predict_macroblock(mpv, reconstruction->prediction, offsets,
                           &mpv->request.references[1], &mpv->motion[1]);
    output = &mpv->blocks;
    mpv_place_blocks(output, mpv, offsets);
    mpv_put_predicted(reconstruction, output, mpv->pattern);
}

void mpv_reconstruct_bidirectional(MpvHandle *mpv)
{
    MpvReconstruction *reconstruction = &mpv->reconstruct;
    MpvFrame *frames = mpv->request.references;
    MpvMacroblockOutput *output;
    int offsets[2];

    mpv_predict_macroblock(mpv, reconstruction->prediction, offsets, &frames[0],
                           &mpv->motion[0]);
    mpv_predict_macroblock(mpv, reconstruction->backward_prediction, offsets,
                           &frames[1], &mpv->motion[1]);
    output = &mpv->blocks;
    mpv_place_blocks(output, mpv, offsets);
    mpv_put_bidirectional(reconstruction, output, mpv->pattern);
}

int mpv_decode_intra_macroblock(MpvHandle *mpv)
{
    MpvBlockState *block;

    memset(mpv->coefficients, 0, sizeof(mpv->coefficients));
    block = &mpv->block;
    block->quantizer = mpv->quantizer;
    block->matrix = mpv->intra_matrix;
    block->non_intra = 0;
    block->dc_table = mpv->dc_table_luma;
    block->dc_predictor = &mpv->dc_predictors[MPV_COMPONENT_Y];
    block->coefficients = mpv->coefficients[0];
    mpv->idct.coded[0] = mpv->decode_intra_block(mpv, block);
    block->coefficients = mpv->coefficients[1];
    mpv->idct.coded[1] = mpv->decode_intra_block(mpv, block);
    block->coefficients = mpv->coefficients[2];
    mpv->idct.coded[2] = mpv->decode_intra_block(mpv, block);
    block->coefficients = mpv->coefficients[3];
    mpv->idct.coded[3] = mpv->decode_intra_block(mpv, block);
    block->dc_table = mpv->dc_table_chroma;
    block->dc_predictor = &mpv->dc_predictors[MPV_COMPONENT_CB];
    block->coefficients = mpv->coefficients[4];
    mpv->idct.coded[4] = mpv->decode_intra_block(mpv, block);
    block->dc_predictor = &mpv->dc_predictors[MPV_COMPONENT_CR];
    block->coefficients = mpv->coefficients[5];
    mpv->idct.coded[5] = mpv->decode_intra_block(mpv, block);
    mpv->idct_all(&mpv->idct);
    return 0;
}

// drop the leading Cb and Cr bits to recover stream order
#define STREAM_PATTERN(pattern) ((pattern) << 2)

int mpv_decode_predicted_macroblock(MpvHandle *mpv)
{
    MpvBlockState *block = &mpv->block;
    int pattern;
    int n;

    block->quantizer = mpv->quantizer;
    block->matrix = mpv->matrix;
    block->non_intra = 1;
    // high bit selects the current block
    pattern = STREAM_PATTERN(mpv->pattern);
    for (n = 0; n < MPV_BLOCKS; n++) {
        if (pattern < 0) {
            block->coefficients = mpv->coefficients[n];
            mpv->idct.coded[n] = mpv->decode_block(mpv, block);
        }
        pattern <<= 1;
    }
    mpv->idct.pattern = STREAM_PATTERN(mpv->pattern);
    mpv->idct_coded(&mpv->idct);
    return 0;
}

void mpv_predict_half_xy(MpvPrediction *prediction)
{
    int row;
    int pitch = prediction->pitch;
    unsigned char *from = prediction->from;
    unsigned char *below = prediction->from_below;
    unsigned char *to = prediction->to;

    for (row = 0; row < MPV_BLOCK_SIDE; row++) {
        to[0] = (from[0] + from[1] + below[0] + below[1] + 2) >> 2;
        to[1] = (from[1] + from[2] + below[1] + below[2] + 2) >> 2;
        to[2] = (from[2] + from[3] + below[2] + below[3] + 2) >> 2;
        to[3] = (from[3] + from[4] + below[3] + below[4] + 2) >> 2;
        to[4] = (from[4] + from[5] + below[4] + below[5] + 2) >> 2;
        to[5] = (from[5] + from[6] + below[5] + below[6] + 2) >> 2;
        to[6] = (from[6] + from[7] + below[6] + below[7] + 2) >> 2;
        to[7] = (from[7] + from[8] + below[7] + below[8] + 2) >> 2;
        from += pitch;
        below += pitch;
        to += MPV_BLOCK_SIDE;
    }
}

// clang-format off
// average eight sample pairs into one output row at ecx
#define AVERAGE_ROW(other, row) \
    __asm { movq mm0, [eax] } \
    __asm { pavgb mm0, other } \
    __asm { movq [ecx + row * 8], mm0 }
// copy eight samples from esi into one output row at edi
#define COPY_BLOCK_ROW(samples, row) \
    __asm { movq samples, [esi] } \
    __asm { movq [edi + row * 8], samples }
// clang-format on

void mpv_predict_half_y(MpvPrediction *prediction)
{
    int pitch = prediction->pitch;
    unsigned char *from = prediction->from;
    unsigned char *below = prediction->from_below;
    unsigned char *to = prediction->to;

    // @asm operand: load stack locals into eax (from), ebx (below), ecx (to)
    // and edx (pitch)
    // clang-format off
    __asm {
        mov eax, from
        mov ebx, below
        mov ecx, to
        mov edx, pitch
    }
#define NEXT_ROW __asm { add eax, edx } __asm { add ebx, edx }
    AVERAGE_ROW([ebx], 0)
    NEXT_ROW
    AVERAGE_ROW([ebx], 1)
    NEXT_ROW
    AVERAGE_ROW([ebx], 2)
    NEXT_ROW
    AVERAGE_ROW([ebx], 3)
    NEXT_ROW
    AVERAGE_ROW([ebx], 4)
    NEXT_ROW
    AVERAGE_ROW([ebx], 5)
    NEXT_ROW
    AVERAGE_ROW([ebx], 6)
    NEXT_ROW
    AVERAGE_ROW([ebx], 7)
#undef NEXT_ROW
    __asm { emms }
    // clang-format on
}

void mpv_predict_half_x(MpvPrediction *prediction)
{
    int pitch = prediction->pitch;
    unsigned char *from = prediction->from;
    unsigned char *to = prediction->to;

    // @asm operand: load stack locals into eax (from), ecx (to) and edx (pitch)
    // clang-format off
    __asm {
        mov eax, from
        mov ecx, to
        mov edx, pitch
    }
    AVERAGE_ROW([eax + 1], 0)
    __asm { add eax, edx }
    AVERAGE_ROW([eax + 1], 1)
    __asm { add eax, edx }
    AVERAGE_ROW([eax + 1], 2)
    __asm { add eax, edx }
    AVERAGE_ROW([eax + 1], 3)
    __asm { add eax, edx }
    AVERAGE_ROW([eax + 1], 4)
    __asm { add eax, edx }
    AVERAGE_ROW([eax + 1], 5)
    __asm { add eax, edx }
    AVERAGE_ROW([eax + 1], 6)
    __asm { add eax, edx }
    AVERAGE_ROW([eax + 1], 7)
    __asm { emms }
    // clang-format on
}

void mpv_predict_full_pel(MpvPrediction *prediction)
{
    unsigned char *from = prediction->from;
    unsigned char *to = prediction->to;
    int pitch = prediction->pitch;

    // @asm operand: load stack locals into esi (from), eax (pitch) and edi (to)
    // clang-format off
    __asm {
        mov esi, from
        mov eax, pitch
        mov edi, to
    }
    COPY_BLOCK_ROW(mm0, 0)
    __asm { add esi, eax }
    COPY_BLOCK_ROW(mm1, 1)
    __asm { add esi, eax }
    COPY_BLOCK_ROW(mm2, 2)
    __asm { add esi, eax }
    COPY_BLOCK_ROW(mm3, 3)
    __asm { add esi, eax }
    COPY_BLOCK_ROW(mm4, 4)
    __asm { add esi, eax }
    COPY_BLOCK_ROW(mm5, 5)
    __asm { add esi, eax }
    COPY_BLOCK_ROW(mm6, 6)
    __asm { add esi, eax }
    COPY_BLOCK_ROW(mm7, 7)
    __asm { emms }
    // clang-format on
}
