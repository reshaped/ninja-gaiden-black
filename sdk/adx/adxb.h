// ADXB reads the stream header and decodes blocks into 16-bit samples for each
// channel
#ifndef ADX_ADXB_H
#define ADX_ADXB_H

#include <sj.h>

struct ADXPD_OBJ;

#define ADXB_OBJ_MAX 16

// a decoder's states
#define ADXB_STAT_STOP 0
#define ADXB_STAT_PREP 1 // started
#define ADXB_STAT_EXEC 2 // decoding the blocks it was given
#define ADXB_STAT_END 3 // done with them

// a stream's formats
#define ADXB_FORMAT_ADX 0
#define ADXB_FORMAT_WAV 1
#define ADXB_FORMAT_SPSD 2
#define ADXB_FORMAT_AIFF 3
#define ADXB_FORMAT_AU 4
#define ADXB_FORMAT_AHX 0xa
#define ADXB_FORMAT_EXT 0x14 // other streams with an external decoder
// formats no reader in this build gives. ADXSJD would leave their headers in
// its input, as it leaves AHX's
#define ADXB_FORMAT_0B 0xb
#define ADXB_FORMAT_0C 0xc
#define ADXB_FORMAT_0F 0xf

#define ADXB_AHX_BLKSMPL 96 // the samples of an AHX block
#define ADXB_EXT_MAXBLK_SMPL 2048 // the samples of a block of ext_maxblk

#define ADXB_ENC_PCM (-1) // a PCM stream's enc

// a PCM stream's coding. the stream's format tells ADXB_PCM4 from ADXB_ULAW
#define ADXB_PCM16 0
#define ADXB_PCM8 1
#define ADXB_PCM4 2 // in WAV and SPSD
#define ADXB_ULAW 2 // in AU, 8-bit mu-law

// report the starting sample in *wpos and space for samples in *nroom. *nleft
// counts remaining samples, at most INT_MAX minus one block's sample count.
// only ADX uses *nleft. it writes the final block in full and can exceed *nroom
// by up to one block minus one sample. the caller ignores the returned pointer
typedef short *(*ADXB_GETWR)(void *obj, int *wpos, int *nroom, int *nleft);
// called after a run decodes dtlen bytes into nsmpl samples of each channel
typedef void (*ADXB_ADDWR)(void *obj, int dtlen, int nsmpl);
// called by each ADXB_ExecHndl. dtlen is the bytes of input decoded since the
// last call, and nbyte the bytes the last run wrote for all channels
typedef void (*AdxbDecodedFunc)(void *obj, int dtlen, int nbyte);

// what ADXB_GETWR last gave
typedef struct AdxbWr {
    int wpos;
    int nroom;
    int nleft;
} AdxbWr;

// what the last run decoded
typedef struct AdxbDecoded {
    int nsmpl; // the samples of each channel
    int dtlen; // the bytes of input
} AdxbDecoded;

