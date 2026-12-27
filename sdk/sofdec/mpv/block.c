// each block decoder combines inverse quantization with the scaling step of the
// inverse DCT

#include <string.h>
#include "sofdec/mpv/header.h"
#include "sofdec/mpv/macroblock.h"
#include "sofdec/mpv/mpv.h"

// block_cases_impl.h dispatches on this many bits of lookahead
#define CASE_BITS 9
// escape codes carry a 6-bit prefix, a 6-bit run and an 8- or 16-bit level
#define ESCAPE_LENGTH 20
#define ESCAPE_LONG_LENGTH 28
// 15- to 17-bit codes end with a 4-bit table index and a sign bit
#define LONGEST_TAIL_BITS 5
#define LONGEST_TAIL_MASK ((1 << LONGEST_TAIL_BITS) - 1)
// multiply the doubled level by the quantizer scale and matrix entry, then
// divide by 16. non-intra blocks add one to the doubled level first
#define QUANT_SHIFT 4
#define DC_SCALE 0.125F // intra DC scale

// advance the bit reader, refilling next in big-endian order
#define SKIP(n)                                                                \
    position += (n);                                                           \
    if (position >= 32) {                                                      \
        position -= 32;                                                        \
        cache = next << position;                                              \
        ((unsigned char *)&next)[0] = p[3];                                    \
        ((unsigned char *)&next)[1] = p[2];                                    \
        ((unsigned char *)&next)[2] = p[1];                                    \
        ((unsigned char *)&next)[3] = p[0];                                    \
        p += 4;                                                                \
    } else {                                                                   \
        cache <<= (n);                                                         \
    }

// read ahead 32 bits without advancing
#define PEEK(v)                                                                \
    v = cache;                                                                 \
    if (position != 0) {                                                       \
        v = (next >> (32 - position)) | cache;                                 \
    }

// word starts at the second bit of the escape code. an initial level byte of 0
// or -128 signals a second byte
#define ESCAPE_READ(s, word)                                                   \
    /* @hack spelling: truncating between shifts isolates 14 bits */           \
    entry = (unsigned short)((word) >> 11);                                    \
    entry >>= 2;                                                               \
    (s)->run = (signed char)(entry >> 8);                                      \
    level = (signed char)entry;                                                \
    (s)->length = ESCAPE_LENGTH;                                               \
    if ((level & 0x7f) == 0) {                                                 \
        level = (level * 2) | (unsigned char)((word) >> 5);                    \
        (s)->length = ESCAPE_LONG_LENGTH;                                      \
    }                                                                          \
    if (level < 0) {                                                           \
        level = -level;                                                        \
        (s)->sign = 1;                                                         \
    } else {                                                                   \
        (s)->sign = 0;                                                         \
    }                                                                          \
    (s)->level = level

// skip run zeros, then store one coefficient. MPEG-1 rounds even nonzero
// magnitudes down to the next odd number. all coefficient stores below share
// these three bugs
#define COEF(run, level, negative)                                             \
    /* @bug memory: a run past the end of the block reads scan indices from    \
     * MpvSharedWork.scale. those indices can exceed the bounds of the         \
     * matrix, scale table and coefficient buffer */                           \
    scan += (run) + 1;                                                         \
    code = *scan;                                                              \
    b->last = code;                                                            \
    /* @bug arithmetic: a small custom matrix entry can round the quotient     \
     * to zero. subtracting one then gives a magnitude of one with the         \
     * wrong sign */                                                           \
    /* @bug arithmetic: MPEG-1 requires clamping to [-2048, 2047] before       \
     * scaling */                                                              \
    v = (((b->matrix[code] * b->quantizer * ((level) * 2)) >> QUANT_SHIFT) -   \
         1) |                                                                  \
        1;                                                                     \
    if (negative)                                                              \
        v = -v;                                                                \
    b->coefficients[code] = (float)v * mpv->scale[code]

