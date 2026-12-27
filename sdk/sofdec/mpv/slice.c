// slice decoding for I, P and B pictures

#include <limits.h>
#include <sj.h>
#include "sofdec/mpv/header.h"
#include "sofdec/mpv/macroblock.h"
#include "sofdec/mpv/mpv.h"
#include "sofdec/section.h"

// macroblock flags in the high byte, code length in the low byte
#define TYPE_FLAGS(entry) ((entry) >> 8)
#define TYPE_LENGTH(entry) ((unsigned char)(entry))
// coded block pattern in the high byte, code length in the low byte
#define PATTERN_LENGTH(entry) ((unsigned char)(entry))
#define PATTERN_BLOCKS(entry) (((entry) & ~0xf) << 16)

// bit reader locals follow the convention in header.h

// apply each escape directly to the macroblock address. code_increment holds
// the final increment or MPV_INCREMENT_NONE
#define GET_INCREMENT(long_table, short_table, peek_bits, long_bits)           \
    for (;;) {                                                                 \
        MPV_PEEK_BITS(v, peek_bits);                                           \
        if ((v >> (long_bits)) == 0) {                                         \
            v = long_table[v];                                                 \
        } else {                                                               \
            v = short_table[v >> MPV_INCREMENT_SHORT_SHIFT];                   \
        }                                                                      \
        MPV_SKIP_BITS(MPV_INCREMENT_LENGTH(v));                                \
        code_increment = MPV_INCREMENT(v);                                     \
        if (code_increment == MPV_INCREMENT_STUFFING) {                        \
            continue;                                                          \
        }                                                                      \
        if (code_increment != MPV_INCREMENT_ESCAPE) {                          \
            break;                                                             \
        }                                                                      \
        mpv->macroblock += MPV_ESCAPE_INCREMENT;                               \
    }
// consume both vector components before testing either for an invalid code
#define GET_VECTOR(bad, motion)                                                \
    do {                                                                       \
        int x_status;                                                          \
        int y_status;                                                          \
        MPV_BITS_STORE(mpv->bits);                                             \
        x_status = mpv_decode_motion_component(&mpv->bits, &(motion).code,     \
                                               &(motion).vector[0],            \
                                               &(motion).predicted[0]);        \
        y_status = mpv_decode_motion_component(&mpv->bits, &(motion).code,     \
                                               &(motion).vector[1],            \
                                               &(motion).predicted[1]);        \
        MPV_BITS_LOAD(mpv->bits);                                              \
        bad = x_status | y_status;                                             \
    } while (0)
#define CONSUME(used)                                                          \
    SJ_SplitChunk(chunk, used, chunk, &rest);                                  \
    sj->vtbl->PutChunk(sj, SJ_LIN_FREE, chunk);                                \
    sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &rest)

void mpv_decode_intra_slice(MpvHandle *mpv, SJ_OBJ *sj)
{
    SJCK *chunk = &mpv->chunk;
    unsigned int cache;
    unsigned int next;
    int position;
    char *p;
    unsigned int v;
    int previous;
    int code_increment;
    int start_bit;
    int used;

    sj->vtbl->GetChunk(sj, SJ_LIN_DATA, INT_MAX, chunk);
    MPV_BITS_START(chunk->data);
    MPV_SKIP_BITS(mpv->start_bit);
    for (;;) {
        MPV_PEEK_BITS(v, MPV_START_CODE_ZEROS);
        if (v == 0) {
            break;
        }
        previous = mpv->macroblock;
        GET_INCREMENT(mpv_intra_increment_long, mpv_intra_increment_short,
                      MPV_INCREMENT_PEEK_BITS, MPV_INCREMENT_LONG_BITS);
        if (code_increment == MPV_INCREMENT_NONE) {
            break;
        }
        mpv->macroblock += code_increment;
        mpv->type = MPV_INCREMENT_FLAGS(v);
        if (mpv->macroblock > mpv->last_macroblock) {
            break;
        }
        v = mpv->macroblock - previous;
        mpv->x += v;
        while (mpv->x >= mpv->picture.mb_width) {
            mpv->x -= mpv->picture.mb_width;
            mpv->y++;
        }
        if (v == -2) {
            break;
        }
        if (mpv->type & MPVVLC_MB_QUANT) {
            MPV_GET_BITS(v, MPV_QUANTIZER_BITS);
            mpv->quantizer = v;
        }
        MPV_BITS_STORE(mpv->bits);
        mpv->decode[0](mpv);
        mpv->reconstruct_intra(mpv);
        if (mpv->stop) {
            break;
        }
        if (--mpv->countdown <= 0) {
            mpv->countdown = mpv->countdown_start;
            mpv->countdown_func(mpv->countdown_object);
        }
        MPV_BITS_LOAD(mpv->bits);
        // release only whole bytes. resume at start_bit in the first byte of
        // the next chunk
        start_bit = position & 7;
        used = MPV_BYTES_USED(chunk->data, position - start_bit);
        if (mpv->chunk.len - used > MPV_REFILL_BYTES) {
            continue;
        }
        mpv_sj_consume(sj, chunk, used);
        sj->vtbl->GetChunk(sj, SJ_LIN_DATA, INT_MAX, chunk);
        MPV_BITS_START(chunk->data);
        MPV_SKIP_BITS(start_bit);
    }
    mpv_sj_consume(sj, chunk, MPV_BYTES_USED(chunk->data, position));
    mpv_sj_find_start(sj);
}

