// variable-length code tables for the MPEG-1 decoder

#include <stddef.h>
#include "sofdec/mpv/macroblock.h"
#include "sofdec/mpv/mpv.h"

// a typed entry decodes the address increment and macroblock type in one
// lookup. length counts both codes
#define INCREMENT(increment, length, flags)                                    \
    ((increment) << 4 | (flags) << 10 | (length))
#define TYPED(increment, length, flags)                                        \
    INCREMENT(increment, length, MPVVLC_MB_TYPED | (flags))
#define INCREMENT_NONE_ENTRY INCREMENT(MPV_INCREMENT_NONE, 0, 0)
#define INCREMENT_ESCAPE_ENTRY INCREMENT(MPV_INCREMENT_ESCAPE, 11, 0)
#define INCREMENT_STUFFING_ENTRY INCREMENT(MPV_INCREMENT_STUFFING, 11, 0)

#define TYPE(flags, length) ((flags) << 8 | (length))

// the low byte holds the code length. the high byte repeats the two chroma bits
// so the decoder can read the pattern in either stream or output order
#define PATTERN(pattern, length)                                               \
    ((((pattern) << 6 | (pattern)) & 0xff) << 8 | (length))

#define DC_SIZE_ENTRY(size, length) ((size) << 4 | (length))

#define WORDS(table) (sizeof(table) / sizeof(int))

// fill n entries and advance p to the next free slot
#define FILL(p, n, value)                                                      \
    do {                                                                       \
        short v = (value);                                                     \
        int j;                                                                 \
        for (j = 0; j < (n); j++) {                                            \
            (p)[j] = v;                                                        \
        }                                                                      \
        (p) += (n);                                                            \
    } while (0)

// index by the four bits after the first set bit, or three bits for an 11-bit
// code. the low byte holds the run and the high byte holds the level. lengths
// include the sign bit
const short mpv_coefficient_codes_17_table[16] = {
#include "sofdec/mpv/vlc/mpv_coefficient_codes_17_table.inc"
};

const short mpv_coefficient_codes_16_table[16] = {
#include "sofdec/mpv/vlc/mpv_coefficient_codes_16_table.inc"
};

const short mpv_coefficient_codes_15_table[16] = {
#include "sofdec/mpv/vlc/mpv_coefficient_codes_15_table.inc"
};

const short mpv_coefficient_codes_14_table[16] = {
#include "sofdec/mpv/vlc/mpv_coefficient_codes_14_table.inc"
};

const short mpv_coefficient_codes_13_table[16] = {
#include "sofdec/mpv/vlc/mpv_coefficient_codes_13_table.inc"
};

const short mpv_coefficient_codes_11_table[8] = {
#include "sofdec/mpv/vlc/mpv_coefficient_codes_11_table.inc"
};

#define INTRA_LONG_ENTRIES (1 << MPV_INCREMENT_LONG_BITS)
#define INTRA_SHORT_ENTRIES                                                    \
    (1 << (MPV_INCREMENT_PEEK_BITS - MPV_INCREMENT_SHORT_SHIFT))
#define PREDICTED_LONG_ENTRIES (1 << MPV_PREDICTED_INCREMENT_LONG_BITS)
#define PREDICTED_SHORT_ENTRIES                                                \
    (1 << (MPV_PREDICTED_INCREMENT_PEEK_BITS - MPV_INCREMENT_SHORT_SHIFT))
#define MOTION_LONG_ENTRIES (1 << MPV_MOTION_LONG_BITS)
#define MOTION_SHORT_ENTRIES                                                   \
    (1 << (MPV_MOTION_PEEK_BITS - MPV_MOTION_SHORT_SHIFT))
#define DC_ENTRIES (1 << MPV_DC_INDEX_BITS)
#define DC_PRECISE_ENTRIES (1 << MPV_DC_PRECISE_INDEX_BITS)

unsigned char mpv_dc_size_chrominance_precise_table[DC_PRECISE_ENTRIES] = {0};

short mpv_coded_block_pattern_table[1 << MPV_PATTERN_BITS] = {0};

int mpv_first_coefficient_codes_table[0x80] = {0};

short mpv_bidirectional_increment_long_table[PREDICTED_LONG_ENTRIES] = {0};

short mpv_bidirectional_type_table[1 << MPV_BIDIRECTIONAL_TYPE_BITS] = {0};

short mpv_motion_code_long_table[MOTION_LONG_ENTRIES] = {0};

short mpv_predicted_increment_short_table[PREDICTED_SHORT_ENTRIES] = {0};

short mpv_intra_increment_short_table[INTRA_SHORT_ENTRIES] = {0};

short mpv_motion_code_short_table[MOTION_SHORT_ENTRIES] = {0};

short mpv_predicted_type_table[1 << MPV_PREDICTED_TYPE_BITS] = {0};

unsigned char mpv_dc_size_luminance_table[DC_ENTRIES] = {0};

short mpv_bidirectional_increment_short_table[PREDICTED_SHORT_ENTRIES] = {0};

unsigned char mpv_dc_size_chrominance_table[DC_ENTRIES] = {0};

unsigned char mpv_dc_size_luminance_precise_table[DC_PRECISE_ENTRIES] = {0};

short mpv_intra_increment_long_table[INTRA_LONG_ENTRIES] = {0};

short mpv_predicted_increment_long_table[PREDICTED_LONG_ENTRIES] = {0};

unsigned char *mpv_coefficient_codes_15;

unsigned char *mpv_coefficient_codes_16;

short *mpv_motion_code_short;

short *mpv_predicted_type;

short *mpv_bidirectional_increment_short;

short *mpv_bidirectional_increment_long;

unsigned char *mpv_dc_size_luminance;

short *mpv_intra_increment_short;

short *mpv_predicted_increment_short;

short *mpv_predicted_increment_long;

short *mpv_bidirectional_type;

unsigned char *mpv_coefficient_codes_13;

unsigned char *mpv_dc_size_chrominance_precise;

short *mpv_coded_block_pattern;

unsigned char *mpv_dc_size_chrominance;

short *mpv_intra_increment_long;

short *mpv_motion_code_long;

unsigned char *mpv_coefficient_codes_11;

unsigned char *mpv_dc_size_luminance_precise;

unsigned char *mpv_coefficient_codes_17;