// long codes and escapes keep the run, level and sign in the block state
#define COEF_HELD()                                                            \
    scan += b->run + 1;                                                        \
    code = *scan;                                                              \
    b->last = code;                                                            \
    v = (((b->matrix[code] * (b->level << 1) * b->quantizer) >> QUANT_SHIFT) - \
         1) |                                                                  \
        1;                                                                     \
    if (b->sign)                                                               \
        v = -v;                                                                \
    /* @hack spelling: both decoders round-trip through double here */         \
    v_float = (float)v;                                                        \
    v_double = v_float;                                                        \
    b->coefficients[code] = (float)v_double * mpv->scale[code]

// 11-, 13- and 14-bit codes use the low bit for the sign and the remaining bits
// for the run and level lookup
#define LONG_CODE(table, n)                                                    \
    b->length = (n);                                                           \
    /* @hack redundant: dispatch already guarantees a leading zero */          \
    code = (code >> (32 - (n))) & ((1 << ((n) - 1)) - 1);                      \
    entry = (table)[code >> 1];                                                \
    b->run = (unsigned char)entry;                                             \
    b->level = (signed char)(entry >> 8);                                      \
    b->sign = code & 1;                                                        \
    SKIP(b->length);                                                           \
    COEF_HELD()

// nine leading zeros are already known. up to two more select the table for a
// 15-, 16- or 17-bit code
#define LONGEST_CODE()                                                         \
    code <<= CASE_BITS;                                                        \
    if ((int)code < 0) {                                                       \
        b->length = 15;                                                        \
        table = mpv->codes_15;                                                 \
        code = (code >> (31 - LONGEST_TAIL_BITS)) & LONGEST_TAIL_MASK;         \
    } else {                                                                   \
        code <<= 1;                                                            \
        if ((int)code < 0) {                                                   \
            b->length = 16;                                                    \
            table = mpv->codes_16;                                             \
            code = (code >> (31 - LONGEST_TAIL_BITS)) & LONGEST_TAIL_MASK;     \
        } else {                                                               \
            b->length = 17;                                                    \
            table = mpv->codes_17;                                             \
            code = (code >> (30 - LONGEST_TAIL_BITS)) & LONGEST_TAIL_MASK;     \
        }                                                                      \
    }                                                                          \
    entry = table[code >> 1];                                                  \
    b->run = (unsigned char)entry;                                             \
    b->level = (signed char)(entry >> 8);                                      \
    b->sign = code & 1;                                                        \
    SKIP(b->length);                                                           \
    COEF_HELD()

#define ESCAPE()                                                               \
    code <<= 1;                                                                \
    ESCAPE_READ(b, code);                                                      \
    COEF_HELD();                                                               \
    SKIP(b->length)

int mpv_decode_intra_block(MpvHandle *mpv, MpvBlockState *state);
int mpv_decode_intra_block_precise(MpvHandle *mpv, MpvBlockState *state);
int mpv_decode_non_intra_block(MpvHandle *mpv, MpvBlockState *state);

const MpvBlockDecodeFunc mpv_block_decoders[3] = {
    mpv_decode_intra_block,
    mpv_decode_intra_block_precise,
    mpv_decode_non_intra_block,
};

// lookahead covers both the DC size code and the differential
#define DC_PEEK_BITS 16
#define DC_STEP 8

