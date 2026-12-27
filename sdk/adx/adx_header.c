// ADX header and footer parsing, predictor coefficients and encoder header size

#include <limits.h>
#include <math.h>
#include <stddef.h>
#include <string.h>
#include "adx/adx_header.h"

// @hack spelling: write out the int byte swap instead of using adx_swap32
#define SWAP32(x)                                                              \
    ((((x) & 0xff) << 24) | (((x) & 0xff00) << 8) | (((x) & 0xff0000) >> 8) |  \
     (((x) >> 24) & 0xff))

// a header's fixed fields, all big-endian. in version ADX_IDLY_VERSION the
// loop's fields follow dly. in any other version they start at unk_14
typedef struct AdxHeader {
    unsigned short mark;
    unsigned short count; // the bytes after this word
    char enc;
    char blklen;
    char bps;
    char nch;
    int sfreq;
    int total;
    unsigned short cof;
    unsigned char ver;
    unsigned char flags;
    char unk_14[4]; // nothing reads it in version ADX_IDLY_VERSION
    // each channel's latest sample, and the one before it
    unsigned short dly[2][2];
} AdxHeader;

// minimum header size through the last field each decoder reads
enum {
    INFO_LEN = offsetof(AdxHeader, cof),
    COF_LEN = offsetof(AdxHeader, ver),
    VER_LEN = offsetof(AdxHeader, unk_14),
    IDLY_LEN = sizeof(AdxHeader)
};

#define TWO_PI 6.2831855F
// 1.0 in the coefficients' fixed point
#define COEF_ONE 4096.0F

void ADX_GetCoefficient(int cof, int sfreq, short *k0, short *k1)
{
    float a;
    float b;
    float c;
    a = (float)sqrt(2.0) - (float)cos(cof * TWO_PI / sfreq);
    b = (float)sqrt(2.0) - 1.0F;
    c = (a - (float)sqrt((a + b) * (a - b))) / b;
    *k0 = (short)(c * (2.0F * COEF_ONE));
    *k1 = (short)(c * c * -COEF_ONE);
}

// ADX_MARK's bytes, 0x80 0x00, as a little-endian short reads them
#define INFO_CODE 0x0080
// found's value until a mark is found
#define NOT_FOUND INT_MAX

int ADX_ScanInfoCode(char *hdr, int size, short *ofst)
{
    int i;
    int found = NOT_FOUND;
    for (i = 0; i < size - 1; i += 2) {
        if (*(short *)(hdr + i) == INFO_CODE) {
            found = i;
            break;
        }
    }
    if (found < NOT_FOUND) {
        *ofst = (short)found;
        return 0;
    }
    *ofst = 0;
    return -1;
}

// the bytes of a block's scale, which its samples follow
#define SCALE_LEN 2

int ADX_DecodeInfo(char *hdr, int size, short *hdrlen, char *enc, char *bps,
                   char *blklen, char *nch, int *sfreq, int *total,
                   int *blksmpl)
{
    AdxHeader *header = (AdxHeader *)hdr;
    unsigned char *p = (unsigned char *)hdr;
    if (size < INFO_LEN) {
        return -1;
    }
    // @hack spelling: read the count and sfreq's first word from hdr's signed
    // bytes with masks, and cast the mark, instead of using p's bytes alone
    if ((unsigned short)(p[0] << 8 | p[1]) != ADX_MARK) {
        return -2;
    }
    *hdrlen = ADX_BE16(hdr + 2) + ADX_PREFIX_LEN;
    *enc = header->enc;
    *blklen = header->blklen;
    *bps = header->bps;
    *nch = header->nch;
    *sfreq = ((ADX_BE16(hdr + 8) << 8 | p[10]) << 8) | p[11];
    *total = p[12] << 24 | p[13] << 16 | p[14] << 8 | p[15];
    if (*bps == 0) {
        *blksmpl = 0;
    } else {
        *blksmpl = (*blklen - SCALE_LEN) * CHAR_BIT / *bps;
    }
    return 0;
}

int ADX_DecodeInfoExADPCM2(char *hdr, int size, short *cof)
{
    AdxHeader *header = (AdxHeader *)hdr;
    if (size < COF_LEN) {
        return -1;
    }
    if (ADX_BE16(hdr) != ADX_MARK) {
        return -2;
    }
    if (ADX_SWAP16(header->count) < COF_LEN - ADX_PREFIX_LEN) {
        return -1;
    }
    *cof = ADX_SWAP16(header->cof);
    return 0;
}

int ADX_DecodeInfoExVer(char *hdr, int size, unsigned char *ver,
                        unsigned char *flags)
{
    AdxHeader *header = (AdxHeader *)hdr;
    if (size < VER_LEN) {
        return -1;
    }
    if (ADX_BE16(hdr) != ADX_MARK) {
        return -2;
    }
    if (ADX_SWAP16(header->count) < VER_LEN - ADX_PREFIX_LEN) {
        return -1;
    }
    *ver = header->ver;
    *flags = header->flags;
    return 0;
}

int ADX_DecodeInfoExIdly(char *hdr, int size, short *dly0, short *dly1)
{
    AdxHeader *header = (AdxHeader *)hdr;
    unsigned char ver;
    unsigned char flags;
    if (ADX_DecodeInfoExVer(hdr, size, &ver, &flags) < 0) {
        return -1;
    }
    if (ver >= ADX_IDLY_VERSION) {
        if (size < IDLY_LEN) {
            return -1;
        }
        if (ADX_SWAP16(header->count) < IDLY_LEN - ADX_PREFIX_LEN) {
            return -1;
        }
        dly0[0] = ADX_SWAP16(header->dly[0][0]);
        dly1[0] = ADX_SWAP16(header->dly[0][1]);
        dly0[1] = ADX_SWAP16(header->dly[1][0]);
        dly1[1] = ADX_SWAP16(header->dly[1][1]);
    } else {
        dly0[0] = dly1[0] = dly0[1] = dly1[1] = 0;
    }
    return 0;
}