unsigned char *mpv_coefficient_codes_14;

unsigned char *mpv_first_coefficient_codes;

static void mpv_make_intra_increment_tables(void)
{
    int i;
    short *p;
    for (i = 0; i < 16; i++) {
        mpv_intra_increment_long_table[i] = INCREMENT_NONE_ENTRY;
    }
    for (i = 16; i < 18; i++) {
        mpv_intra_increment_long_table[i] = INCREMENT_ESCAPE_ENTRY;
    }
    for (i = 18; i < 30; i++) {
        mpv_intra_increment_long_table[i] = INCREMENT_NONE_ENTRY;
    }
    for (i = 30; i < 32; i++) {
        mpv_intra_increment_long_table[i] = INCREMENT_STUFFING_ENTRY;
    }
    for (i = 32; i < 48; i++) {
        mpv_intra_increment_long_table[i] = INCREMENT_NONE_ENTRY;
    }
    p = &mpv_intra_increment_long_table[48];
    for (i = 33; i >= 22; i--) {
        *p++ = INCREMENT(i, 11 + 2, MPVVLC_MB_INTRA | MPVVLC_MB_QUANT);
        *p++ = INCREMENT(i, 11 + 1, MPVVLC_MB_INTRA);
    }
    for (i = 21; i >= 16; i--) {
        FILL(p, 2, INCREMENT(i, 10 + 2, MPVVLC_MB_INTRA | MPVVLC_MB_QUANT));
        FILL(p, 2, INCREMENT(i, 10 + 1, MPVVLC_MB_INTRA));
    }
    for (i = 15; i >= 10; i--) {
        FILL(p, 8, INCREMENT(i, 8 + 2, MPVVLC_MB_INTRA | MPVVLC_MB_QUANT));
        FILL(p, 8, INCREMENT(i, 8 + 1, MPVVLC_MB_INTRA));
    }
    for (i = 9; i >= 8; i--) {
        FILL(p, 16, INCREMENT(i, 7 + 2, MPVVLC_MB_INTRA | MPVVLC_MB_QUANT));
        FILL(p, 16, INCREMENT(i, 7 + 1, MPVVLC_MB_INTRA));
    }
    for (i = 0; i < 4; i++) {
        mpv_intra_increment_short_table[i] = INCREMENT_NONE_ENTRY;
    }
    p = &mpv_intra_increment_short_table[4];
    for (i = 7; i >= 6; i--) {
        FILL(p, 1, INCREMENT(i, 5 + 2, MPVVLC_MB_INTRA | MPVVLC_MB_QUANT));
        FILL(p, 1, INCREMENT(i, 5 + 1, MPVVLC_MB_INTRA));
    }
    for (i = 5; i >= 4; i--) {
        FILL(p, 2, INCREMENT(i, 4 + 2, MPVVLC_MB_INTRA | MPVVLC_MB_QUANT));
        FILL(p, 2, INCREMENT(i, 4 + 1, MPVVLC_MB_INTRA));
    }
    for (i = 3; i >= 2; i--) {
        FILL(p, 4, INCREMENT(i, 3 + 2, MPVVLC_MB_INTRA | MPVVLC_MB_QUANT));
        FILL(p, 4, INCREMENT(i, 3 + 1, MPVVLC_MB_INTRA));
    }
    FILL(p, 16, INCREMENT(1, 1 + 2, MPVVLC_MB_INTRA | MPVVLC_MB_QUANT));
    FILL(p, 16, INCREMENT(1, 1 + 1, MPVVLC_MB_INTRA));
}