void mpv_reset_motion_predictors(MpvMotion *motion)
{
    motion->predicted[0] = 0;
    motion->predicted[1] = 0;
    motion->vector[0] = 0;
    motion->vector[1] = 0;
}

// DC is eight times the average sample value. reset to mid-gray
#define DC_PREDICTOR_RESET 1024

void mpv_reset_dc_predictors(MpvHandle *mpv)
{
    mpv->dc_predictors[MPV_COMPONENT_CB] = DC_PREDICTOR_RESET;
    mpv->dc_predictors[MPV_COMPONENT_CR] = DC_PREDICTOR_RESET;
    mpv->dc_predictors[MPV_COMPONENT_Y] = DC_PREDICTOR_RESET;
}

// motion entries store a signed code or MPV_MOTION_NONE in the low byte and the
// length in the high byte
#define MOTION_CODE(entry) ((signed char)(entry))
#define MOTION_LENGTH(entry) ((unsigned char)((entry) >> 8))

// add the motion component to the predictor and wrap within the coded range.
// store the result in *predicted and its half-pixel equivalent in *vector. an
// invalid code returns -1 and leaves both unchanged
static int mpv_decode_motion_component(MpvBits *bits, MpvMotionCode *coding,
                                       int *vector, int *predicted)
{
    unsigned int cache = bits->cache;
    unsigned int next = bits->next;
    int position = bits->position;
    char *p = bits->p;
    int status = 0;
    unsigned int peek;
    unsigned int entry;
    int motion;
    int length;
    int residual;
    int r_size;
    int complement;
    unsigned int i;
    unsigned int word = 0;

    for (i = 0; i < sizeof(cache); i++) {
        word |= cache & (0xffU << (i * 8));
    }
    cache = word;
    MPV_PEEK_BITS(peek, MPV_MOTION_PEEK_BITS);
    if ((peek >> MPV_MOTION_LONG_BITS) == 0) {
        entry = mpv_motion_code_long[peek];
    } else {
        entry = mpv_motion_code_short[peek >> MPV_MOTION_SHORT_SHIFT];
    }
    motion = MOTION_CODE(entry);
    if (motion == MPV_MOTION_NONE) {
        status = -1;
    } else {
        length = MOTION_LENGTH(entry);
        MPV_SKIP_BITS(length);
        if (motion == 0) {
            *vector = *predicted;
        } else {
            if (coding->r_size != 0) {
                // magnitude = (abs(code) - 1) * f + residual + 1
                r_size = coding->r_size;
                MPV_GET_BITS(residual, r_size);
                complement = coding->f - residual - 1;
                motion <<= coding->r_size;
                if (motion > 0) {
                    motion -= complement;
                } else {
                    motion += complement;
                }
            }
            *predicted = *vector =
                ((*predicted + motion) << coding->shift) >> coding->shift;
        }
        if (coding->full_pel) {
            *vector <<= 1;
        }
    }
    MPV_BITS_STORE(*bits);
    return status;
}