// the bytes a header must hold from the loops' lead-in on: the lead-in, the
// count, one loop, and 4 more that ADX_DecodeInfoExLoop doesn't read
#define LOOP_NEED (2 + 2 + ADX_LOOP_LEN + 4)

int ADX_DecodeInfoExLoop(char *hdr, int size, int *ins_nsmpl, short *nloop,
                         short *lp_type, int *start_pos, int *start_ofst,
                         int *end_pos, int *end_ofst)
{
    unsigned char ver;
    unsigned char flags;
    int result;
    int need;
    int at;
    *nloop = 0;
    result = ADX_DecodeInfoExVer(hdr, size, &ver, &flags);
    if (result < 0) {
        return result;
    }
    need = VER_LEN + LOOP_NEED;
    if (ver == ADX_IDLY_VERSION) {
        need = IDLY_LEN + LOOP_NEED;
    }
    if (size < need) {
        return -1;
    }
    if (ADX_SWAP16(((AdxHeader *)hdr)->count) < need - ADX_PREFIX_LEN) {
        return -1;
    }
    at = VER_LEN;
    if (ver == ADX_IDLY_VERSION) {
        at = IDLY_LEN;
    }
    *ins_nsmpl = ADX_SWAP16(*(unsigned short *)(hdr + at));
    at += 2;
    *nloop = ADX_SWAP16(*(unsigned short *)(hdr + at));
    at += 2;
    if (*nloop != 1) {
        return -2;
    }
    // a word nothing reads
    at += 2;
    *lp_type = ADX_SWAP16(*(unsigned short *)(hdr + at));
    at += 2;
    *start_pos = SWAP32(*(int *)(hdr + at));
    at += 4;
    *start_ofst = SWAP32(*(int *)(hdr + at));
    at += 4;
    *end_pos = SWAP32(*(int *)(hdr + at));
    at += 4;
    *end_ofst = SWAP32(*(int *)(hdr + at));
    return 0;
}

#define AINF_ID_LEN 16
// the bytes a header with no loop must hold from the loops' lead-in on: the
// lead-in, the count, the AINF block's mark, length, id, volume, unread word
// and pans, and 4 more that nothing reads
#define AINF_NEED (2 + 2 + 4 + 4 + AINF_ID_LEN + 2 + 2 + 4 + 4)

int ADX_DecodeInfoAinf(char *hdr, int size, int *len, char *id, short *vol,
                       short *pan)
{
    unsigned char *p = (unsigned char *)hdr;
    unsigned char ver;
    unsigned char flags;
    int result;
    int need;
    int at;
    int nloop;
    int mark;
    *len = 0;
    result = ADX_DecodeInfoExVer(hdr, size, &ver, &flags);
    if (result < 0) {
        return result;
    }
    need = VER_LEN + AINF_NEED;
    if (ver == ADX_IDLY_VERSION) {
        need = IDLY_LEN + AINF_NEED;
    }
    if (size < need) {
        return -1;
    }
    if (ADX_SWAP16(((AdxHeader *)hdr)->count) < need - ADX_PREFIX_LEN) {
        return -1;
    }
    at = VER_LEN;
    if (ver == ADX_IDLY_VERSION) {
        at = IDLY_LEN;
    }
    at += 2;
    nloop = ADX_SWAP16(*(unsigned short *)(hdr + at));
    at += 2;
    // @bug memory: need leaves out the ADX_LOOP_LEN bytes a loop adds. in a
    // header with a loop, the reads after this can run 16 bytes past size
    if (nloop != 0) {
        at += ADX_LOOP_LEN;
    }
    mark = p[at] << 24 | p[at + 1] << 16 | p[at + 2] << 8 | p[at + 3];
    at += 4;
    if (mark != ADX_AINF_ID) {
        return -2;
    }
    *len = SWAP32(*(int *)(hdr + at));
    at += 4;
    memcpy(id, hdr + at, AINF_ID_LEN);
    at += AINF_ID_LEN;
    *vol = ADX_SWAP16(*(unsigned short *)(hdr + at));
    at += 2;
    // a word nothing reads
    at += 2;
    pan[0] = ADX_SWAP16(*(unsigned short *)(hdr + at));
    at += 2;
    pan[1] = ADX_SWAP16(*(unsigned short *)(hdr + at));
    return 0;
}

// the bytes a footer must hold
#define FTR_LEN 16

int ADX_DecodeFooter(char *ftr, int size, short *ftrlen)
{
    if (size < FTR_LEN) {
        return -1;
    }
    if (ADX_BE16(ftr) != ADX_END_MARK) {
        return -2;
    }
    *ftrlen = ADX_SWAP16(*(unsigned short *)(ftr + 2)) + ADX_PREFIX_LEN;
    return 0;
}

// encoder header sizes in bytes after the count, including the trailing text.
// the second size includes the loop fields
#define ENC_HDR_LEN 0x22
#define ENC_HDR_LOOP_LEN 0x3a

int ADX_CalcHdrInfoLen(int loop, int extra, int before, int unit)
{
    int length;
    if (loop == 0) {
        length =
            (extra + before + ENC_HDR_LEN + unit - 1) / unit * unit - before;
    } else {
        length = (extra + before + ENC_HDR_LOOP_LEN + unit - 1) / unit * unit -
                 before;
    }
    return length;
}