static void mpv_make_predicted_increment_tables(void)
{
    int i;
    short *p;
    for (i = 0; i < 8; i++) {
        mpv_predicted_increment_long_table[i] = INCREMENT_NONE_ENTRY;
    }
    mpv_predicted_increment_long_table[8] = INCREMENT_ESCAPE_ENTRY;
    for (i = 9; i < 15; i++) {
        mpv_predicted_increment_long_table[i] = INCREMENT_NONE_ENTRY;
    }
    mpv_predicted_increment_long_table[15] = INCREMENT_STUFFING_ENTRY;
    for (i = 16; i < 24; i++) {
        mpv_predicted_increment_long_table[i] = INCREMENT_NONE_ENTRY;
    }
    p = &mpv_predicted_increment_long_table[24];
    for (i = 33; i >= 22; i--) {
        *p++ = INCREMENT(i, 11, 0);
    }
    for (i = 21; i >= 16; i--) {
        *p++ = INCREMENT(i, 10, 0);
        *p++ = TYPED(i, 10 + 1, MPVVLC_MB_FORWARD | MPVVLC_MB_PATTERN);
    }
    for (i = 15; i >= 10; i--) {
        *p++ = INCREMENT(i, 8, 0);
        *p++ = TYPED(i, 8 + 3, MPVVLC_MB_FORWARD);
        *p++ = TYPED(i, 8 + 2, MPVVLC_MB_PATTERN);
        *p++ = TYPED(i, 8 + 2, MPVVLC_MB_PATTERN);
        *p++ = TYPED(i, 8 + 1, MPVVLC_MB_FORWARD | MPVVLC_MB_PATTERN);
        *p++ = TYPED(i, 8 + 1, MPVVLC_MB_FORWARD | MPVVLC_MB_PATTERN);
        *p++ = TYPED(i, 8 + 1, MPVVLC_MB_FORWARD | MPVVLC_MB_PATTERN);
        *p++ = TYPED(i, 8 + 1, MPVVLC_MB_FORWARD | MPVVLC_MB_PATTERN);
    }
    for (i = 9; i >= 8; i--) {
        *p++ = INCREMENT(i, 7, 0);
        *p++ = INCREMENT(i, 7, 0);
        *p++ = TYPED(i, 7 + 3, MPVVLC_MB_FORWARD);
        *p++ = TYPED(i, 7 + 3, MPVVLC_MB_FORWARD);
        *p++ = TYPED(i, 7 + 2, MPVVLC_MB_PATTERN);
        *p++ = TYPED(i, 7 + 2, MPVVLC_MB_PATTERN);
        *p++ = TYPED(i, 7 + 2, MPVVLC_MB_PATTERN);
        *p++ = TYPED(i, 7 + 2, MPVVLC_MB_PATTERN);
        *p++ = TYPED(i, 7 + 1, MPVVLC_MB_FORWARD | MPVVLC_MB_PATTERN);
        *p++ = TYPED(i, 7 + 1, MPVVLC_MB_FORWARD | MPVVLC_MB_PATTERN);
        *p++ = TYPED(i, 7 + 1, MPVVLC_MB_FORWARD | MPVVLC_MB_PATTERN);
        *p++ = TYPED(i, 7 + 1, MPVVLC_MB_FORWARD | MPVVLC_MB_PATTERN);
        *p++ = TYPED(i, 7 + 1, MPVVLC_MB_FORWARD | MPVVLC_MB_PATTERN);
        *p++ = TYPED(i, 7 + 1, MPVVLC_MB_FORWARD | MPVVLC_MB_PATTERN);
        *p++ = TYPED(i, 7 + 1, MPVVLC_MB_FORWARD | MPVVLC_MB_PATTERN);
        *p++ = TYPED(i, 7 + 1, MPVVLC_MB_FORWARD | MPVVLC_MB_PATTERN);
    }
    for (i = 0; i < 2; i++) {
        mpv_predicted_increment_short_table[i] = INCREMENT_NONE_ENTRY;
    }
    p = &mpv_predicted_increment_short_table[2];
    for (i = 7; i >= 6; i--) {
        *p++ = INCREMENT(i, 5, 0);
    }
    for (i = 5; i >= 4; i--) {
        *p++ = INCREMENT(i, 4, 0);
        *p++ = TYPED(i, 4 + 1, MPVVLC_MB_FORWARD | MPVVLC_MB_PATTERN);
    }
    for (i = 3; i >= 2; i--) {
        *p++ = INCREMENT(i, 3, 0);
        *p++ = TYPED(i, 3 + 2, MPVVLC_MB_PATTERN);
        *p++ = TYPED(i, 3 + 1, MPVVLC_MB_FORWARD | MPVVLC_MB_PATTERN);
        *p++ = TYPED(i, 3 + 1, MPVVLC_MB_FORWARD | MPVVLC_MB_PATTERN);
    }
    *p++ = INCREMENT(1, 1, 0);
    *p++ = INCREMENT(1, 1, 0);
    *p++ = TYPED(1, 1 + 3, MPVVLC_MB_FORWARD);
    *p++ = TYPED(1, 1 + 3, MPVVLC_MB_FORWARD);
    *p++ = TYPED(1, 1 + 2, MPVVLC_MB_PATTERN);
    *p++ = TYPED(1, 1 + 2, MPVVLC_MB_PATTERN);
    *p++ = TYPED(1, 1 + 2, MPVVLC_MB_PATTERN);
    *p++ = TYPED(1, 1 + 2, MPVVLC_MB_PATTERN);
    *p++ = TYPED(1, 1 + 1, MPVVLC_MB_FORWARD | MPVVLC_MB_PATTERN);
    *p++ = TYPED(1, 1 + 1, MPVVLC_MB_FORWARD | MPVVLC_MB_PATTERN);
    *p++ = TYPED(1, 1 + 1, MPVVLC_MB_FORWARD | MPVVLC_MB_PATTERN);
    *p++ = TYPED(1, 1 + 1, MPVVLC_MB_FORWARD | MPVVLC_MB_PATTERN);
    *p++ = TYPED(1, 1 + 1, MPVVLC_MB_FORWARD | MPVVLC_MB_PATTERN);
    *p++ = TYPED(1, 1 + 1, MPVVLC_MB_FORWARD | MPVVLC_MB_PATTERN);
    *p++ = TYPED(1, 1 + 1, MPVVLC_MB_FORWARD | MPVVLC_MB_PATTERN);
    *p++ = TYPED(1, 1 + 1, MPVVLC_MB_FORWARD | MPVVLC_MB_PATTERN);
}

