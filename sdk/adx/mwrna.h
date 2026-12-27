// MWRNA plays samples from one stream joint per channel through an MWSND port
// or a silent RNADMY port. see <sj.h>, adx/mwsnd.h and adx/rnadmy.h
#ifndef ADX_MWRNA_H
#define ADX_MWRNA_H

#include <sj.h>

#include "adx/mwerr.h"

#define MWRNA_OBJ_MAX 16 // the renderers
#define MWRNA_MAX_NCH 4 // the channels of a renderer

// a renderer's switches, the bits of its stat
#define MWRNA_SW_TRANS 0x1 // the joints' samples go to the port
#define MWRNA_SW_PLAY 0x2 // the port plays
// automatic playback starts when enough data is buffered and stops when it runs
// out. nothing sets MWRNA_SW_AUTO
#define MWRNA_SW_AUTO 0x4

// a channel's pan
#define MWRNA_PAN_LEFT (-15)
#define MWRNA_PAN_CENTER 0
#define MWRNA_PAN_RIGHT 15

// the settings of a port's set_ex_prm and get_ex_prm. each is two ints
#define MW_SB_EX_PRM_FX 0 // an effect channel, and its level
#define MW_SB_EX_PRM_FILTER 3 // a filter's cutoff, and its resonance
// set_ex_prm takes a stream header's address. get_ex_prm gives a number above 0
// if the port found settings in that header
#define MW_SB_EX_PRM_STM_HD 4
#define MW_SB_EX_PRM_SFREQ 5 // the rate, at once and for later plays
// a mono port's side and depth, each -127 to 127. left and front are -127
#define MW_SB_EX_PRM_POSITION 6

struct MwRnaSndFunctions;
struct MwSndPort;

// common header for all sound ports
typedef struct MwRnaSnd {
    const struct MwRnaSndFunctions *vtbl;
} MwRnaSnd;

// a port's calls. a position or a count is in samples of one channel. arg is 0,
// and nothing reads it
typedef struct MwRnaSndFunctions {
    void *QueryInterface; // COM's three slots, which nothing calls
    void *AddRef;
    void *Release;
    void (*close_port)(MwRnaSnd *snd);
    void (*play)(MwRnaSnd *snd);
    void (*stop)(MwRnaSnd *snd);
    int (*get_buf_size)(MwRnaSnd *snd);
    // set the channels that trns will write
    void (*set_num_chan)(MwRnaSnd *snd, int nch);
    int (*get_play_pos)(MwRnaSnd *snd, int arg);
    // the new sample rate takes effect on the next play
    void (*set_sfreq)(MwRnaSnd *snd, int sfreq);
    int (*get_sfreq)(MwRnaSnd *snd);
    void (*set_bit_per_smpl)(MwRnaSnd *snd, int bps);
    int (*get_bit_per_smpl)(MwRnaSnd *snd);
    void (*set_vol)(MwRnaSnd *snd, int vol); // in tenths of a decibel
    int (*get_vol)(MwRnaSnd *snd);
    void (*set_pan)(MwRnaSnd *snd, int ch, int pan);
    int (*get_pan)(MwRnaSnd *snd, int ch);
    void (*set_balance)(MwRnaSnd *snd, int balance);
    int (*get_balance)(MwRnaSnd *snd);
    // set or get an MW_SB_EX_PRM_
    void (*set_ex_prm)(MwRnaSnd *snd, int kind, int arg0, int arg1);
    void (*get_ex_prm)(MwRnaSnd *snd, int kind, int *res0, int *res1);
    // write nsmpl samples to channel ch at pos
    void (*trns)(MwRnaSnd *snd, int ch, int pos, void *smpl, int nsmpl);
    // have the next play start from the buffer's start
    void (*rewind)(MwRnaSnd *snd, int arg);
    // return 1 once the port has taken what trns wrote to channel ch
    int (*get_trns_stat)(MwRnaSnd *snd, int ch);
    void *unk_60; // nothing calls it
    void *unk_64; // nothing calls it
} MwRnaSndFunctions;

// callbacks for port initialization, shutdown and opening individual ports
typedef struct MwRnaSndInterface {
    void *QueryInterface; // COM's three slots, which nothing calls
    void *AddRef;
    void *Release;
    void (*init)(void *obj);
    void (*finish)(void);
    // open a port of nch channels, or return null
    MwRnaSnd *(*open_port)(int nch);
} MwRnaSndInterface;

// time in microseconds, wrapping at 32 bits
typedef unsigned int (*MwRnaClockFunc)(void);

