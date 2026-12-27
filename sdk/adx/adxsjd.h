// ADXSJD reads an ADX stream from one input joint and writes 16-bit samples to
// a separate ring buffer joint for each channel. see <sj.h>
#ifndef ADX_ADXSJD_H
#define ADX_ADXSJD_H

#include <cri_adxt.h>
#include <sj.h>

struct ADXB_OBJ;

#define ADXSJD_OBJ_MAX 16

// a decoder's states
#define ADXSJD_STAT_STOP 0
// reading the header. a decoder stays here, unreported, on an unknown format
#define ADXSJD_STAT_DECINFO 1
#define ADXSJD_STAT_DECODE 2
// end of stream. a partial ADX footer shorter than 16 bytes remains unavailable
// until sji resets
#define ADXSJD_STAT_DECEND 3
// an odd number of zero bytes came before the header, or the data is AHX, which
// has no decoder here
#define ADXSJD_STAT_ERROR 4

#define ADXSJD_SPSD_LEN 64 // the bytes a decoder keeps of an SPSD header
#define ADXSJD_SAMPLE_BYTES 2 // the bytes of a sample put out
#define ADXSJD_NO_TRAP (-1) // trapnsmpl for no trap

typedef void (*AdxsjdTrapFunc)(void *obj);
// called with channel ch's dtlen decoded bytes, before they are put out
typedef void (*AdxsjdFilterFunc)(void *obj, int ch, unsigned char *data,
                                 int dtlen);

// each run is limited by the available input and free output space
typedef struct ADXSJD_OBJ {
    char used;
    signed char stat; // an ADXSJD_STAT_ state
    signed char maxnch;
    char endonempty; // 1 for AU data, which ends once sji is empty
    struct ADXB_OBJ *adxb;
    SJ_OBJ *sji;
    SJ_OBJ *sjo[ADXT_MAX_NCH];
    SJCK ick; // the run's input
    SJCK ock[ADXT_MAX_NCH]; // the room the run has in each output
    int decnsmpl; // the samples of each channel put out since the start
    int decdtlen; // the bytes of input decoded since the start
    int decpos; // the sample of the stream that the next run starts at
    int maxdecsmpl; // the most samples of each channel a run decodes
    // once trapcnt reaches a nonnegative trapnsmpl, call trapfunc before each
    // run if set. ADX stops at the trap until trapcnt or trapnsmpl changes.
    // other formats keep decoding
    int trapnsmpl;
    int trapcnt; // each run adds the samples it puts out
    int trapdtlen; // each run adds the bytes of input it decodes
    AdxsjdTrapFunc trapfunc;
    void *trapobj;
    AdxsjdFilterFunc fltfunc; // always null
    void *fltobj;
    unsigned char spsd[ADXSJD_SPSD_LEN]; // the start of an SPSD header
    int hdrlen; // the header's bytes, or 0 until it is read
    int lnksw; // nonzero to drop the zeros that follow a footer too
    int slnt; // silence still to add to each output, in samples. always 0
    int dscd; // samples still to drop from each output. always 0
} ADXSJD_OBJ;

