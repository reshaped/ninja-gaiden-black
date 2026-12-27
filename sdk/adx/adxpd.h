// ADXPD decodes mono or stereo 4-bit ADPCM into 16-bit samples. the predictor
// carries the last two samples of each channel across calls
#ifndef ADX_ADXPD_H
#define ADX_ADXPD_H

#define ADXPD_OBJ_MAX 16

// a block of one channel: a big-endian word, then samples of 4 bits each,
// high nibble first. the word is the block's scale less 1, scrambled by the
// stream's key where it has one. a word with its top bit set ends the
// stream
#define ADXPD_BLOCK_BYTES 18
#define ADXPD_BLOCK_SAMPLES 32

// an expander's states
#define ADXPD_STAT_STOP 0
#define ADXPD_STAT_START 1
#define ADXPD_STAT_EXEC 2
#define ADXPD_STAT_END 3 // done with its run

// default cutoff and sample rate for the expander's filter coefficients
#define ADXPD_DEF_COF 500 // the cutoff, in hertz
#define ADXPD_DEF_SFREQ 44100

#define ADXPD_KEY_BITS 0x7fff // the bits a key keeps as it moves on

// one of ADXPD's expanders
typedef struct ADXPD_OBJ {
    int used;
    int id; // its index among the expanders
    int mode; // nothing reads it
    int stat; // an ADXPD_STAT_ state
    int ndecblk; // the blocks the last run expanded
    int nch;
    void *ibuf; // the run's blocks
    int nblk;
    short *obufl; // the samples of channel 0
    short *obufr; // the samples of channel 1
    short dly[2][2]; // each channel's latest sample, and the one before it
    // the coefficients of those two samples, in 4,096ths
    short k0;
    short k1;
    // the key, which each block moves on to key * key_mul + key_add
    unsigned short key;
    unsigned short key_mul;
    unsigned short key_add;
} ADXPD_OBJ;

#ifdef __cplusplus
extern "C" {
#endif

// free every expander
void ADXPD_Init(void);
// return a stopped expander, its coefficients made for ADXPD_DEF_COF at
// ADXPD_DEF_SFREQ. it returns null when none is free
ADXPD_OBJ *ADXPD_Create(void);
// free the expander. a null xpd is ignored
void ADXPD_Destroy(ADXPD_OBJ *xpd);
// make the coefficients for a cutoff of cof hertz at sfreq samples a second
void ADXPD_SetCoef(ADXPD_OBJ *xpd, int sfreq, int cof);
// set or get the two samples each channel is predicted from: dly0[ch] is
// channel ch's latest, and dly1[ch] the one before it
void ADXPD_SetDly(ADXPD_OBJ *xpd, short *dly0, short *dly1);
void ADXPD_GetDly(ADXPD_OBJ *xpd, short *dly0, short *dly1);
// set or get the key, multiplier and addend, all 0 for a stream without keys
void ADXPD_SetExtPrm(ADXPD_OBJ *xpd, short key, short mul, short add);
void ADXPD_GetExtPrm(ADXPD_OBJ *xpd, short *key, short *mul, short *add);
// give a stopped expander its next run, the nblk blocks at ibuf, and return
// 1. in another state the call does nothing, and returns 0. a mono run leaves
// obufr alone. a stereo run's blocks alternate, left first. its nblk counts
// both channels', so it must be even
int ADXPD_EntryMono(ADXPD_OBJ *xpd, void *ibuf, int nblk, short *obufl,
                    short *obufr);
int ADXPD_EntrySte(ADXPD_OBJ *xpd, void *ibuf, int nblk, short *obufl,
                   short *obufr);
// start a stopped expander on its run. ADXPD_ExecHndl then expands it
void ADXPD_Start(ADXPD_OBJ *xpd);
// stop the expander in any state, and clear its samples
void ADXPD_Stop(ADXPD_OBJ *xpd);
// stop a finished expander, so it can run again. it keeps its samples
void ADXPD_Reset(ADXPD_OBJ *xpd);
int ADXPD_GetStat(ADXPD_OBJ *xpd);
// return the blocks the last run expanded, or 0 before it ends
int ADXPD_GetNumBlk(ADXPD_OBJ *xpd);
// expand a started expander's whole run, and leave it at ADXPD_STAT_END
void ADXPD_ExecHndl(ADXPD_OBJ *xpd);

// the kernels. each expands the nblk blocks at ibuf, moves *key on by mul and
// add at each block, and returns the blocks it expanded. a whole run leaves
// each channel's last two samples in its dly. a block whose word ends the
// stream stops the run early, and dly stays as it was. adxpd_decode_stereo
// needs an even nblk, as ADXPD_EntrySte does. for odd nblk the stereo decoder
// counts the last block without expanding it
int adxpd_decode_mono(unsigned char *ibuf, int nblk, short *obuf, short *dly,
                      short k0, short k1, unsigned short *key,
                      unsigned short mul, unsigned short add);
int adxpd_decode_stereo(unsigned char *ibuf, int nblk, short *obufl,
                        short *dlyl, short *obufr, short *dlyr, short k0,
                        short k1, unsigned short *key, unsigned short mul,
                        unsigned short add);

#ifdef __cplusplus
}
#endif

#endif