void mpv_decode_bidirectional_slice(MpvHandle *mpv, SJ_OBJ *sj)
{
    int first = 1;
    SJCK *chunk = &mpv->chunk;
    SJCK rest;
    unsigned int cache;
    unsigned int next;
    int position;
    char *p;
    unsigned int v;
    int previous;
    int code_increment;
    int bad_vector;
    int start_bit;
    int used;
    MpvMacroblockFunc reconstruct;

    sj->vtbl->GetChunk(sj, SJ_LIN_DATA, INT_MAX, chunk);
    MPV_BITS_START(chunk->data);
    MPV_SKIP_BITS(mpv->start_bit);
    for (;; first = 0) {
        MPV_PEEK_BITS(v, MPV_START_CODE_ZEROS);
        if (v == 0) {
            break;
        }
        previous = mpv->macroblock;
        GET_INCREMENT(mpv_bidirectional_increment_long,
                      mpv_bidirectional_increment_short,
                      MPV_PREDICTED_INCREMENT_PEEK_BITS,
                      MPV_PREDICTED_INCREMENT_LONG_BITS);
        if (code_increment == MPV_INCREMENT_NONE) {
            break;
        }
        mpv->macroblock += code_increment;
        mpv->type = MPV_INCREMENT_FLAGS(v);
        if (mpv->macroblock > mpv->last_macroblock) {
            break;
        }
        v = mpv->macroblock - previous;
        mpv->x += v;
        while (mpv->x >= mpv->picture.mb_width) {
            mpv->x -= mpv->picture.mb_width;
            mpv->y++;
        }
        if (v == -2) {
            break;
        }
        // the first increment positions the slice without reconstructing
        // skipped macroblocks
        if (!first && v > 1) {
            mpv->skip(mpv, v);
            mpv_reset_dc_predictors(mpv);
        }
        if (!(mpv->type & MPVVLC_MB_TYPED)) {
            MPV_PEEK_BITS(v, MPV_BIDIRECTIONAL_TYPE_BITS);
            v = mpv_bidirectional_type[v];
            mpv->type = TYPE_FLAGS(v);
            MPV_SKIP_BITS(TYPE_LENGTH(v));
        }
        if (mpv->type & MPVVLC_MB_QUANT) {
            MPV_GET_BITS(v, MPV_QUANTIZER_BITS);
            mpv->quantizer = v;
        }
        if (mpv->type & MPVVLC_MB_FORWARD) {
            GET_VECTOR(bad_vector, mpv->motion[0]);
            if (bad_vector) {
                break;
            }
        }
        if (mpv->type & MPVVLC_MB_BACKWARD) {
            GET_VECTOR(bad_vector, mpv->motion[1]);
            if (bad_vector) {
                break;
            }
        }
        if (mpv->type & MPVVLC_MB_PATTERN) {
            MPV_PEEK_BITS(v, MPV_PATTERN_BITS);
            v = mpv_coded_block_pattern[v];
            mpv->pattern = PATTERN_BLOCKS(v);
            MPV_SKIP_BITS(PATTERN_LENGTH(v));
        } else {
            mpv->pattern = 0;
        }
        MPV_BITS_STORE(mpv->bits);
        if (mpv->type & MPVVLC_MB_INTRA) {
            mpv->decode[0](mpv);
            mpv->reconstruct_intra(mpv);
            mpv_reset_motion_predictors(&mpv->motion[0]);
            mpv_reset_motion_predictors(&mpv->motion[1]);
        } else {
            // skipped B macroblocks reuse this mode with the current vectors
            // and no residual
            reconstruct =
                mpv->reconstruct_predicted[MPV_PREDICTED_INDEX(mpv->type)];
            mpv->reconstruct_predicted[0] = reconstruct;
            if (mpv->pattern) {
                mpv->decode[1](mpv);
            }
            reconstruct(mpv);
            mpv_reset_dc_predictors(mpv);
        }
        if (mpv->stop) {
            break;
        }
        if (--mpv->countdown <= 0) {
            mpv->countdown = mpv->countdown_start;
            mpv->countdown_func(mpv->countdown_object);
        }
        MPV_BITS_LOAD(mpv->bits);
        start_bit = position & 7;
        used = MPV_BYTES_USED(chunk->data, position - start_bit);
        if (mpv->chunk.len - used > MPV_REFILL_BYTES) {
            continue;
        }
        CONSUME(used);
        sj->vtbl->GetChunk(sj, SJ_LIN_DATA, INT_MAX, chunk);
        MPV_BITS_START(chunk->data);
        MPV_SKIP_BITS(start_bit);
    }
    CONSUME(MPV_BYTES_USED(chunk->data, position));
    mpv_sj_find_start(sj);
}

