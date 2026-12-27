// ADXENC reads 16-bit samples from one stream joint per channel, mono or
// stereo. a separate joint receives the ADX header, encoded blocks and end
// block. see <sj.h>
#ifndef ADX_ADXENC_H
#define ADX_ADXENC_H

#include <sj.h>
#include "adx/adxpd.h"

// an encoder's states
#define ADXENC_STAT_STOP 0
#define ADXENC_STAT_HEADER 1 // to write the header
#define ADXENC_STAT_EXEC 2 // coding blocks
#define ADXENC_STAT_END 3 // the end block is written

#define ADXENC_OBJ_MAX 8
#define ADXENC_PREDICTOR_MAX 16
#define ADXENC_CHANNEL_MAX 16

#define ADXENC_MAX_NCH 2 // the most channels an encoder takes

// header_size once ADXENC_SetFormat has run
#define ADXENC_FORMAT_HEADER_SIZE 0x11c

// reconstruct samples with the same predictor as the decoder
typedef struct AdxencPredictor {
    char used;
    short unk_02;
    // the coefficients of hist1 and hist2, in 4,096ths
    short coef0;
    short coef1;
    short hist1; // the latest sample
    short hist2; // the one before it
} AdxencPredictor;

// a channel's analysis of a block. a residual is the prediction's error
typedef struct AdxencChannel {
    char used;
    short unk_02;
    short coef0;
    short coef1;
    short hist1;
    short hist2;
    int unk_0c;
    int unk_10;
    int block_samples;
    short residual[ADXPD_BLOCK_SAMPLES];
    // the block's codes. nothing reads them
    signed char nibbles[ADXPD_BLOCK_SAMPLES];
    int peak; // the largest residual's magnitude
    short scale; // the residual a code of 1 stands for
    double factor; // scales the residuals so that peak is SHRT_MAX
    AdxencPredictor *predictor;
} AdxencChannel;

// sample counts and positions are per channel. header_size through
// loop_end_byte describe the stream header
typedef struct Adxenc {
    char used;
    char stat; // an ADXENC_STAT_ state
    char num_sj; // the joints at sji
    char term; // nonzero once the input ends, or every sample is encoded
    SJ_OBJ *sji[ADXENC_MAX_NCH];
    SJ_OBJ *sjo;
    int unk_10[6];
    int unk_28; // set to 0. nothing reads it
    int written; // the bytes written to sjo
    int position; // the samples coded, in whole blocks
    int unk_34; // set to ADX_ENDLESS. nothing reads it
    int unk_38; // set to 0. nothing reads it
    int total; // the samples to encode
    int unk_40; // set to ADX_ENDLESS. nothing reads it
    int block_samples;
    int header_size; // the count after the header's mark
    int encoding;
    int block_size;
    int bits;
    int channels;
    int rate;
    int samples;
    int cutoff;
    int insert_samples;
    int loops;
    int loop_start;
    int loop_start_byte;
    int loop_end;
    int loop_end_byte;
    AdxencChannel *ch[ADXENC_MAX_NCH];
    // each channel's latest sample as a decoder has it, and the one before
    short hist1[ADXENC_MAX_NCH];
    short hist2[ADXENC_MAX_NCH];
    short pcm[ADXENC_MAX_NCH][ADXPD_BLOCK_SAMPLES]; // the block being coded
    // the block's residuals. nothing reads them, or the two arrays below, once
    // the block is coded
    short residual[ADXENC_MAX_NCH][ADXPD_BLOCK_SAMPLES];
    // each residual times factor
    short scaled[ADXENC_MAX_NCH][ADXPD_BLOCK_SAMPLES];
    // the residual a decoder gets from each code, times factor
    short decoded[ADXENC_MAX_NCH][ADXPD_BLOCK_SAMPLES];
    short scale[ADXENC_MAX_NCH];
    double factor[ADXENC_MAX_NCH]; // nothing reads it
    unsigned char data[ADXENC_MAX_NCH][ADXPD_BLOCK_SAMPLES / 2]; // codes
    // the header's starting samples. both are each channel's first sample
    short start_hist1[ADXENC_MAX_NCH];
    short start_hist2[ADXENC_MAX_NCH];
    unsigned short key;
    unsigned short key_mul;
    unsigned short key_add;
    char ainf;
    char ainf_id[16];
    short volume;
    short pan[ADXENC_MAX_NCH];
    char cinf;
    void *cinf_data;
    int cinf_size;
} Adxenc;

#ifdef __cplusplus
extern "C" {
#endif

// ADXENC_Init and ADXENC_Finish calls nest. the first Init and final Finish
// release encoders but leave channels allocated. destroy each encoder first. if
// channels run out, ADXENC_Create returns an encoder that writes through null
// at stream startup
void ADXENC_Init(void);
void ADXENC_Finish(void);
// return a stopped encoder that reads nch channels, at most ADXENC_MAX_NCH,
// from the joints at sji, and writes to sjo. it returns null when every
// encoder is in use.
//
// each joint must give a block in one chunk: ADXPD_BLOCK_SAMPLES samples of an
// input, and ADXPD_BLOCK_BYTES of sjo's room. a block that a ring's end splits
// may lose samples or codes
Adxenc *ADXENC_Create(int nch, SJ_OBJ **sji, SJ_OBJ *sjo);
// free the encoder and its channels. a null enc is ignored
void ADXENC_Destroy(Adxenc *enc);
// before encoding, set the channel count, sample rate and total samples per
// channel. nch cannot exceed the count passed to ADXENC_Create. simultaneous
// encoders share one predictor and require the same sfreq
void ADXENC_SetFormat(Adxenc *enc, int nch, int sfreq, int total);
// start the encoder. it writes the header once every input holds a sample and
// the output has room for the whole header in one chunk
void ADXENC_Start(Adxenc *enc);
// end the stream early. the encoder codes no more blocks, and leaves the rest
// of its input unread. it still writes the end block, after the header where
// that is yet to come. ADXENC_Start undoes an earlier call
void ADXENC_TermSupply(Adxenc *enc);
// run one pass of each encoder in use
void ADXENC_ExecServer(void);

#ifdef __cplusplus
}
#endif

#endif