int mpv_decode_intra_block(MpvHandle *mpv, MpvBlockState *state)
{
    unsigned int cache = mpv->bits.cache;
    unsigned int next = mpv->bits.next;
    int position = mpv->bits.position;
    char *p = mpv->bits.p;
    unsigned int bits;
    int dc, half, v, level;
    // code starts as lookahead and ends as an index in IDCT order
    unsigned int length, code, entry;
    short *table;
    signed char *scan;
    MpvBlockState *b = state;
    float v_float;
    double v_double;

    MPV_PEEK_BITS(bits, DC_PEEK_BITS);
    length = state->dc_table[bits >> (DC_PEEK_BITS - MPV_DC_INDEX_BITS)];
    dc = MPV_DC_SIZE(length);
    length = MPV_DC_SIZE_LENGTH(length);
    if (dc != 0) {
        // a zero high bit encodes a negative differential as bits + 1 - 2^size
        bits &= mpv->dc_masks[length];
        length += dc;
        bits >>= DC_PEEK_BITS - length;
        half = 1 << (dc - 1);
        if ((bits & half) == 0) {
            bits += 1 - half * 2;
        }
        dc = bits * DC_STEP;
    }
    SKIP(length);
    dc += *state->dc_predictor;
    *state->dc_predictor = dc;
    state->coefficients[0] = (float)dc * DC_SCALE;
    state->first = 0;
    state->last = 0;
    scan = mpv->scan;

    for (;;) {
        PEEK(code);
        switch (code >> (32 - CASE_BITS)) {
#include "sofdec/mpv/block_cases_impl.h"
        }
        break;
    }
    // the sign of the return value distinguishes a single coefficient from a
    // block with multiple coefficients
    v = state->last;
    if (v != state->first) {
        v = -v;
    }
    state->last = v;
    mpv->bits.cache = cache;
    mpv->bits.next = next;
    mpv->bits.position = position;
    mpv->bits.p = p;
    return state->last;
}

// full-precision intra DC uses a differential step of one
int mpv_decode_intra_block_precise(MpvHandle *mpv, MpvBlockState *state)
{
    unsigned int cache = mpv->bits.cache;
    unsigned int next = mpv->bits.next;
    int position = mpv->bits.position;
    char *p = mpv->bits.p;
    unsigned int bits;
    int dc, v, level;
    unsigned int length, code, entry;
    short *table;
    signed char *scan;
    MpvBlockState *b = state;
    float v_float;
    double v_double;

    PEEK(bits);
    entry = state->dc_table[bits >> (32 - MPV_DC_PRECISE_INDEX_BITS)];
    dc = MPV_DC_SIZE(entry);
    length = MPV_DC_SIZE_LENGTH(entry);
    if (dc != 0) {
        // invert the high bit to sign-extend a negative differential and add
        // one for the MPEG-1 negative representation
        bits <<= length;
        length += dc;
        bits = ((int)bits >> 1) ^ 0x80000000;
        dc = ((int)bits >> (31 - dc)) + (bits >> 31);
    }
    SKIP(length);
    dc += *state->dc_predictor;
    *state->dc_predictor = dc;
    state->coefficients[0] = (float)dc * DC_SCALE;
    state->first = 0;
    state->last = 0;
    scan = mpv->scan;

    for (;;) {
        PEEK(code);
        switch (code >> (32 - CASE_BITS)) {
#include "sofdec/mpv/block_cases_impl.h"
        }
        break;
    }
    v = state->last;
    if (v != state->first) {
        v = -v;
    }
    state->last = v;
    mpv->bits.cache = cache;
    mpv->bits.next = next;
    mpv->bits.position = position;
    mpv->bits.p = p;
    return state->last;
}

// non-intra coefficients use 2 * level + 1
#undef COEF
#define COEF(run, level, negative)                                             \
    scan += (run);                                                             \
    b->last = *++scan;                                                         \
    if (negative)                                                              \
        v = -((((b->matrix[b->last] * b->quantizer * ((level) * 2 + 1)) >>     \
                QUANT_SHIFT) -                                                 \
               1) |                                                            \
              1);                                                              \
    else                                                                       \
        v = (((b->matrix[b->last] * b->quantizer * ((level) * 2 + 1)) >>       \
              QUANT_SHIFT) -                                                   \
             1) |                                                              \
            1;                                                                 \
    b->coefficients[b->last] = (float)v * mpv->scale[b->last]

#undef COEF_HELD
#define COEF_HELD()                                                            \
    scan += b->run + 1;                                                        \
    code = *scan;                                                              \
    COEF_STORE()

// the first coefficient may already have an index in code
#define COEF_STORE()                                                           \
    b->last = code;                                                            \
    v = (((b->matrix[code] * b->quantizer * (b->level * 2 + 1)) >>             \
          QUANT_SHIFT) -                                                       \
         1) |                                                                  \
        1;                                                                     \
    if (b->sign)                                                               \
        v = -v;                                                                \
    v_float = (float)v;                                                        \
    v_double = v_float;                                                        \
    b->coefficients[code] = (float)v_double * mpv->scale[code]