static void mpv_make_bidirectional_increment_tables(void)
{
    int i;
    short *p;
    for (i = 0; i < 8; i++) {
        mpv_bidirectional_increment_long_table[i] = INCREMENT_NONE_ENTRY;
    }
    mpv_bidirectional_increment_long_table[8] = INCREMENT_ESCAPE_ENTRY;
    for (i = 9; i < 15; i++) {
        mpv_bidirectional_increment_long_table[i] = INCREMENT_NONE_ENTRY;
    }
    mpv_bidirectional_increment_long_table[15] = INCREMENT_STUFFING_ENTRY;
    for (i = 16; i < 24; i++) {
        mpv_bidirectional_increment_long_table[i] = INCREMENT_NONE_ENTRY;
    }
    p = &mpv_bidirectional_increment_long_table[24];
    for (i = 33; i >= 22; i--) {
        *p++ = INCREMENT(i, 11, 0);
    }
    for (i = 21; i >= 16; i--) {
        *p++ = INCREMENT(i, 10, 0);
        *p++ = INCREMENT(i, 10, 0);
    }
    for (i = 15; i >= 10; i--) {
        *p++ = INCREMENT(i, 8, 0);
        *p++ = INCREMENT(i, 8, 0);
        *p++ = TYPED(i, 8 + 3, MPVVLC_MB_BACKWARD);
        *p++ = TYPED(i, 8 + 3, MPVVLC_MB_BACKWARD | MPVVLC_MB_PATTERN);
        *p++ = TYPED(i, 8 + 2, MPVVLC_MB_FORWARD | MPVVLC_MB_BACKWARD);
        *p++ = TYPED(i, 8 + 2, MPVVLC_MB_FORWARD | MPVVLC_MB_BACKWARD);
        *p++ =
            TYPED(i, 8 + 2,
                  MPVVLC_MB_FORWARD | MPVVLC_MB_BACKWARD | MPVVLC_MB_PATTERN);
        *p++ =
            TYPED(i, 8 + 2,
                  MPVVLC_MB_FORWARD | MPVVLC_MB_BACKWARD | MPVVLC_MB_PATTERN);
    }
    for (i = 9; i >= 8; i--) {
        *p++ = INCREMENT(i, 7, 0);
        *p++ = INCREMENT(i, 7, 0);
        *p++ = TYPED(i, 7 + 4, MPVVLC_MB_FORWARD);
        *p++ = TYPED(i, 7 + 4, MPVVLC_MB_FORWARD | MPVVLC_MB_PATTERN);
        *p++ = TYPED(i, 7 + 3, MPVVLC_MB_BACKWARD);
        *p++ = TYPED(i, 7 + 3, MPVVLC_MB_BACKWARD);
        *p++ = TYPED(i, 7 + 3, MPVVLC_MB_BACKWARD | MPVVLC_MB_PATTERN);
        *p++ = TYPED(i, 7 + 3, MPVVLC_MB_BACKWARD | MPVVLC_MB_PATTERN);
        *p++ = TYPED(i, 7 + 2, MPVVLC_MB_FORWARD | MPVVLC_MB_BACKWARD);
        *p++ = TYPED(i, 7 + 2, MPVVLC_MB_FORWARD | MPVVLC_MB_BACKWARD);
        *p++ = TYPED(i, 7 + 2, MPVVLC_MB_FORWARD | MPVVLC_MB_BACKWARD);
        *p++ = TYPED(i, 7 + 2, MPVVLC_MB_FORWARD | MPVVLC_MB_BACKWARD);
        *p++ =
            TYPED(i, 7 + 2,
                  MPVVLC_MB_FORWARD | MPVVLC_MB_BACKWARD | MPVVLC_MB_PATTERN);
        *p++ =
            TYPED(i, 7 + 2,
                  MPVVLC_MB_FORWARD | MPVVLC_MB_BACKWARD | MPVVLC_MB_PATTERN);
        *p++ =
            TYPED(i, 7 + 2,
                  MPVVLC_MB_FORWARD | MPVVLC_MB_BACKWARD | MPVVLC_MB_PATTERN);
        *p++ =
            TYPED(i, 7 + 2,
                  MPVVLC_MB_FORWARD | MPVVLC_MB_BACKWARD | MPVVLC_MB_PATTERN);
    }
    for (i = 0; i < 2; i++) {
        mpv_bidirectional_increment_short_table[i] = INCREMENT_NONE_ENTRY;
    }
    p = &mpv_bidirectional_increment_short_table[2];
    for (i = 7; i >= 6; i--) {
        *p++ = INCREMENT(i, 5, 0);
    }
    for (i = 5; i >= 4; i--) {
        *p++ = INCREMENT(i, 4, 0);
        *p++ = INCREMENT(i, 4, 0);
    }
    for (i = 3; i >= 2; i--) {
        *p++ = INCREMENT(i, 3, 0);
        *p++ = INCREMENT(i, 3, 0);
        *p++ = TYPED(i, 3 + 2, MPVVLC_MB_FORWARD | MPVVLC_MB_BACKWARD);
        *p++ =
            TYPED(i, 3 + 2,
                  MPVVLC_MB_FORWARD | MPVVLC_MB_BACKWARD | MPVVLC_MB_PATTERN);
    }
    *p++ = INCREMENT(1, 1, 0);
    *p++ = INCREMENT(1, 1, 0);
    *p++ = TYPED(1, 1 + 4, MPVVLC_MB_FORWARD);
    *p++ = TYPED(1, 1 + 4, MPVVLC_MB_FORWARD | MPVVLC_MB_PATTERN);
    *p++ = TYPED(1, 1 + 3, MPVVLC_MB_BACKWARD);
    *p++ = TYPED(1, 1 + 3, MPVVLC_MB_BACKWARD);
    *p++ = TYPED(1, 1 + 3, MPVVLC_MB_BACKWARD | MPVVLC_MB_PATTERN);
    *p++ = TYPED(1, 1 + 3, MPVVLC_MB_BACKWARD | MPVVLC_MB_PATTERN);
    *p++ = TYPED(1, 1 + 2, MPVVLC_MB_FORWARD | MPVVLC_MB_BACKWARD);
    *p++ = TYPED(1, 1 + 2, MPVVLC_MB_FORWARD | MPVVLC_MB_BACKWARD);
    *p++ = TYPED(1, 1 + 2, MPVVLC_MB_FORWARD | MPVVLC_MB_BACKWARD);
    *p++ = TYPED(1, 1 + 2, MPVVLC_MB_FORWARD | MPVVLC_MB_BACKWARD);
    *p++ = TYPED(1, 1 + 2,
                 MPVVLC_MB_FORWARD | MPVVLC_MB_BACKWARD | MPVVLC_MB_PATTERN);
    *p++ = TYPED(1, 1 + 2,
                 MPVVLC_MB_FORWARD | MPVVLC_MB_BACKWARD | MPVVLC_MB_PATTERN);
    *p++ = TYPED(1, 1 + 2,
                 MPVVLC_MB_FORWARD | MPVVLC_MB_BACKWARD | MPVVLC_MB_PATTERN);
    *p++ = TYPED(1, 1 + 2,
                 MPVVLC_MB_FORWARD | MPVVLC_MB_BACKWARD | MPVVLC_MB_PATTERN);
}

static void mpv_make_predicted_type_table(void)
{
    int i;
    mpv_predicted_type_table[0] = TYPE(MPVVLC_MB_INTRA | MPVVLC_MB_QUANT, 6);
    mpv_predicted_type_table[1] = TYPE(MPVVLC_MB_PATTERN | MPVVLC_MB_QUANT, 5);
    mpv_predicted_type_table[2] =
        TYPE(MPVVLC_MB_FORWARD | MPVVLC_MB_PATTERN | MPVVLC_MB_QUANT, 5);
    mpv_predicted_type_table[3] = TYPE(MPVVLC_MB_INTRA, 5);
    for (i = 4; i < 8; i++) {
        mpv_predicted_type_table[i] = TYPE(MPVVLC_MB_FORWARD, 3);
    }
    for (i = 8; i < 16; i++) {
        mpv_predicted_type_table[i] = TYPE(MPVVLC_MB_PATTERN, 2);
    }
    for (i = 16; i < 32; i++) {
        mpv_predicted_type_table[i] =
            TYPE(MPVVLC_MB_FORWARD | MPVVLC_MB_PATTERN, 1);
    }
}

// invalid macroblock type prefix
#define TYPE_NONE                                                              \
    TYPE(MPVVLC_MB_INTRA | MPVVLC_MB_PATTERN | MPVVLC_MB_BACKWARD |            \
             MPVVLC_MB_FORWARD | MPVVLC_MB_QUANT,                              \
         0)