// an ADXB decoder. the fields from enc to lp_end_ofst are the header's
typedef struct ADXB_OBJ {
    short used;
    // each header reader and ADXB_SetDefFmt set it to 1. nothing reads it
    short unk_02;
    int stat; // an ADXB_STAT_ state
    struct ADXPD_OBJ *xpd;
    char enc; // ADX's encoding, or ADXB_ENC_PCM
    char bps; // the bits of a sample
    char nch;
    char blklen; // the bytes of an ADX block of one channel
    int blksmpl; // the samples of a block
    int sfreq;
    int total; // the samples of each channel
    short cof; // the predictor's cutoff, in hertz
    short pad_1e;
    int lp_ins_nsmpl; // the samples inserted before the data
    short nloop;
    short lp_type;
    int lp_start_pos; // in samples
    int lp_start_ofst; // in bytes of the stream
    int lp_end_pos;
    int lp_end_ofst;
    int maxnch; // nothing reads it
    // the output: pcmbsize samples of channel 0 at pcmbuf, and as many of
    // channel 1 at pcmbuf + pcmbdist
    short *pcmbuf;
    int pcmbsize;
    int pcmbdist;
    unsigned char *ibuf; // the blocks ADXB_EntryData gave
    int nblk; // blocks, or samples per channel for PCM
    // copies of nch, blklen, blksmpl and the output, made as the header is
    // read. each run is placed by them
    int dec_nch;
    int dec_blklen;
    int dec_blksmpl;
    short *dec_pcmbuf;
    int dec_pcmbsize;
    int dec_pcmbdist;
    AdxbWr wr;
    int unk_74; // set to 0. nothing reads it
    ADXB_GETWR get_wr;
    void *get_obj;
    ADXB_ADDWR add_wr;
    void *add_obj;
    int nsmpl; // the samples written. an ADX header doesn't clear it
    int wpos; // where the decoder's own get_wr writes next
    AdxbDecoded dec;
    short format; // an ADXB_FORMAT_ format
    // the format ADXB_SetDefFmt gives, or 0 for none. nothing sets it
    short def_format;
    short pcm_encoding; // an ADXB_PCM16 to ADXB_ULAW coding
    short unk_9e;
    short key[3]; // the decoder's own keys, for ADX_KEYS_OWN. always 0
    // the expander's keys and samples, as ADXB_TakeSnapshot saved them.
    // snap_dly0[ch] is channel ch's latest sample, and snap_dly1[ch] the one
    // before it
    short snap_key[3];
    short snap_dly0[2];
    short snap_dly1[2];
    void *ahx; // AHX's decoder. nothing sets it
    int ahx_maxsmpl;
    int ahx_maxblk; // ahx_maxsmpl in blocks of ADXB_AHX_BLKSMPL
    void *ext; // ADXB_FORMAT_EXT's decoder. nothing sets it
    int ext_maxsmpl;
    int ext_maxblk; // ext_maxsmpl in blocks of ADXB_EXT_MAXBLK_SMPL
    int ainf_len; // the bytes of the header's AINF block, or 0
    char ainf_id[16];
    short def_outvol; // the AINF block's volume, or 0
    short def_pan[2]; // its pans, or ADXT_PAN_AUTO
    short pad_e6;
    int dec_dtlen_told; // dec.dtlen when dec_func was last told
    int unk_ec; // set to 0. nothing reads it
    AdxbDecodedFunc dec_func; // nothing sets it
    void *dec_obj;
} ADXB_OBJ;