void mpv_decode_predicted_slice(MpvHandle *mpv, SJ_OBJ *sj)
{
    int first = 1;
    SJCK *chunk = &mpv->chunk;
    SJCK rest;
    unsigned int cache;
    unsigned int next;
    int position;
    char *p;
    unsigned int v;
    int previous;
    int code_increment;
    int bad_vector;
    int start_bit;
    int used;

    sj->vtbl->GetChunk(sj, SJ_LIN_DATA, INT_MAX, chunk);
    MPV_BITS_START(chunk->data);
    MPV_SKIP_BITS(mpv->start_bit);
    for (;; first = 0) {
        MPV_PEEK_BITS(v, MPV_START_CODE_ZEROS);
        if (v == 0) {
            break;
        }
        previous = mpv->macroblock;
        GET_INCREMENT(mpv_predicted_increment_long,
                      mpv_predicted_increment_short,
                      MPV_PREDICTED_INCREMENT_PEEK_BITS,
                      MPV_PREDICTED_INCREMENT_LONG_BITS);
        if (code_increment == MPV_INCREMENT_NONE) {
            break;
        }
        mpv->macroblock += code_increment;
        mpv->type = MPV_INCREMENT_FLAGS(v);
        if (mpv->macroblock > mpv->last_macroblock) {
            break;
        }
        v = mpv->macroblock - previous;
        mpv->x += v;
        while (mpv->x >= mpv->picture.mb_width) {
            mpv->x -= mpv->picture.mb_width;
            mpv->y++;
        }
        if (v == -2) {
            break;
        }
        // the first increment positions the slice
        if (!first && v > 1) {
            mpv->skip(mpv, v);
            mpv_reset_motion_predictors(&mpv->motion[0]);
            mpv_reset_dc_predictors(mpv);
        }
        if (!(mpv->type & MPVVLC_MB_TYPED)) {
            MPV_PEEK_BITS(v, MPV_PREDICTED_TYPE_BITS);
            v = mpv_predicted_type[v];
            mpv->type = TYPE_FLAGS(v);
            MPV_SKIP_BITS(TYPE_LENGTH(v));
        }
        if (mpv->type & MPVVLC_MB_QUANT) {
            MPV_GET_BITS(v, MPV_QUANTIZER_BITS);
            mpv->quantizer = v;
        }
        if (mpv->type & MPVVLC_MB_FORWARD) {
            GET_VECTOR(bad_vector, mpv->motion[0]);
            if (bad_vector) {
                break;
            }
        } else {
            mpv_reset_motion_predictors(&mpv->motion[0]);
        }
        if (mpv->type & MPVVLC_MB_PATTERN) {
            MPV_PEEK_BITS(v, MPV_PATTERN_BITS);
            v = mpv_coded_block_pattern[v];
            mpv->pattern = PATTERN_BLOCKS(v);
            MPV_SKIP_BITS(PATTERN_LENGTH(v));
        } else {
            mpv->pattern = 0;
        }
        MPV_BITS_STORE(mpv->bits);
        if (mpv->type & MPVVLC_MB_INTRA) {
            mpv->decode[0](mpv);
            mpv->reconstruct_intra(mpv);
        } else {
            // a missing vector in a predicted P macroblock implies zero motion
            if (mpv->pattern) {
                mpv->decode[1](mpv);
            }
            mpv->reconstruct_predicted[MPV_PREDICTED_INDEX(MPVVLC_MB_FORWARD)](
                mpv);
            mpv_reset_dc_predictors(mpv);
        }
        if (mpv->stop) {
            break;
        }
        if (--mpv->countdown <= 0) {
            mpv->countdown = mpv->countdown_start;
            mpv->countdown_func(mpv->countdown_object);
        }
        MPV_BITS_LOAD(mpv->bits);
        start_bit = position & 7;
        used = MPV_BYTES_USED(chunk->data, position - start_bit);
        if (mpv->chunk.len - used > MPV_REFILL_BYTES) {
            continue;
        }
        CONSUME(used);
        sj->vtbl->GetChunk(sj, SJ_LIN_DATA, INT_MAX, chunk);
        MPV_BITS_START(chunk->data);
        MPV_SKIP_BITS(start_bit);
    }
    CONSUME(MPV_BYTES_USED(chunk->data, position));
    mpv_sj_find_start(sj);
}