static void mpv_make_bidirectional_type_table(void)
{
    int i;
    mpv_bidirectional_type_table[0] = TYPE_NONE;
    mpv_bidirectional_type_table[1] =
        TYPE(MPVVLC_MB_INTRA | MPVVLC_MB_QUANT, 6);
    mpv_bidirectional_type_table[2] =
        TYPE(MPVVLC_MB_BACKWARD | MPVVLC_MB_PATTERN | MPVVLC_MB_QUANT, 6);
    mpv_bidirectional_type_table[3] =
        TYPE(MPVVLC_MB_FORWARD | MPVVLC_MB_PATTERN | MPVVLC_MB_QUANT, 6);
    for (i = 4; i < 6; i++) {
        mpv_bidirectional_type_table[i] =
            TYPE(MPVVLC_MB_FORWARD | MPVVLC_MB_BACKWARD | MPVVLC_MB_PATTERN |
                     MPVVLC_MB_QUANT,
                 5);
    }
    for (i = 6; i < 8; i++) {
        mpv_bidirectional_type_table[i] = TYPE(MPVVLC_MB_INTRA, 5);
    }
    for (i = 8; i < 12; i++) {
        mpv_bidirectional_type_table[i] = TYPE(MPVVLC_MB_FORWARD, 4);
    }
    for (i = 12; i < 16; i++) {
        mpv_bidirectional_type_table[i] =
            TYPE(MPVVLC_MB_FORWARD | MPVVLC_MB_PATTERN, 4);
    }
    for (i = 16; i < 24; i++) {
        mpv_bidirectional_type_table[i] = TYPE(MPVVLC_MB_BACKWARD, 3);
    }
    for (i = 24; i < 32; i++) {
        mpv_bidirectional_type_table[i] =
            TYPE(MPVVLC_MB_BACKWARD | MPVVLC_MB_PATTERN, 3);
    }
    for (i = 32; i < 48; i++) {
        mpv_bidirectional_type_table[i] =
            TYPE(MPVVLC_MB_FORWARD | MPVVLC_MB_BACKWARD, 2);
    }
    for (i = 48; i < 64; i++) {
        mpv_bidirectional_type_table[i] =
            TYPE(MPVVLC_MB_FORWARD | MPVVLC_MB_BACKWARD | MPVVLC_MB_PATTERN, 2);
    }
}

// motion codes range from -16 to 16. length includes the sign bit
#define MOTION(code, length) (((code) & 0xff) | (length) << 8)

static void mpv_make_motion_code_tables(void)
{
    int i;
    short *p;
    for (i = 0; i < 24; i++) {
        mpv_motion_code_long_table[i] = MOTION(MPV_MOTION_NONE, 0);
    }
    p = &mpv_motion_code_long_table[24];
    for (i = 16; i >= 11; i--) {
        FILL(p, 1, MOTION(i, 11));
        FILL(p, 1, MOTION(-i, 11));
    }
    for (i = 10; i >= 8; i--) {
        FILL(p, 2, MOTION(i, 10));
        FILL(p, 2, MOTION(-i, 10));
    }
    for (i = 7; i >= 5; i--) {
        FILL(p, 8, MOTION(i, 8));
        FILL(p, 8, MOTION(-i, 8));
    }
    FILL(p, 16, MOTION(4, 7));
    FILL(p, 16, MOTION(-4, 7));
    for (i = 0; i < 2; i++) {
        mpv_motion_code_short_table[i] = MOTION(MPV_MOTION_NONE, 0);
    }
    p = &mpv_motion_code_short_table[2];
    *p++ = MOTION(3, 5);
    *p++ = MOTION(-3, 5);
    FILL(p, 2, MOTION(2, 4));
    FILL(p, 2, MOTION(-2, 4));
    FILL(p, 4, MOTION(1, 3));
    FILL(p, 4, MOTION(-1, 3));
    FILL(p, 16, MOTION(0, 1));
}

// invalid prefixes and 8- or 9-bit patterns occupy the start of the table.
// return the first unused slot
static short *mpv_make_pattern_table_head(short *p)
{
    FILL(p, 2, PATTERN(0, 0));
    *p++ = PATTERN(39, 9);
    *p++ = PATTERN(27, 9);
    *p++ = PATTERN(59, 9);
    *p++ = PATTERN(55, 9);
    *p++ = PATTERN(47, 9);
    *p++ = PATTERN(31, 9);
    FILL(p, 2, PATTERN(58, 8));
    FILL(p, 2, PATTERN(54, 8));
    FILL(p, 2, PATTERN(46, 8));
    FILL(p, 2, PATTERN(30, 8));
    FILL(p, 2, PATTERN(57, 8));
    FILL(p, 2, PATTERN(53, 8));
    FILL(p, 2, PATTERN(45, 8));
    FILL(p, 2, PATTERN(29, 8));
    FILL(p, 2, PATTERN(38, 8));
    FILL(p, 2, PATTERN(26, 8));
    FILL(p, 2, PATTERN(37, 8));
    FILL(p, 2, PATTERN(25, 8));
    FILL(p, 2, PATTERN(43, 8));
    FILL(p, 2, PATTERN(23, 8));
    FILL(p, 2, PATTERN(51, 8));
    FILL(p, 2, PATTERN(15, 8));
    FILL(p, 2, PATTERN(42, 8));
    FILL(p, 2, PATTERN(22, 8));
    FILL(p, 2, PATTERN(50, 8));
    FILL(p, 2, PATTERN(14, 8));
    FILL(p, 2, PATTERN(41, 8));
    FILL(p, 2, PATTERN(21, 8));
    FILL(p, 2, PATTERN(49, 8));
    FILL(p, 2, PATTERN(13, 8));
    FILL(p, 2, PATTERN(35, 8));
    FILL(p, 2, PATTERN(19, 8));
    FILL(p, 2, PATTERN(11, 8));
    FILL(p, 2, PATTERN(7, 8));
    return p;
}