#ifdef __cplusplus
extern "C" {
#endif

// every call initializes ADXPD and releases all decoders
void ADXB_Init(void);
// create a stopped decoder with pcmbsize samples per ring. channel zero starts
// at pcmbuf and channel one starts pcmbdist samples later. allow an extra block
// past each ring for the last ADX write. a full decoder or expander pool
// returns null. maxnch is unchecked
ADXB_OBJ *ADXB_Create(int maxnch, short *pcmbuf, int pcmbsize, int pcmbdist);
// free the decoder and its expander. a null adxb is ignored
void ADXB_Destroy(ADXB_OBJ *adxb);
// return the header length in bytes, which may exceed size. a short or
// unreadable header returns zero. unsupported AHX returns -1 and reports an
// error. AIFF needs at least 4096 bytes and reports a length four bytes short
// of the sample offset. accepted 24- and 32-bit AIFF and WAV files decode to
// noise
//
// reads may extend 44 bytes beyond size or to the end of an AIFF form. zero
// channels, empty blocks or zero samples per block can cause a crash here or
// during playback
int ADXB_DecodeHeader(ADXB_OBJ *adxb, char *hdr, int size);
// headerless streams use def_format at 48 kHz, 16-bit stereo, with no end
// marker
void ADXB_SetDefFmt(ADXB_OBJ *adxb);
// install an output placement callback. without one, each run starts writing at
// the beginning of pcmbuf
void ADXB_EntryGetWrFunc(ADXB_OBJ *adxb, ADXB_GETWR func, void *obj);
// keep ibuf valid until the decoder finishes reading its ibuflen bytes
void ADXB_EntryData(ADXB_OBJ *adxb, unsigned char *ibuf, int ibuflen);
// prepare the queued blocks for ADXB_ExecHndl
void ADXB_Start(ADXB_OBJ *adxb);
// stop playback and clear the predictor's sample history
void ADXB_Stop(ADXB_OBJ *adxb);
// only ADXB_STAT_END accepts this transition back to the stopped state
void ADXB_EndDecode(ADXB_OBJ *adxb);
// decode as many blocks as fit in the output and switch to ADXB_STAT_END
void ADXB_ExecHndl(ADXB_OBJ *adxb);
// save the expander's samples and keys in the decoder
void ADXB_TakeSnapshot(ADXB_OBJ *adxb);
// give the expander what ADXB_TakeSnapshot last saved
void ADXB_RestoreSnapshot(ADXB_OBJ *adxb);
// always zero here. a nonzero value would silence ADXSJD header errors
int adxb_get_err_off(void);

// for a null decoder ADXB_GetNumChan reports an error and returns -1.
// ADXB_GetLpStartOfst returns zero
int ADXB_GetStat(ADXB_OBJ *adxb);
short *ADXB_GetPcmBuf(ADXB_OBJ *adxb);
int ADXB_GetFormat(ADXB_OBJ *adxb);
int ADXB_GetSfreq(ADXB_OBJ *adxb);
int ADXB_GetNumChan(ADXB_OBJ *adxb);
// decoded samples always occupy 16 bits. this query reports 4 for ADXB_PCM4, 8
// for SPSD's ADXB_PCM8 and 16 for everything else
int ADXB_GetOutBps(ADXB_OBJ *adxb);
int ADXB_GetBlkSmpl(ADXB_OBJ *adxb);
int ADXB_GetTotalNumSmpl(ADXB_OBJ *adxb);
int ADXB_GetNumLoop(ADXB_OBJ *adxb);
int ADXB_GetLpStartPos(ADXB_OBJ *adxb);
int ADXB_GetLpStartOfst(ADXB_OBJ *adxb);
int ADXB_GetLpEndPos(ADXB_OBJ *adxb);
int ADXB_GetLpEndOfst(ADXB_OBJ *adxb);
int ADXB_GetAinfLen(ADXB_OBJ *adxb);
short ADXB_GetDefOutVol(ADXB_OBJ *adxb);
short ADXB_GetDefPan(ADXB_OBJ *adxb, int ch);
// return the last run's bytes of input, and its samples of each channel
int ADXB_GetDecDtLen(ADXB_OBJ *adxb);
int ADXB_GetDecNumSmpl(ADXB_OBJ *adxb);

// the calls to AHX's decoder, ahx, and to ADXB_FORMAT_EXT's, ext. nothing sets
// either, so each call but adxb_exec_ahx does nothing, or only keeps its
// nsmpl. adxb_exec_ahx doesn't test ahx, and calls a null function
void ADXB_SetAhxInSj(ADXB_OBJ *adxb, SJ_OBJ *sj);
void ADXB_SetAhxDecSmpl(ADXB_OBJ *adxb, int nsmpl);
void ADXB_AhxTermSupply(ADXB_OBJ *adxb);
void adxb_exec_ahx(ADXB_OBJ *adxb);
void ADXB_SetExtInSj(ADXB_OBJ *adxb, SJ_OBJ *sj);
void ADXB_SetExtDecSmpl(ADXB_OBJ *adxb, int nsmpl);
void ADXB_ExtTermSupply(ADXB_OBJ *adxb);
void adxb_exec_ext(ADXB_OBJ *adxb);
// configure ADXB_FORMAT_EXT as 16-bit stereo at 44,100 Hz with no end. ignore
// hdr. return 1 on success or 0 if the decoder has no ext
int adxb_decode_header_ext(ADXB_OBJ *adxb, char *hdr, int size);

// the PCM formats. an ADXB_Check call returns nonzero for a header of its
// format. an ADXB_DecodeHeader call reads one as ADXB_DecodeHeader does, and
// an ADXB_ExecOne call decodes the blocks given
int ADXB_CheckAu(char *hdr);
int ADXB_DecodeHeaderAu(ADXB_OBJ *adxb, char *hdr, int size);
void ADXB_ExecOneAu(ADXB_OBJ *adxb);
int ADXB_CheckAiff(char *hdr);
int ADXB_DecodeHeaderAiff(ADXB_OBJ *adxb, char *hdr, int size);
void ADXB_ExecOneAiff(ADXB_OBJ *adxb);
int ADXB_CheckWav(char *hdr);
int ADXB_DecodeHeaderWav(ADXB_OBJ *adxb, char *hdr, int size);
void ADXB_ExecOneWav(ADXB_OBJ *adxb);
void ADXB_ExecOneWav16(ADXB_OBJ *adxb); // for SPSD's blocks too
int ADXB_CheckSpsd(char *hdr);
int ADXB_DecodeHeaderSpsd(ADXB_OBJ *adxb, char *hdr, int size);

#ifdef __cplusplus
}
#endif

#endif
