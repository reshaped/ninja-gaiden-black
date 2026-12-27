// ADX headers and footers start with a 16-bit marker and a 16-bit count of the
// bytes that follow. all fields are big-endian
#ifndef ADX_ADX_HEADER_H
#define ADX_ADX_HEADER_H

#define ADX_MARK 0x8000 // a header's first word
#define ADX_END_MARK 0x8001 // a footer's first word
#define ADX_MARK_LEN 2
#define ADX_PREFIX_LEN (ADX_MARK_LEN * 2) // the mark and the count

// the first version whose header holds each channel's starting samples
#define ADX_IDLY_VERSION 4
// the flags byte, after the version, says which keys the blocks need. below
// ADX_KEYS_OWN they need none
#define ADX_KEYS_OWN 8 // from here up, the decoder's own
#define ADX_KEYS_FROM_TOTAL 0x10 // from here up, made from the total

#define ADX_LOOP_LEN 0x14 // the bytes of each loop, after the loops' count

// AINF block signature
#define ADX_AINF_ID ('A' << 24 | 'I' << 16 | 'N' << 8 | 'F')

// the predictor's coefficients are in 4,096ths, 1 << ADX_COEF_SHIFT
#define ADX_COEF_SHIFT 12

// a total of more samples than any stream holds
#define ADX_ENDLESS 0x7fff0000

// the big-endian word at p, a char *, as an unsigned short
#define ADX_BE16(p) ((unsigned short)((p)[0] << 8 | (p)[1] & 0xff))

// the signed value of w, a big-endian word loaded as an unsigned short
// @hack spelling: cast only the shifted word instead of casting the
// whole swap once
#define ADX_SWAP16(w) ((short)((w) << 8) | ((w) >> 8))

__inline unsigned short adx_swap16(unsigned short w)
{
    return (unsigned short)(w << 8 | w >> 8);
}

__inline int adx_swap32(int x)
{
    return ((x & 0xff) << 24) | ((x & 0xff00) << 8) | ((x & 0xff0000) >> 8) |
           ((x >> 24) & 0xff);
}

#ifdef __cplusplus
extern "C" {
#endif

// compute predictor coefficients for a cutoff of cof hertz at sfreq samples a
// second. *k0 applies to the latest sample, and *k1 to the one before it
void ADX_GetCoefficient(int cof, int sfreq, short *k0, short *k1);
// search size bytes at hdr for the first ADX_MARK at an even offset. return
// zero with the low 16 bits of the offset in *ofst. if no mark is found, clear
// *ofst and return -1
int ADX_ScanInfoCode(char *hdr, int size, short *ofst);

// ADX_DecodeInfo functions return zero on success or -1 for a short buffer or
// header. a missing header returns -2 except in ADX_DecodeInfoExIdly, which
// returns -1. ADX_DecodeInfo itself ignores the header's byte count

// hdrlen and blklen count bytes. total counts samples per channel. blksmpl
// gives samples per block, or zero if bps is zero
int ADX_DecodeInfo(char *hdr, int size, short *hdrlen, char *enc, char *bps,
                   char *blklen, char *nch, int *sfreq, int *total,
                   int *blksmpl);
// read the predictor's cutoff, in hertz
int ADX_DecodeInfoExADPCM2(char *hdr, int size, short *cof);
int ADX_DecodeInfoExVer(char *hdr, int size, unsigned char *ver,
                        unsigned char *flags);
// read the samples two channels' predictors start from: dly0[ch] gets
// channel ch's latest, and dly1[ch] the one before it. a header before
// ADX_IDLY_VERSION gives zeros
int ADX_DecodeInfoExIdly(char *hdr, int size, short *dly0, short *dly1);
// read a single loop. *start_pos and *end_pos receive sample numbers,
// *start_ofst and *end_ofst receive stream byte offsets, and *ins_nsmpl
// receives the number of samples inserted before the data. *nloop receives the
// loop count or zero if unreadable. return -2 for counts other than one
int ADX_DecodeInfoExLoop(char *hdr, int size, int *ins_nsmpl, short *nloop,
                         short *lp_type, int *start_pos, int *start_ofst,
                         int *end_pos, int *end_ofst);
// read the AINF byte length, 16-byte ID, volume and two pan values. on failure
// *len is zero. a short header returns -1 and a missing marker returns -2. a
// loop in the header can cause reads up to 16 bytes past size
int ADX_DecodeInfoAinf(char *hdr, int size, int *len, char *id, short *vol,
                       short *pan);
// write the footer length to *ftrlen and return zero. return -1 for fewer than
// 16 bytes or -2 if ftr contains no footer
int ADX_DecodeFooter(char *ftr, int size, short *ftrlen);
// compute the header byte count including optional loop fields and extra bytes.
// before counts preceding bytes, normally ADX_PREFIX_LEN. padding makes before
// plus the result a multiple of unit
int ADX_CalcHdrInfoLen(int loop, int extra, int before, int unit);

#ifdef __cplusplus
}
#endif

#endif