// shorter patterns fill the rest of the table
static short *mpv_make_pattern_table_tail(short *p)
{
    int i;
    FILL(p, 4, PATTERN(34, 7));
    FILL(p, 4, PATTERN(18, 7));
    FILL(p, 4, PATTERN(10, 7));
    FILL(p, 4, PATTERN(6, 7));
    FILL(p, 4, PATTERN(33, 7));
    FILL(p, 4, PATTERN(17, 7));
    FILL(p, 4, PATTERN(9, 7));
    FILL(p, 4, PATTERN(5, 7));
    FILL(p, 8, PATTERN(63, 6));
    FILL(p, 8, PATTERN(3, 6));
    FILL(p, 8, PATTERN(36, 6));
    FILL(p, 8, PATTERN(24, 6));
    FILL(p, 16, PATTERN(62, 5));
    FILL(p, 16, PATTERN(2, 5));
    FILL(p, 16, PATTERN(61, 5));
    FILL(p, 16, PATTERN(1, 5));
    FILL(p, 16, PATTERN(56, 5));
    FILL(p, 16, PATTERN(52, 5));
    FILL(p, 16, PATTERN(44, 5));
    FILL(p, 16, PATTERN(28, 5));
    FILL(p, 16, PATTERN(40, 5));
    FILL(p, 16, PATTERN(20, 5));
    FILL(p, 16, PATTERN(48, 5));
    FILL(p, 16, PATTERN(12, 5));
    FILL(p, 32, PATTERN(32, 4));
    FILL(p, 32, PATTERN(16, 4));
    FILL(p, 32, PATTERN(8, 4));
    FILL(p, 32, PATTERN(4, 4));
    for (i = 0; i < 64; i++) {
        *p++ = PATTERN(60, 3);
    }
    return p;
}

static void mpv_make_dc_size_luminance_table(void)
{
    int i;
    for (i = 0; i < 32; i++) {
        mpv_dc_size_luminance_table[i] = DC_SIZE_ENTRY(1, 2);
    }
    for (i = 32; i < 64; i++) {
        mpv_dc_size_luminance_table[i] = DC_SIZE_ENTRY(2, 2);
    }
    for (i = 64; i < 80; i++) {
        mpv_dc_size_luminance_table[i] = DC_SIZE_ENTRY(0, 3);
    }
    for (i = 80; i < 96; i++) {
        mpv_dc_size_luminance_table[i] = DC_SIZE_ENTRY(3, 3);
    }
    for (i = 96; i < 112; i++) {
        mpv_dc_size_luminance_table[i] = DC_SIZE_ENTRY(4, 3);
    }
    for (i = 112; i < 120; i++) {
        mpv_dc_size_luminance_table[i] = DC_SIZE_ENTRY(5, 4);
    }
    for (i = 120; i < 124; i++) {
        mpv_dc_size_luminance_table[i] = DC_SIZE_ENTRY(6, 5);
    }
    for (i = 124; i < 126; i++) {
        mpv_dc_size_luminance_table[i] = DC_SIZE_ENTRY(7, 6);
    }
    for (i = 126; i < 128; i++) {
        mpv_dc_size_luminance_table[i] = DC_SIZE_ENTRY(8, 7);
    }
}

static void mpv_make_dc_size_chrominance_table(void)
{
    int i;
    for (i = 0; i < 32; i++) {
        mpv_dc_size_chrominance_table[i] = DC_SIZE_ENTRY(0, 2);
    }
    for (i = 32; i < 64; i++) {
        mpv_dc_size_chrominance_table[i] = DC_SIZE_ENTRY(1, 2);
    }
    for (i = 64; i < 96; i++) {
        mpv_dc_size_chrominance_table[i] = DC_SIZE_ENTRY(2, 2);
    }
    for (i = 96; i < 112; i++) {
        mpv_dc_size_chrominance_table[i] = DC_SIZE_ENTRY(3, 3);
    }
    for (i = 112; i < 120; i++) {
        mpv_dc_size_chrominance_table[i] = DC_SIZE_ENTRY(4, 4);
    }
    for (i = 120; i < 124; i++) {
        mpv_dc_size_chrominance_table[i] = DC_SIZE_ENTRY(5, 5);
    }
    for (i = 124; i < 126; i++) {
        mpv_dc_size_chrominance_table[i] = DC_SIZE_ENTRY(6, 6);
    }
    mpv_dc_size_chrominance_table[126] = DC_SIZE_ENTRY(7, 7);
    mpv_dc_size_chrominance_table[127] = DC_SIZE_ENTRY(8, 8);
}

void mpv_make_dc_size_luminance_precise_table(void)
{
    int i;
    for (i = 0x0; i < 0x100; i++) {
        mpv_dc_size_luminance_precise_table[i] = DC_SIZE_ENTRY(1, 2);
    }
    for (i = 0x100; i < 0x200; i++) {
        mpv_dc_size_luminance_precise_table[i] = DC_SIZE_ENTRY(2, 2);
    }
    for (i = 0x200; i < 0x280; i++) {
        mpv_dc_size_luminance_precise_table[i] = DC_SIZE_ENTRY(0, 3);
    }
    for (i = 0x280; i < 0x300; i++) {
        mpv_dc_size_luminance_precise_table[i] = DC_SIZE_ENTRY(3, 3);
    }
    for (i = 0x300; i < 0x380; i++) {
        mpv_dc_size_luminance_precise_table[i] = DC_SIZE_ENTRY(4, 3);
    }
    for (i = 0x380; i < 0x3c0; i++) {
        mpv_dc_size_luminance_precise_table[i] = DC_SIZE_ENTRY(5, 4);
    }
    for (i = 0x3c0; i < 0x3e0; i++) {
        mpv_dc_size_luminance_precise_table[i] = DC_SIZE_ENTRY(6, 5);
    }
    for (i = 0x3e0; i < 0x3f0; i++) {
        mpv_dc_size_luminance_precise_table[i] = DC_SIZE_ENTRY(7, 6);
    }
    for (i = 0x3f0; i < 0x3f8; i++) {
        mpv_dc_size_luminance_precise_table[i] = DC_SIZE_ENTRY(8, 7);
    }
    for (i = 0x3f8; i < 0x3fc; i++) {
        mpv_dc_size_luminance_precise_table[i] = DC_SIZE_ENTRY(9, 8);
    }
    for (i = 0x3fc; i < 0x3fe; i++) {
        mpv_dc_size_luminance_precise_table[i] = DC_SIZE_ENTRY(10, 9);
    }
    for (i = 0x3fe; i < 0x400; i++) {
        mpv_dc_size_luminance_precise_table[i] = DC_SIZE_ENTRY(11, 9);
    }
}