#ifdef __cplusplus
extern "C" {
#endif

// set ADXSJD up, and shut it down. pairs nest. the first ADXSJD_Init and the
// last ADXSJD_Finish free every decoder
void ADXSJD_Init(void);
void ADXSJD_Finish(void);
// make a stopped decoder that reads sji and writes channel ch to the ring joint
// sjo[ch]. maxnch is the joints at sjo, at most ADXT_MAX_NCH. it returns null
// when no decoder is free.
//
// the rings must have the same bsize and xsize, as SJRBF_Create takes them.
// sjo[1]'s buffer must start bsize + xsize bytes after sjo[0]'s. xsize must
// hold a block's samples, since a run may write that far past a ring's end.
//
// nothing holds a stream to maxnch channels. once the decoder is at
// ADXSJD_STAT_DECODE, stop it if ADXSJD_GetNumChan is more than maxnch. its
// next step would use a joint it wasn't given
ADXSJD_OBJ *ADXSJD_Create(SJ_OBJ *sji, int maxnch, SJ_OBJ **sjo);
// free the decoder. a null sjd is ignored
void ADXSJD_Destroy(ADXSJD_OBJ *sjd);
// make sji the joint the decoder reads
void ADXSJD_SetInSj(ADXSJD_OBJ *sjd, SJ_OBJ *sji);
// set maxdecsmpl
void ADXSJD_SetMaxDecSmpl(ADXSJD_OBJ *sjd, int nsmpl);
// tell the decoder that no more data comes. every format here ignores it
void ADXSJD_TermSupply(ADXSJD_OBJ *sjd);
// start at the new stream header. startup clears counts, removes the trap and
// resets maxdecsmpl to unlimited. set both limits after starting. trapfunc and
// lnksw persist
void ADXSJD_Start(ADXSJD_OBJ *sjd);
void ADXSJD_Stop(ADXSJD_OBJ *sjd);
// return the decoder's ADXSJD_STAT_ state
int ADXSJD_GetStat(ADXSJD_OBJ *sjd);
// step every decoder, or one. a step reads the header, or decodes a run
void ADXSJD_ExecServer(void);
void ADXSJD_ExecHndl(ADXSJD_OBJ *sjd);

// each returns or sets the field it names
int ADXSJD_GetDecDtLen(ADXSJD_OBJ *sjd);
int ADXSJD_GetDecNumSmpl(ADXSJD_OBJ *sjd);
void ADXSJD_SetDecPos(ADXSJD_OBJ *sjd, int pos);
void ADXSJD_SetLnkSw(ADXSJD_OBJ *sjd, int sw);
void ADXSJD_EntryTrapFunc(ADXSJD_OBJ *sjd, AdxsjdTrapFunc func, void *obj);
void ADXSJD_SetTrapNumSmpl(ADXSJD_OBJ *sjd, int nsmpl);
void ADXSJD_SetTrapCnt(ADXSJD_OBJ *sjd, int cnt);
void ADXSJD_SetTrapDtLen(ADXSJD_OBJ *sjd, int len);
// save the samples and keys that ADX's next block is decoded with.
// ADXSJD_RestoreSnapshot puts the last ones saved back, so that the decoder can
// decode from that block again
void ADXSJD_TakeSnapshot(ADXSJD_OBJ *sjd);
void ADXSJD_RestoreSnapshot(ADXSJD_OBJ *sjd);

// what the stream's header gives, as the ADXB_ calls of the same names return
// it. until a header is read, they give the last stream's
int ADXSJD_GetFormat(ADXSJD_OBJ *sjd);
int ADXSJD_GetSfreq(ADXSJD_OBJ *sjd);
int ADXSJD_GetNumChan(ADXSJD_OBJ *sjd);
int ADXSJD_GetOutBps(ADXSJD_OBJ *sjd);
int ADXSJD_GetBlkSmpl(ADXSJD_OBJ *sjd);
int ADXSJD_GetTotalNumSmpl(ADXSJD_OBJ *sjd);
int ADXSJD_GetNumLoop(ADXSJD_OBJ *sjd);
int ADXSJD_GetLpStartPos(ADXSJD_OBJ *sjd);
int ADXSJD_GetLpStartOfst(ADXSJD_OBJ *sjd);
int ADXSJD_GetLpEndPos(ADXSJD_OBJ *sjd);
int ADXSJD_GetLpEndOfst(ADXSJD_OBJ *sjd);
// return the volume, or channel ch's pan, of the header's AINF block. a header
// without one gives 0 and ADXT_PAN_AUTO, and so does a decoder at neither
// ADXSJD_STAT_DECODE nor ADXSJD_STAT_DECEND
short ADXSJD_GetDefOutVol(ADXSJD_OBJ *sjd);
short ADXSJD_GetDefPan(ADXSJD_OBJ *sjd, int ch);
// return spsd
void *ADXSJD_GetSpsdInfo(ADXSJD_OBJ *sjd);

#ifdef __cplusplus
}
#endif

#endif