// positions and counts use samples per channel. a write counts only after the
// port accepts the samples
typedef struct MWRNA_OBJ {
    char used;
    unsigned char stat; // MWRNA_SW_ bits
    unsigned char maxnch;
    unsigned char nch;
    // set if playback overtakes buffered data during a transfer. unused
    char ovrflw;
    char copying; // write pending
    // stop transfers when channel zero runs out of data. never set here
    char flush;
    char pause; // suppress automatic playback
    int bps;
    int sfreq; // sample rate before pitch adjustment
    int unk_10[8]; // never set
    SJ_OBJ *sj[MWRNA_MAX_NCH];
    int bufsize;
    int wrpos; // next write position
    int rdpos; // playback position
    int ndata; // buffered samples awaiting playback
    // adxxb.c reads the mwsnd member, valid only for an MWSND port
    union {
        MwRnaSnd *snd;
        struct MwSndPort *mwsnd;
    };
    int trnsnsmpl; // samples in the pending write
    int stopsmpl; // automatic playback threshold in samples
    int startsmpl; // unused
    // samples played since transfers began. unused
    int nplay;
    int ntotal; // samples written since transfers began
    int flshpos; // next silence write
    int nflsh; // silence written after the data
    int flshnsmpl; // silent samples in the pending write
    int trnsing; // waiting for the port to accept the last write
    int outvol; // last volume setting, unused
    int outpan[MWRNA_MAX_NCH]; // last pan settings, unused
    int unk_8c; // set to 0, and never read
    int fxch; // effect channel from the stream header, unused
    int fxlev; // effect level, unused
    int semi; // pitch adjustment in semitones and cents
    int fine;
    int coff; // filter cutoff from the stream header, unused
    int q; // filter resonance, unused
    int unk_a8; // set to 0, and never read
    int unk_ac; // set to 0, and never read
    int hold; // skip this renderer during server updates
    // _req fields store requests. _cur fields track the values applied to the
    // port
    int play_req;
    int play_cur;
    // set on a stop request. if playback resumes before the server handles the
    // stop, the server stops and restarts the port in the same pass
    int restart;
    int vol_req;
    int vol_cur;
    int sfreq_req;
    int sfreq_cur;
} MWRNA_OBJ;

#ifdef __cplusplus
extern "C" {
#endif

// optional playback clock for RNADMY ports
extern MwRnaClockFunc mwg_rna_clock;

// select the port before mwRnaInit. pass an IDirectSound object for MWSND or
// null for RNADMY. a custom port receives obj through its init callback. calls
// after initialization have no effect
void mwRnaSetupSnd(MwRnaSndInterface *sndif, void *obj);
// initialization calls nest. register the error handler after the first
// mwRnaInit, which clears it. the final mwRnaFinish destroys all renderers and
// can hang if playback is still enabled
void mwRnaInit(void);
void mwRnaFinish(void);
// both hooks are empty in this build
void mwrna_init_hook(void);
void mwrna_finish_hook(void);

// create a renderer that plays sj[i] on channel i. maxnch must fit
// MWRNA_MAX_NCH and cannot exceed two for MWSND. the caller owns the joints.
// playback defaults to 16 bits at 44100 Hz. invalid channel counts, null joints
// and unavailable renderers or ports report an error and return null
MWRNA_OBJ *mwRnaCreate(SJ_OBJ **sj, int maxnch);

// a null rna reports an error except in mwRnaDiscardData, which ignores it, and
// mwRnaStop, which requires a valid renderer

// disable playback with mwRnaSetPlaySw before destroying the renderer or this
// call may never return
void mwRnaDestroy(MWRNA_OBJ *rna);
// rewind the port for the next playback. this requires a valid renderer and
// current playback continues until mwRnaSetPlaySw stops it
void mwRnaStop(MWRNA_OBJ *rna);
// enabling transfers discards buffered data and resets the sample clock. writes
// resume at the start of the buffer, so call mwRnaStop before playing again.
// pass zero to disable transfers
void mwRnaSetTransSw(MWRNA_OBJ *rna, int sw);
// the next server pass starts playback for 1 or stops it for 0
void mwRnaSetPlaySw(MWRNA_OBJ *rna, int sw);
// write samples from each renderer to its port and apply pending playback,
// volume and rate changes
void mwRnaExecServer(void);
// report samples played since transfers began and the sample rate before pitch
// adjustment
void mwRnaGetTime(MWRNA_OBJ *rna, int *ncount, int *tscale);
// samples awaiting playback, or -1 for a null renderer
int mwRnaGetNumData(MWRNA_OBJ *rna);
// stub that always returns zero
int mwRnaDiscardData(MWRNA_OBJ *rna, int nsmpl);
// requesting more than maxnch channels reports an error and leaves the channel
// count unchanged
void mwRnaSetNumChan(MWRNA_OBJ *rna, int nch);
// MWSND requires 16 bits per sample. a depth of 4 causes division by zero when
// reading playback position. a depth of 8 counts each sample twice
void mwRnaSetBitPerSmpl(MWRNA_OBJ *rna, int bps);
void mwRnaSetSfreq(MWRNA_OBJ *rna, int sfreq);
// volume in tenths of a decibel, clamped to [-999, 0]
void mwRnaSetOutVol(MWRNA_OBJ *rna, int vol);
// clamp pan to MWRNA_PAN_LEFT through MWRNA_PAN_RIGHT. ignore inactive channels
void mwRnaSetOutPan(MWRNA_OBJ *rna, int ch, int pan);
// adjust pitch by semi semitones and fine cents
void mwRnaSetPitch(MWRNA_OBJ *rna, int semi, int fine);
// a null renderer sets both outputs to -1
void mwRnaGetPitch(MWRNA_OBJ *rna, int *semi, int *fine);
// compute the sample rate using the stored pitch. the semi and fine arguments
// are ignored. a null renderer returns zero. overflow reports an error and
// returns INT_MAX
int mwRnaCalcSfreq(MWRNA_OBJ *rna, int semi, int fine);
// pass the stream header to the port. a positive *res indicates settings were
// found. neither built-in port finds any. a null renderer leaves *res unchanged
void mwRnaSetStmHdInfo(MWRNA_OBJ *rna, void *hdinfo, int *res);
// alias for mwRnaErrEntryFunc
void mwRnaEntryErrFunc(MW_ERRFN func, void *obj);

#ifdef __cplusplus
}
#endif

#endif