void mpv_make_dc_size_chrominance_precise_table(void)
{
    int i;
    for (i = 0x0; i < 0x100; i++) {
        mpv_dc_size_chrominance_precise_table[i] = DC_SIZE_ENTRY(0, 2);
    }
    for (i = 0x100; i < 0x200; i++) {
        mpv_dc_size_chrominance_precise_table[i] = DC_SIZE_ENTRY(1, 2);
    }
    for (i = 0x200; i < 0x300; i++) {
        mpv_dc_size_chrominance_precise_table[i] = DC_SIZE_ENTRY(2, 2);
    }
    for (i = 0x300; i < 0x380; i++) {
        mpv_dc_size_chrominance_precise_table[i] = DC_SIZE_ENTRY(3, 3);
    }
    for (i = 0x380; i < 0x3c0; i++) {
        mpv_dc_size_chrominance_precise_table[i] = DC_SIZE_ENTRY(4, 4);
    }
    for (i = 0x3c0; i < 0x3e0; i++) {
        mpv_dc_size_chrominance_precise_table[i] = DC_SIZE_ENTRY(5, 5);
    }
    for (i = 0x3e0; i < 0x3f0; i++) {
        mpv_dc_size_chrominance_precise_table[i] = DC_SIZE_ENTRY(6, 6);
    }
    for (i = 0x3f0; i < 0x3f8; i++) {
        mpv_dc_size_chrominance_precise_table[i] = DC_SIZE_ENTRY(7, 7);
    }
    for (i = 0x3f8; i < 0x3fc; i++) {
        mpv_dc_size_chrominance_precise_table[i] = DC_SIZE_ENTRY(8, 8);
    }
    for (i = 0x3fc; i < 0x3fe; i++) {
        mpv_dc_size_chrominance_precise_table[i] = DC_SIZE_ENTRY(9, 9);
    }
    mpv_dc_size_chrominance_precise_table[0x3fe] = DC_SIZE_ENTRY(10, 10);
    mpv_dc_size_chrominance_precise_table[0x3ff] = DC_SIZE_ENTRY(11, 10);
}

// first coefficient of a non-intra block. length includes the sign bit
#define FIRST_CODE(run, level, length) ((length) << 16 | (level) << 8 | (run))

void mpv_make_first_coefficient_table(void)
{
    int i;
    // codes of 11 bits or more use separate tables
    for (i = 0x0; i < 0x4; i++) {
        mpv_first_coefficient_codes_table[i] = FIRST_CODE(0, 0, 0);
    }
    for (i = 0x4; i < 0x8; i++) {
        mpv_first_coefficient_codes_table[i] =
            FIRST_CODE(MPV_FIRST_CODE_ESCAPE, MPV_FIRST_CODE_ESCAPE, 6);
    }
    for (i = 0x8; i < 0xa; i++) {
        mpv_first_coefficient_codes_table[i] = FIRST_CODE(2, 2, 8);
    }
    for (i = 0xa; i < 0xc; i++) {
        mpv_first_coefficient_codes_table[i] = FIRST_CODE(9, 1, 8);
    }
    for (i = 0xc; i < 0xe; i++) {
        mpv_first_coefficient_codes_table[i] = FIRST_CODE(0, 4, 8);
    }
    for (i = 0xe; i < 0x10; i++) {
        mpv_first_coefficient_codes_table[i] = FIRST_CODE(8, 1, 8);
    }
    for (i = 0x10; i < 0x14; i++) {
        mpv_first_coefficient_codes_table[i] = FIRST_CODE(7, 1, 7);
    }
    for (i = 0x14; i < 0x18; i++) {
        mpv_first_coefficient_codes_table[i] = FIRST_CODE(6, 1, 7);
    }
    for (i = 0x18; i < 0x1c; i++) {
        mpv_first_coefficient_codes_table[i] = FIRST_CODE(1, 2, 7);
    }
    for (i = 0x1c; i < 0x20; i++) {
        mpv_first_coefficient_codes_table[i] = FIRST_CODE(5, 1, 7);
    }
    mpv_first_coefficient_codes_table[0x20] = FIRST_CODE(13, 1, 9);
    mpv_first_coefficient_codes_table[0x21] = FIRST_CODE(0, 6, 9);
    mpv_first_coefficient_codes_table[0x22] = FIRST_CODE(12, 1, 9);
    mpv_first_coefficient_codes_table[0x23] = FIRST_CODE(11, 1, 9);
    mpv_first_coefficient_codes_table[0x24] = FIRST_CODE(3, 2, 9);
    mpv_first_coefficient_codes_table[0x25] = FIRST_CODE(1, 3, 9);
    mpv_first_coefficient_codes_table[0x26] = FIRST_CODE(0, 5, 9);
    mpv_first_coefficient_codes_table[0x27] = FIRST_CODE(10, 1, 9);
    for (i = 0x28; i < 0x30; i++) {
        mpv_first_coefficient_codes_table[i] = FIRST_CODE(0, 3, 6);
    }
    for (i = 0x30; i < 0x38; i++) {
        mpv_first_coefficient_codes_table[i] = FIRST_CODE(4, 1, 6);
    }
    for (i = 0x38; i < 0x40; i++) {
        mpv_first_coefficient_codes_table[i] = FIRST_CODE(3, 1, 6);
    }
    for (i = 0x40; i < 0x50; i++) {
        mpv_first_coefficient_codes_table[i] = FIRST_CODE(0, 2, 5);
    }
    for (i = 0x50; i < 0x60; i++) {
        mpv_first_coefficient_codes_table[i] = FIRST_CODE(2, 1, 5);
    }
    for (i = 0x60; i < 0x80; i++) {
        mpv_first_coefficient_codes_table[i] = FIRST_CODE(1, 1, 4);
    }
}