// bits starts at the second bit of the first coefficient code. n includes the
// sign bit
#define FIRST_LONG_CODE(table, n)                                              \
    b->length = (n);                                                           \
    code = bits >> (33 - (n));                                                 \
    entry = (table)[code >> 1];                                                \
    b->run = (unsigned char)entry;                                             \
    b->level = (signed char)(entry >> 8);                                      \
    b->sign = code & 1

// 15-, 16- and 17-bit codes have a five-bit tail
#define FIRST_LONGEST_CODE(table, n, shift)                                    \
    b->length = (n);                                                           \
    code = (bits >> (shift)) & LONGEST_TAIL_MASK;                              \
    entry = (table)[code >> 1];                                                \
    b->run = (unsigned char)entry;                                             \
    b->level = (signed char)(entry >> 8);                                      \
    b->sign = code & 1

#define FIRST_ONE_LENGTH 2

// the first coefficient can encode (run 0, level 1) as 1 followed by a sign
// bit. later coefficients use 11 followed by a sign because 10 ends the block
int mpv_decode_non_intra_block(MpvHandle *mpv, MpvBlockState *state)
{
    unsigned int cache, next;
    int position;
    char *p;
    unsigned int bits;
    int v, level;
    unsigned int code, entry;
    short *table;
    signed char *scan;
    MpvBlockState *b = state;
    float v_float;
    double v_double;

    memset(state->coefficients, 0, MPV_COEFFICIENTS * sizeof(float));
    cache = mpv->bits.cache;
    next = mpv->bits.next;
    position = mpv->bits.position;
    p = mpv->bits.p;
    PEEK(bits);
    if ((int)bits < 0) {
        state->sign = (int)(bits << 1) < 0;
        state->level = 1;
        state->run = 0;
        state->length = FIRST_ONE_LENGTH;
    } else {
        // skip the leading zero
        bits <<= 1;
        code = bits >> (33 - CASE_BITS);
        switch (code) {
        case 7:
        case 6:
        case 5:
        case 4:
            FIRST_LONG_CODE(mpv->codes_11, 11);
            break;
        case 3:
        case 2:
            FIRST_LONG_CODE(mpv->codes_13, 13);
            break;
        case 1:
            FIRST_LONG_CODE(mpv->codes_14, 14);
            break;
        case 0:
            bits <<= CASE_BITS - 1;
            if ((int)bits < 0) {
                FIRST_LONGEST_CODE(mpv->codes_15, 15, 31 - LONGEST_TAIL_BITS);
                break;
            }
            bits <<= 1;
            if ((int)bits < 0) {
                FIRST_LONGEST_CODE(mpv->codes_16, 16, 31 - LONGEST_TAIL_BITS);
                break;
            }
            FIRST_LONGEST_CODE(mpv->codes_17, 17, 30 - LONGEST_TAIL_BITS);
            break;
        default:
            entry = mpv->first_codes[code >> 1];
            state->run = (unsigned char)entry;
            if (state->run != MPV_FIRST_CODE_ESCAPE) {
                state->length = entry >> 16;
                state->level = (signed char)(entry >> 8);
                state->sign = (bits >> (33 - state->length)) & 1;
            } else {
                ESCAPE_READ(state, bits);
            }
            break;
        }
    }
    SKIP(b->length);
    scan = mpv->scan + state->run;
    code = *scan;
    state->first = code;
    COEF_STORE();

    for (;;) {
        PEEK(code);
        switch (code >> (32 - CASE_BITS)) {
#include "sofdec/mpv/block_cases_impl.h"
        }
        break;
    }
    v = b->last;
    if (v != b->first) {
        v = -v;
    }
    b->last = v;
    mpv->bits.cache = cache;
    mpv->bits.next = next;
    mpv->bits.position = position;
    mpv->bits.p = p;
    return b->last;
}

void mpv_use_block_decoders(void)
{
    mpv_block_decoders_in_use = mpv_block_decoders;
}
