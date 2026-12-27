// MPEG-1 macroblock decoding and motion compensation
#ifndef SOFDEC_MPV_MACROBLOCK_H
#define SOFDEC_MPV_MACROBLOCK_H
#include <sj.h>

#ifdef __cplusplus
extern "C" {
#endif

struct MpvBlockState;
struct MpvHandle;
struct MpvIdctWork;
struct MpvPrediction;
struct MpvSharedWork;

// each 4:2:0 macroblock has four Y blocks in raster order and one each of Cb
// and Cr. stream order puts Y first. output order puts Cb and Cr first
#define MPV_BLOCKS 6
// mpv_idct_permute maps row-major indices to IDCT order
#define MPV_COEFFICIENTS 64
#define MPV_BLOCK_SIDE 8
#define MPV_BLOCK_SAMPLES (MPV_BLOCK_SIDE * MPV_BLOCK_SIDE)

#define MPVVLC_MB_INTRA 0x01
#define MPVVLC_MB_PATTERN 0x02
#define MPVVLC_MB_BACKWARD 0x04
#define MPVVLC_MB_FORWARD 0x08
#define MPVVLC_MB_QUANT 0x10
// the address increment includes the macroblock type. skip the separate type
// lookup for this P or B macroblock
#define MPVVLC_MB_TYPED 0x20

// consume one block through its end code. zero an intra block before decoding.
// malformed runs can write beyond the 64 coefficients
//
// return the last coefficient index in IDCT order, negated for multiple
// coefficients. a DC-only block returns zero
typedef int (*MpvBlockDecodeFunc)(struct MpvHandle *mpv,
                                  struct MpvBlockState *state);
typedef void (*MpvIdctFunc)(struct MpvIdctWork *work);
typedef void (*MpvMacroblockFunc)(struct MpvHandle *mpv);
// on success sj points to the next start code. faults and stop requests can end
// a slice early
typedef void (*MpvSliceFunc)(struct MpvHandle *mpv, SJ_OBJ *sj);
typedef void (*MpvPredictor)(struct MpvPrediction *prediction);

typedef struct MpvBlockState {
    // only escapes, codes longer than nine bits and the first code in a
    // non-intra block update these four fields
    int run;
    int level;
    int sign; // 1 for a negative level
    int length; // in bits
    int first; // first coefficient index
    int last; // last index, then signed decoder result
    int unk_18;
    float *coefficients; // IDCT order
    unsigned char *matrix; // quantizer matrix in IDCT order
    int quantizer;
    // the decoder updates the DC predictor for this component
    int *dc_predictor;
    unsigned char *dc_table; // matching DC size table
    int non_intra; // unused
} MpvBlockState;

typedef struct MpvIdctWork {
    // decoder results in stream order, truncated to a byte. zero means DC only
    unsigned char coded[MPV_BLOCKS];
    unsigned char unk_6[18];
    int counts[2]; // MPV_GetDctCnt always reports zero
    int unk_20[2];
    // one bit per block in stream order, starting at bit 31
    int pattern;
    float *coefficients; // six consecutive blocks
    short **blocks; // sample destinations in stream order
    int unk_34[5];
    float *scratch; // MPV_COEFFICIENTS floats
    int unk_4c[2];
} MpvIdctWork;

typedef struct MpvPrediction {
    int unk_0[6];
    unsigned char *to; // MPV_BLOCK_SIDE bytes per row
    int unk_1c;
    int pitch; // reference stride in bytes
    // top left sample after applying the integer part of the motion vector
    unsigned char *from;
    // next reference row for vertical interpolation. diagonal half-pel mode
    // also shifts right one sample for a horizontal half-pel offset
    unsigned char *from_below;
} MpvPrediction;

// inputs in output order
typedef struct MpvReconstruction {
    unsigned char *clamp; // valid for -384 through 639
    short *residual;
    unsigned char *prediction; // forward when using both references
    unsigned char *backward_prediction; // second reference only
} MpvReconstruction;

typedef struct MpvBlockOutput {
    unsigned char *to; // top left sample
    int pitch; // in bytes
} MpvBlockOutput;

typedef struct MpvMacroblockOutput {
    int subtract_at; // unused, set to 4 or -1 by MPV_COND_LUMA_OFFSET
    MpvBlockOutput block[MPV_BLOCKS]; // output order
} MpvMacroblockOutput;

// motion parameters for one direction from the picture header
typedef struct MpvMotionCode {
    int full_pel; // 1 for whole pixels, 0 for half pixels
    int r_size; // motion residual width in bits, f_code - 1
    // shift left then back to wrap the vector to [-16 * f, 16 * f - 1]
    int shift;
    int f; // motion code scale, 1 << r_size
} MpvMotionCode;

typedef struct MpvMotion {
    MpvMotionCode code;
    // predictor in coded units, x then y
    int predicted[2];
    int vector[2]; // current vector in half pixels, x then y
    int unk_20;
} MpvMotion;

extern MpvPredictor mpv_predictors[8];
// diagonal selects MPV_COND_DIAGONAL_HALF_PEL mode. half_x and half_y mark
// horizontal and vertical half-pixel offsets
#define MPV_PREDICTOR_INDEX(diagonal, half_x, half_y)                          \
    (((diagonal) * 2 + (half_y)) * 2 + (half_x))
// decoder order is intra, intra with full DC precision, then non-intra
extern const MpvBlockDecodeFunc *mpv_block_decoders_in_use;

void mpv_idct_init(void);
void mpv_idct_work_clear(MpvIdctWork *work);
// convert 64 row-major coefficient indices to IDCT order
void mpv_idct_permute(const signed char *from, signed char *to);
// copy scale factors in IDCT order after mpv_idct_init
void mpv_idct_scale_set(float *to);
// the coded variant transforms only blocks selected by work->pattern
void mpv_idct_macroblock_all(MpvIdctWork *work);
void mpv_idct_macroblock_coded(MpvIdctWork *work);

// forward copy in 4-byte units
void mpv_words_copy(int *to, const int *from, unsigned int count);

// shared tables must outlive every decoder handle

// call after mpv_tables_init to install the scan order and default matrix
void mpv_shared_init_tables(struct MpvSharedWork *shared);
// initialize IDCT scale factors
void mpv_shared_init_transform(struct MpvSharedWork *shared);
void mpv_predictors_init(void);
// unused copy of the predictor table
void mpv_predictors_copy_init(void);
void mpv_use_block_decoders(void);

// clear the first four prediction words and reset the unused block outputs
void mpv_reset_blocks(struct MpvHandle *mpv);

// per-picture setup in MPV_DecodeFrm call order

// lay out Y, Cb and Cr in whole macroblocks with 32-byte row alignment
void mpv_set_current_frame(struct MpvHandle *mpv);
// use the second reference frame's strides
void mpv_set_block_pitches(struct MpvHandle *mpv);
void mpv_set_subtract_at(struct MpvHandle *mpv);
void mpv_set_macroblock_decoders(struct MpvHandle *mpv);
// dc_precise selects full-precision DC tables. code tag 8 leaves the block
// decoders unchanged, possibly null on a fresh handle
void mpv_set_block_decoders(struct MpvHandle *mpv);

void mpv_decode_intra_slice(struct MpvHandle *mpv, SJ_OBJ *sj);
void mpv_decode_predicted_slice(struct MpvHandle *mpv, SJ_OBJ *sj);
void mpv_decode_bidirectional_slice(struct MpvHandle *mpv, SJ_OBJ *sj);
// reset the current vector and its predictor
void mpv_reset_motion_predictors(MpvMotion *motion);
// start each component at mid-gray
void mpv_reset_dc_predictors(struct MpvHandle *mpv);

// decode coefficients and transform them into residuals. both decoders return
// zero

int mpv_decode_intra_macroblock(struct MpvHandle *mpv);
// decode only the blocks selected by the coded block pattern
int mpv_decode_predicted_macroblock(struct MpvHandle *mpv);

// reconstruction clamps samples through a lookup table. samples outside [-384,
// 639] read beyond the table
//
// with one reference and no residual, x87 copies can add 8 to sample seven of a
// row, including skipped blocks. sample seven must be 240 through 247 and
// sample eight 127 or 255. the row must encode a signaling NaN

// residual only
void mpv_reconstruct_intra(struct MpvHandle *mpv);
// predict from either reference or their average, then add residuals to the
// blocks selected by the coded block pattern
void mpv_reconstruct_forward(struct MpvHandle *mpv);
void mpv_reconstruct_backward(struct MpvHandle *mpv);
void mpv_reconstruct_bidirectional(struct MpvHandle *mpv);

// copy the increment - 1 skipped macroblocks from reference 0 to reference 1
void mpv_skip_by_copy(struct MpvHandle *mpv, int increment);
// reuse the last prediction mode with current vectors and no residual
void mpv_skip_by_last_prediction(struct MpvHandle *mpv, int increment);

// half-pixel prediction rounds ties up

void mpv_predict_full_pel(MpvPrediction *prediction);
void mpv_predict_half_x(MpvPrediction *prediction);
void mpv_predict_half_y(MpvPrediction *prediction);
void mpv_predict_half_xy(MpvPrediction *prediction);

#ifdef __cplusplus
}
#endif

#endif