void mpv_tables_point_at_originals(void)
{
    mpv_intra_increment_long = mpv_intra_increment_long_table;
    mpv_intra_increment_short = mpv_intra_increment_short_table;
    mpv_predicted_increment_long = mpv_predicted_increment_long_table;
    mpv_predicted_increment_short = mpv_predicted_increment_short_table;
    mpv_bidirectional_increment_long = mpv_bidirectional_increment_long_table;
    mpv_bidirectional_increment_short = mpv_bidirectional_increment_short_table;
    mpv_predicted_type = mpv_predicted_type_table;
    mpv_bidirectional_type = mpv_bidirectional_type_table;
    mpv_motion_code_long = mpv_motion_code_long_table;
    mpv_motion_code_short = mpv_motion_code_short_table;
    mpv_coded_block_pattern = mpv_coded_block_pattern_table;
    mpv_dc_size_luminance = mpv_dc_size_luminance_table;
    mpv_dc_size_chrominance = mpv_dc_size_chrominance_table;
    mpv_dc_size_luminance_precise = mpv_dc_size_luminance_precise_table;
    mpv_dc_size_chrominance_precise = mpv_dc_size_chrominance_precise_table;
    mpv_coefficient_codes_17 = (unsigned char *)mpv_coefficient_codes_17_table;
    mpv_coefficient_codes_16 = (unsigned char *)mpv_coefficient_codes_16_table;
    mpv_coefficient_codes_15 = (unsigned char *)mpv_coefficient_codes_15_table;
    mpv_coefficient_codes_14 = (unsigned char *)mpv_coefficient_codes_14_table;
    mpv_coefficient_codes_13 = (unsigned char *)mpv_coefficient_codes_13_table;
    mpv_coefficient_codes_11 = (unsigned char *)mpv_coefficient_codes_11_table;
    mpv_first_coefficient_codes =
        (unsigned char *)mpv_first_coefficient_codes_table;
}

// pack coefficient tables backwards from p and return the lowest address
static unsigned char *mpv_tables_copy_coefficient_codes(unsigned char *p)
{
    p -= sizeof(mpv_first_coefficient_codes_table);
    mpv_first_coefficient_codes = p;
    mpv_words_copy((int *)p, mpv_first_coefficient_codes_table,
                   WORDS(mpv_first_coefficient_codes_table));
    p -= sizeof(mpv_coefficient_codes_11_table);
    mpv_coefficient_codes_11 = p;
    mpv_words_copy((int *)p, (const int *)mpv_coefficient_codes_11_table,
                   WORDS(mpv_coefficient_codes_11_table));
    p -= sizeof(mpv_coefficient_codes_13_table);
    mpv_coefficient_codes_13 = p;
    mpv_words_copy((int *)p, (const int *)mpv_coefficient_codes_13_table,
                   WORDS(mpv_coefficient_codes_13_table));
    p -= sizeof(mpv_coefficient_codes_14_table);
    mpv_coefficient_codes_14 = p;
    mpv_words_copy((int *)p, (const int *)mpv_coefficient_codes_14_table,
                   WORDS(mpv_coefficient_codes_14_table));
    p -= sizeof(mpv_coefficient_codes_15_table);
    mpv_coefficient_codes_15 = p;
    mpv_words_copy((int *)p, (const int *)mpv_coefficient_codes_15_table,
                   WORDS(mpv_coefficient_codes_15_table));
    p -= sizeof(mpv_coefficient_codes_16_table);
    mpv_coefficient_codes_16 = p;
    mpv_words_copy((int *)p, (const int *)mpv_coefficient_codes_16_table,
                   WORDS(mpv_coefficient_codes_16_table));
    p -= sizeof(mpv_coefficient_codes_17_table);
    mpv_coefficient_codes_17 = p;
    mpv_words_copy((int *)p, (const int *)mpv_coefficient_codes_17_table,
                   WORDS(mpv_coefficient_codes_17_table));
    return p;
}

// move the decoding tables to the end of the work buffer. increments, coded
// block patterns and full-precision DC sizes stay in their original tables
static void mpv_tables_copy_to_work(unsigned char *work)
{
    unsigned char *p =
        mpv_tables_copy_coefficient_codes(work + MPVVLC_WORK_SIZE);
    p -= sizeof(mpv_dc_size_luminance_table);
    mpv_dc_size_luminance = p;
    mpv_words_copy((int *)p, (const int *)mpv_dc_size_luminance_table,
                   WORDS(mpv_dc_size_luminance_table));
    p -= sizeof(mpv_dc_size_chrominance_table);
    mpv_dc_size_chrominance = p;
    mpv_words_copy((int *)p, (const int *)mpv_dc_size_chrominance_table,
                   WORDS(mpv_dc_size_chrominance_table));
    mpv_motion_code_long = (short *)(p - sizeof(mpv_motion_code_long_table));
    p = (unsigned char *)mpv_motion_code_long;
    mpv_words_copy((int *)p, (const int *)mpv_motion_code_long_table,
                   WORDS(mpv_motion_code_long_table));
    p -= sizeof(mpv_motion_code_short_table);
    mpv_motion_code_short = (short *)p;
    mpv_words_copy((int *)p, (const int *)mpv_motion_code_short_table,
                   WORDS(mpv_motion_code_short_table));
    mpv_predicted_type = (short *)(p - sizeof(mpv_predicted_type_table));
    p = (unsigned char *)mpv_predicted_type;
    mpv_words_copy((int *)p, (const int *)mpv_predicted_type_table,
                   WORDS(mpv_predicted_type_table));
    mpv_bidirectional_type =
        (short *)(p - sizeof(mpv_bidirectional_type_table));
    mpv_words_copy((int *)mpv_bidirectional_type,
                   (const int *)mpv_bidirectional_type_table,
                   WORDS(mpv_bidirectional_type_table));
}

void mpv_tables_init(unsigned char *work, unsigned char *shared)
{
    mpv_make_intra_increment_tables();
    mpv_make_predicted_increment_tables();
    mpv_make_bidirectional_increment_tables();
    mpv_make_predicted_type_table();
    mpv_make_bidirectional_type_table();
    mpv_make_motion_code_tables();
    mpv_make_pattern_table_tail(
        mpv_make_pattern_table_head(mpv_coded_block_pattern_table));
    mpv_make_dc_size_luminance_table();
    mpv_make_dc_size_chrominance_table();
    mpv_make_dc_size_luminance_precise_table();
    mpv_make_dc_size_chrominance_precise_table();
    mpv_make_first_coefficient_table();
    mpv_tables_point_at_originals();
    if (work != NULL) {
        mpv_tables_copy_to_work(work);
    }
}
