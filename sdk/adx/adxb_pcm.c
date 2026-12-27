// PCM header parsing and sample decoding for AU, AIFF, WAV and SPSD

#include <dsound.h>
#include <limits.h>
#include <string.h>
#include "adx/adx_header.h"
#include "adx/adxb.h"
#include "adx/adxpd.h"
#include "adx/adxb_pcm/text.inc"

// read the little-endian word or dword at p, which may be unaligned
#define PCM_READ_LE16(p) ((p)[0] | (p)[1] << 8)
#define PCM_READ_LE32(p) ((p)[0] | (p)[1] << 8 | (p)[2] << 16 | (p)[3] << 24)
// swap the bytes of a word or a dword
#define PCM_SWAP16(x) ((x) >> 8 & 0xff | ((x) & 0xff) << 8)
// @hack spelling: PCM_SWAP32 writes out the dword byte swap instead of using
// adx_swap32
#define PCM_SWAP32(x)                                                          \
    ((x) << 24 | ((x) & 0xff00) << 8 | ((x) >> 8) & 0xff00 | ((x) >> 24) & 0xff)

// the bytes of a magic or of a chunk's id, and of a chunk's id and size
#define ID_BYTES 4
#define CHUNK_HEADER_BYTES 8
// the bytes of a 16-bit sample, or of a word of 4-bit ones
#define PCM16_BYTES 2

// a WAV file's format chunk, after its id and its size
typedef struct WavFormat {
    short tag;
    short nch;
    int sfreq;
    int bytes_per_second;
    short block_align;
    short bps;
} WavFormat;

typedef struct SpsdHeader {
    char id[4];
    unsigned char unk_04[3];
    unsigned char data_paragraphs; // data offset in paragraphs
    unsigned char format;
    unsigned char nch; // masked bits hold channel count minus one
    unsigned char unk_0a[2];
    int data_bytes;
    unsigned char unk_10[26];
    unsigned short sfreq;
} SpsdHeader;

// each mu-law code's 16-bit linear sample
short adxb_ulaw_table[256] = {
#include "adx/adxb_pcm/adxb_ulaw_table.inc"
};

// WAV chunk IDs recognized by ADX_DecodeInfoWav
char *adxb_wav_fmt_id = FMT_CHUNK_ID_TEXT;
char *adxb_wav_data_id = DATA_CHUNK_ID_TEXT;

void ADXB_ExecOneAiff16(ADXB_OBJ *adxb);

// the magics an AU header may start with, as PCM_READ_LE32 reads them
#define AU_MAGIC 0x646e732e
#define AU_ALT_MAGIC 0x0064732e
// the AU header's encodings
#define AU_ULAW 1
#define AU_LINEAR8 2
#define AU_LINEAR16 3

// read an AU header, and return where its data begins. it returns null for a
// header with no AU magic, with a data offset past size, or with an encoding
// it can't decode
static char *adxb_ParseAuHeader(char *hdr, int size, int *sfreq, int *nch,
                                int *bps, int *total, int *pcm_encoding)
{
    unsigned char *p = (unsigned char *)hdr;
    unsigned int value;
    int offset;
    int bytes;
    int encoding;
    value = PCM_READ_LE32(p);
    p += 4;
    if (value != AU_ALT_MAGIC && value != AU_MAGIC) {
        return 0;
    }
    value = PCM_READ_LE32(p);
    offset = PCM_SWAP32(value);
    p += 4;
    // @bug memory: only the offset is held to size, so with a size under the
    // header's 24 bytes the reads below run past it
    if (offset > size) {
        return 0;
    }
    value = PCM_READ_LE32(p);
    bytes = PCM_SWAP32(value);
    p += 4;
    value = PCM_READ_LE32(p);
    encoding = PCM_SWAP32(value);
    p += 4;
    switch (encoding) {
    case AU_LINEAR16:
        *pcm_encoding = ADXB_PCM16;
        *bps = 16;
        break;
    case AU_LINEAR8:
        *pcm_encoding = ADXB_PCM8;
        *bps = 8;
        break;
    case AU_ULAW:
        *pcm_encoding = ADXB_ULAW;
        *bps = 8;
        break;
    default:
        return 0;
    }
    *sfreq = PCM_READ_LE32(p);
    *sfreq = PCM_SWAP32(*sfreq);
    p += 4;
    *nch = PCM_READ_LE32(p);
    *nch = PCM_SWAP32(*nch);
    // @bug arithmetic: a header of 0 channels faults at the division by *nch
    if (*pcm_encoding == ADXB_ULAW) {
        *total = bytes / *nch;
    } else if (*pcm_encoding == ADXB_PCM8) {
        *total = bytes / *nch;
    } else if (*pcm_encoding == ADXB_PCM16) {
        *total = bytes / PCM16_BYTES / *nch;
    } else {
        *total = ADX_ENDLESS;
    }
    return hdr + offset;
}

int ADXB_CheckAu(char *hdr)
{
    return memcmp(hdr, AU_MAGIC_TEXT, ID_BYTES) == 0 ||
           memcmp(hdr, AU_ALT_MAGIC_TEXT, ID_BYTES) == 0;
}

// the bytes adxb_ParseAuHeader reads before it tests size
#define AU_MIN_BYTES 8

// read the AU equivalents of the ADX_DecodeInfo fields plus the PCM encoding.
// return zero on success or -1 if the header is unreadable
int ADX_DecodeInfoAu(char *hdr, int size, short *hdrlen, char *enc, char *bps,
                     char *blklen, char *nch, int *sfreq, int *total,
                     int *blksmpl, int *pcm_encoding)
{
    int au_sfreq;
    int au_nch;
    int au_bps;
    int au_total;
    char *data;
    if (size < AU_MIN_BYTES) {
        *hdrlen = 0;
        return -1;
    }
    data = adxb_ParseAuHeader(hdr, size, &au_sfreq, &au_nch, &au_bps, &au_total,
                              pcm_encoding);
    if (data == 0) {
        return -1;
    }
    *hdrlen = data - hdr;
    if (*hdrlen <= 0) {
        return -1;
    }
    *sfreq = au_sfreq;
    *nch = au_nch;
    *bps = au_bps;
    *total = au_total;
    *enc = ADXB_ENC_PCM;
    *blklen = *bps * *nch / CHAR_BIT;
    *blksmpl = 1;
    return 0;
}

// set the decoder up for the PCM header just read into it
static __forceinline void adxb_begin_pcm(ADXB_OBJ *adxb, int format)
{
    adxb->cof = 0;
    adxb->lp_type = 0;
    adxb->nloop = 0;
    adxb->lp_end_ofst = 0;
    adxb->lp_end_pos = 0;
    adxb->lp_start_ofst = 0;
    adxb->lp_start_pos = 0;
    adxb->lp_ins_nsmpl = 0;
    adxb->dec_nch = adxb->nch;
    adxb->dec_blklen = adxb->blklen;
    adxb->dec_blksmpl = adxb->blksmpl;
    adxb->dec_pcmbuf = adxb->pcmbuf;
    adxb->dec_pcmbsize = adxb->pcmbsize;
    adxb->dec_pcmbdist = adxb->pcmbdist;
    adxb->wpos = 0;
    adxb->nsmpl = 0;
    adxb->format = format;
}

// place the next run, and return its samples of each channel: the blocks
// given, cut to the room there is and to the end of dec_pcmbuf
static __forceinline int adxb_begin_run(ADXB_OBJ *adxb)
{
    int count;
    adxb->get_wr(adxb->get_obj, &adxb->wr.wpos, &adxb->wr.nroom,
                 &adxb->wr.nleft);
    count = adxb->dec_pcmbsize - adxb->wr.wpos;
    if (count > adxb->wr.nroom) {
        count = adxb->wr.nroom;
    }
    if (count > adxb->nblk) {
        count = adxb->nblk;
    }
    return count;
}

int ADXB_DecodeHeaderAu(ADXB_OBJ *adxb, char *hdr, int size)
{
    short hdrlen;
    int pcm_encoding;
    adxb->unk_02 = 1;
    if (ADX_DecodeInfoAu(hdr, size, &hdrlen, &adxb->enc, &adxb->bps,
                         &adxb->blklen, &adxb->nch, &adxb->sfreq, &adxb->total,
                         &adxb->blksmpl, &pcm_encoding) < 0) {
        return 0;
    }
    adxb_begin_pcm(adxb, ADXB_FORMAT_AU);
    adxb->pcm_encoding = pcm_encoding;
    return hdrlen;
}

void ADXB_ExecOneAu8(ADXB_OBJ *adxb)
{
    unsigned char *data = adxb->ibuf;
    int count;
    int i;
    short *left;
    short *right;
    if (adxb->stat == ADXB_STAT_PREP &&
        ADXPD_GetStat(adxb->xpd) == ADXPD_STAT_STOP) {
        count = adxb_begin_run(adxb);
        left = adxb->dec_pcmbuf + adxb->wr.wpos;
        if (adxb->nch == 2) {
            right = adxb->dec_pcmbuf + adxb->dec_pcmbdist + adxb->wr.wpos;
            for (i = 0; i < count; i++) {
                left[i] = data[i * 2] << 8;
                right[i] = data[i * 2 + 1] << 8;
            }
        } else {
            for (i = 0; i < count; i++) {
                left[i] = data[i] << 8;
            }
        }
        adxb->dec.nsmpl = count;
        adxb->dec.dtlen = adxb->nch * count;
        adxb->stat = ADXB_STAT_EXEC;
    }
    if (adxb->stat == ADXB_STAT_EXEC) {
        adxb->add_wr(adxb->add_obj, adxb->dec.dtlen, adxb->dec.nsmpl);
        adxb->stat = ADXB_STAT_END;
    }
}

void ADXB_ExecOneAuUlaw(ADXB_OBJ *adxb)
{
    unsigned char *data = adxb->ibuf;
    int count;
    int i;
    short *left;
    short *right;
    if (adxb->stat == ADXB_STAT_PREP &&
        ADXPD_GetStat(adxb->xpd) == ADXPD_STAT_STOP) {
        count = adxb_begin_run(adxb);
        left = adxb->dec_pcmbuf + adxb->wr.wpos;
        if (adxb->nch == 2) {
            right = adxb->dec_pcmbuf + adxb->dec_pcmbdist + adxb->wr.wpos;
            for (i = 0; i < count; i++) {
                left[i] = adxb_ulaw_table[data[i * 2]];
                right[i] = adxb_ulaw_table[data[i * 2 + 1]];
            }
        } else {
            for (i = 0; i < count; i++) {
                left[i] = adxb_ulaw_table[data[i]];
            }
        }
        adxb->dec.nsmpl = count;
        adxb->dec.dtlen = adxb->nch * count;
        adxb->stat = ADXB_STAT_EXEC;
    }
    if (adxb->stat == ADXB_STAT_EXEC) {
        adxb->add_wr(adxb->add_obj, adxb->dec.dtlen, adxb->dec.nsmpl);
        adxb->stat = ADXB_STAT_END;
    }
}

void ADXB_ExecOneAu(ADXB_OBJ *adxb)
{
    if (adxb->pcm_encoding == ADXB_ULAW) {
        ADXB_ExecOneAuUlaw(adxb);
    } else if (adxb->pcm_encoding == ADXB_PCM8) {
        ADXB_ExecOneAu8(adxb);
    } else {
        ADXB_ExecOneAiff16(adxb);
    }
}

// the ids of an AIFF file's form and chunks, as PCM_READ_LE32 reads them
#define FORM_ID 0x4d524f46
#define AIFF_ID 0x46464941
#define COMM_ID 0x4d4d4f43
#define SSND_ID 0x444e5353
// minimum COMM chunk size in bytes
#define COMM_BYTES 0x12
// the exponent of an 80-bit float whose integer part is its mantissa's top
// 16 bits: the format's bias, 0x3fff, plus 15
#define RATE_EXPONENT 0x400e

// read an AIFF header and return the SSND data pointer. return null if the FORM
// is not AIFF, COMM is too short or the form ends before SSND
static char *adxb_ParseAiffHeader(char *hdr, int *sfreq, int *nch, int *bps,
                                  int *total)
{
    unsigned char *p = (unsigned char *)hdr;
    unsigned char *end;
    unsigned int id;
    int size;
    unsigned int type;
    unsigned int offset;
    unsigned short exponent;
    unsigned short mantissa;
    int have_comm = 0;
    int have_ssnd = 0;
    char *data = 0;
    id = PCM_READ_LE32(p);
    p += 4;
    size = PCM_READ_LE32(p);
    p += 4;
    type = PCM_READ_LE32(p);
    p += 4;
    if (id != FORM_ID) {
        return 0;
    }
    if (type != AIFF_ID) {
        return 0;
    }
    size = PCM_SWAP32(size);
    end = p + size - ID_BYTES;
    // @bug memory: only the form's own size bounds the walk, so a chunk that
    // reaches past the bytes given has the loop read past them
    while (p < end) {
        id = PCM_READ_LE32(p);
        p += 4;
        size = PCM_READ_LE32(p);
        size = PCM_SWAP32(size);
        p += 4;
        switch (id) {
        case COMM_ID:
            if (have_comm == 0) {
                if (size < COMM_BYTES) {
                    return 0;
                }
                *nch = PCM_READ_LE16(p);
                *nch = PCM_SWAP16(*nch);
                p += 2;
                *total = PCM_READ_LE32(p);
                *total = PCM_SWAP32(*total);
                p += 4;
                *bps = PCM_READ_LE16(p);
                *bps = PCM_SWAP16(*bps);
                p += 2;
                // the rate, an 80-bit float, from its exponent and the top
                // 16 bits of its 8-byte mantissa
                exponent = PCM_READ_LE16(p);
                p += 2;
                mantissa = PCM_READ_LE16(p);
                p += 8;
                // @bug arithmetic: a rate of 65,536 or more has an exponent
                // past RATE_EXPONENT, and the shift's count is then
                // negative
                *sfreq = adx_swap16(mantissa) >>
                         (RATE_EXPONENT - adx_swap16(exponent));
                have_comm = 1;
                if (have_ssnd) {
                    return data;
                }
            }
            break;
        case SSND_ID:
            if (have_ssnd == 0) {
                // @bug logic: p still points to the SSND block size, so sample
                // data starts 4 bytes early. if COMM follows SSND, the loop
                // reads the block size and sample data as chunks
                offset = PCM_READ_LE32(p);
                p += 4;
                have_ssnd = 1;
                data = (char *)p + PCM_SWAP32(offset);
                if (have_comm) {
                    return data;
                }
            }
            break;
        default:
            p += (size + 1) & ~1;
            break;
        }
    }
    // @bug uninitialized: a form with SSND and no COMM returns data with
    // *sfreq, *nch, *bps and *total unset
    return data;
}

int ADXB_CheckAiff(char *hdr)
{
    return memcmp(hdr, FORM_ID_TEXT, ID_BYTES) == 0 &&
           memcmp(hdr + CHUNK_HEADER_BYTES, AIFF_ID_TEXT, ID_BYTES) == 0;
}

// the least ADX_DecodeInfoAiff takes. adxb_ParseAiffHeader is given no size
#define AIFF_MIN_BYTES 0x1000

// decode the AIFF header at hdr into the same fields as ADX_DecodeInfo. return
// zero on success or -1 on failure
int ADX_DecodeInfoAiff(char *hdr, int size, short *hdrlen, char *enc, char *bps,
                       char *blklen, char *nch, int *sfreq, int *total,
                       int *blksmpl)
{
    int aiff_sfreq;
    int aiff_nch;
    int aiff_bps;
    int aiff_total;
    char *data;
    if (size < AIFF_MIN_BYTES) {
        *hdrlen = 0;
        return -1;
    }
    data = adxb_ParseAiffHeader(hdr, &aiff_sfreq, &aiff_nch, &aiff_bps,
                                &aiff_total);
    if (data == 0) {
        return -1;
    }
    *hdrlen = data - hdr;
    if (*hdrlen <= 0) {
        return -1;
    }
    *sfreq = aiff_sfreq;
    *nch = aiff_nch;
    *bps = aiff_bps;
    *total = aiff_total;
    *enc = ADXB_ENC_PCM;
    *blklen = *bps * *nch / CHAR_BIT;
    *blksmpl = 1;
    return 0;
}

int ADXB_DecodeHeaderAiff(ADXB_OBJ *adxb, char *hdr, int size)
{
    short hdrlen;
    adxb->unk_02 = 1;
    if (ADX_DecodeInfoAiff(hdr, size, &hdrlen, &adxb->enc, &adxb->bps,
                           &adxb->blklen, &adxb->nch, &adxb->sfreq,
                           &adxb->total, &adxb->blksmpl) < 0) {
        return 0;
    }
    adxb_begin_pcm(adxb, ADXB_FORMAT_AIFF);
    // @bug logic: every bps but 8 is taken for 16, those of 24 and 32 too
    adxb->pcm_encoding = adxb->bps == 8 ? ADXB_PCM8 : ADXB_PCM16;
    return hdrlen;
}

void ADXB_ExecOneAiff16(ADXB_OBJ *adxb)
{
    unsigned short *data = (unsigned short *)adxb->ibuf;
    int count;
    int i;
    short *left;
    short *right;
    if (adxb->stat == ADXB_STAT_PREP &&
        ADXPD_GetStat(adxb->xpd) == ADXPD_STAT_STOP) {
        count = adxb_begin_run(adxb);
        left = adxb->dec_pcmbuf + adxb->wr.wpos;
        if (adxb->nch == 2) {
            right = adxb->dec_pcmbuf + adxb->dec_pcmbdist + adxb->wr.wpos;
            for (i = 0; i < count; i++) {
                left[i] = adx_swap16(data[i * 2]);
                right[i] = adx_swap16(data[i * 2 + 1]);
            }
        } else {
            for (i = 0; i < count; i++) {
                left[i] = adx_swap16(data[i]);
            }
        }
        adxb->dec.nsmpl = count;
        adxb->dec.dtlen = adxb->nch * count * PCM16_BYTES;
        adxb->stat = ADXB_STAT_EXEC;
    }
    if (adxb->stat == ADXB_STAT_EXEC) {
        adxb->add_wr(adxb->add_obj, adxb->dec.dtlen, adxb->dec.nsmpl);
        adxb->stat = ADXB_STAT_END;
    }
}

void ADXB_ExecOneAiff(ADXB_OBJ *adxb)
{
    if (adxb->pcm_encoding == ADXB_PCM8) {
        ADXB_ExecOneAu8(adxb);
    } else {
        ADXB_ExecOneAiff16(adxb);
    }
}

// read the WAV header at hdr as ADX_DecodeInfoAu reads an AU one. it takes
// each chunk at the first offset that holds its id. 4-bit data comes out as
// blocks of 4 samples, a 16-bit word for each channel
int ADX_DecodeInfoWav(char *hdr, int size, short *hdrlen, char *enc, char *bps,
                      char *blklen, char *nch, int *sfreq, int *total,
                      int *blksmpl, short *pcm_encoding)
{
    WavFormat *format;
    int bytes;
    int i;
    // @bug memory: each search compares ID_BYTES at every offset below size,
    // so it reads up to 3 bytes past it. the fields after an id found near
    // size are read past it too
    for (i = 0; i < size; i++) {
        if (memcmp(hdr + i, adxb_wav_fmt_id, ID_BYTES) == 0) {
            break;
        }
    }
    if (i == size) {
        return -1;
    }
    if (i % 4 != 0) {
        return -1;
    }
    format = (WavFormat *)(hdr + i + CHUNK_HEADER_BYTES);
    // @bug logic: the test is signed, so a tag from 0x8000 up passes for PCM
    if (format->tag > WAVE_FORMAT_PCM) {
        return -1;
    }
    for (i = 0; i < size; i++) {
        if (memcmp(hdr + i, adxb_wav_data_id, ID_BYTES) == 0) {
            break;
        }
    }
    if (i == size) {
        return -1;
    }
    bytes = *(int *)(hdr + i + ID_BYTES);
    *hdrlen = i + CHUNK_HEADER_BYTES;
    *enc = ADXB_ENC_PCM;
    *sfreq = format->sfreq;
    *nch = format->nch;
    *bps = format->bps;
    *blklen = format->block_align;
    // @bug arithmetic: a block_align whose low byte is 0 faults here, before
    // the test of blklen below refuses it
    *total = bytes / *blklen;
    *blksmpl = 1;
    // @bug logic: a bps of other than 0, 16, 8 or 4 passes, and leaves
    // *pcm_encoding as the decoder's last stream left it
    if (*bps == 16) {
        *pcm_encoding = ADXB_PCM16;
    } else if (*bps == 8) {
        *pcm_encoding = ADXB_PCM8;
    } else if (*bps == 4) {
        *blklen = *nch * PCM16_BYTES;
        *blksmpl = 4;
        // @bug arithmetic: an nch of 0 faults here, before the test for it
        *total = bytes / PCM16_BYTES / *nch;
        *bps = 16;
        *pcm_encoding = ADXB_PCM4;
    }
    if (*bps == 0) {
        return -1;
    }
    if (*blklen == 0) {
        return -1;
    }
    if (*nch <= 0 || *nch > 2) {
        return -1;
    }
    if (*sfreq == 0) {
        return -1;
    }
    return 0;
}

int ADXB_DecodeHeaderWav(ADXB_OBJ *adxb, char *hdr, int size)
{
    short hdrlen;
    adxb->unk_02 = 1;
    if (ADX_DecodeInfoWav(hdr, size, &hdrlen, &adxb->enc, &adxb->bps,
                          &adxb->blklen, &adxb->nch, &adxb->sfreq, &adxb->total,
                          &adxb->blksmpl, &adxb->pcm_encoding) < 0) {
        return 0;
    }
    adxb_begin_pcm(adxb, ADXB_FORMAT_WAV);
    return hdrlen;
}

void ADXB_ExecOneWav16(ADXB_OBJ *adxb)
{
    short *data = (short *)adxb->ibuf;
    int count;
    int i;
    short *left;
    short *right;
    if (adxb->stat == ADXB_STAT_PREP &&
        ADXPD_GetStat(adxb->xpd) == ADXPD_STAT_STOP) {
        count = adxb_begin_run(adxb);
        left = adxb->dec_pcmbuf + adxb->wr.wpos;
        if (adxb->nch == 2) {
            right = adxb->dec_pcmbuf + adxb->dec_pcmbdist + adxb->wr.wpos;
            for (i = 0; i < count; i++) {
                left[i] = data[i * 2];
                right[i] = data[i * 2 + 1];
            }
        } else {
            for (i = 0; i < count; i++) {
                left[i] = data[i];
            }
        }
        adxb->dec.nsmpl = count;
        adxb->dec.dtlen = adxb->nch * count * PCM16_BYTES;
        adxb->stat = ADXB_STAT_EXEC;
    }
    if (adxb->stat == ADXB_STAT_EXEC) {
        adxb->add_wr(adxb->add_obj, adxb->dec.dtlen, adxb->dec.nsmpl);
        adxb->stat = ADXB_STAT_END;
    }
}

// an 8-bit WAV sample's silence
#define WAV8_SILENCE 0x80

void ADXB_ExecOneWav8(ADXB_OBJ *adxb)
{
    unsigned char *data = adxb->ibuf;
    int count;
    int i;
    // @hack type: point left and right at unsigned short instead of short
    unsigned short *left;
    unsigned short *right;
    if (adxb->stat == ADXB_STAT_PREP &&
        ADXPD_GetStat(adxb->xpd) == ADXPD_STAT_STOP) {
        count = adxb_begin_run(adxb);
        left = (unsigned short *)adxb->dec_pcmbuf + adxb->wr.wpos;
        if (adxb->nch == 2) {
            right = (unsigned short *)adxb->dec_pcmbuf + adxb->dec_pcmbdist +
                    adxb->wr.wpos;
            for (i = 0; i < count; i++) {
                left[i] = (data[i * 2] - WAV8_SILENCE) << 8;
                right[i] = (data[i * 2 + 1] - WAV8_SILENCE) << 8;
            }
        } else {
            for (i = 0; i < count; i++) {
                left[i] = (data[i] - WAV8_SILENCE) << 8;
            }
        }
        adxb->dec.nsmpl = count;
        adxb->dec.dtlen = adxb->nch * count;
        adxb->stat = ADXB_STAT_EXEC;
    }
    if (adxb->stat == ADXB_STAT_EXEC) {
        adxb->add_wr(adxb->add_obj, adxb->dec.dtlen, adxb->dec.nsmpl);
        adxb->stat = ADXB_STAT_END;
    }
}

// copy the words of ADXB_PCM4's data as they are, its 4-bit samples never
// unpacked. of two channels, the low bytes of both words come before their
// high bytes
void ADXB_ExecOneWav4(ADXB_OBJ *adxb)
{
    unsigned char *data = adxb->ibuf;
    short *left;
    short *right;
    int count;
    int i;
    if (adxb->stat == ADXB_STAT_PREP &&
        ADXPD_GetStat(adxb->xpd) == ADXPD_STAT_STOP) {
        adxb->get_wr(adxb->get_obj, &adxb->wr.wpos, &adxb->wr.nroom,
                     &adxb->wr.nleft);
        count = adxb->dec_pcmbsize - adxb->wr.wpos;
        if (count > adxb->wr.nroom) {
            count = adxb->wr.nroom;
        }
        if (count > adxb->nblk) {
            count = adxb->nblk;
        }
        left = adxb->dec_pcmbuf + adxb->wr.wpos;
        if (adxb->nch == 2) {
            right = adxb->dec_pcmbuf + adxb->dec_pcmbdist + adxb->wr.wpos;
            for (i = 0; i < count; i++) {
                left[i] = data[i * 4 + 2] << 8 | data[i * 4];
                right[i] = data[i * 4 + 3] << 8 | data[i * 4 + 1];
            }
        } else {
            for (i = 0; i < count; i++) {
                left[i] = data[i * 2 + 1] << 8 | data[i * 2];
            }
        }
        adxb->dec.nsmpl = count;
        adxb->dec.dtlen = adxb->nch * count * PCM16_BYTES;
        adxb->stat = ADXB_STAT_EXEC;
    }
    if (adxb->stat == ADXB_STAT_EXEC) {
        adxb->add_wr(adxb->add_obj, adxb->dec.dtlen, adxb->dec.nsmpl);
        adxb->stat = ADXB_STAT_END;
    }
}

int ADXB_CheckWav(char *hdr)
{
    return memcmp(hdr, RIFF_ID_TEXT, ID_BYTES) == 0 &&
           memcmp(hdr + CHUNK_HEADER_BYTES, WAVE_ID_TEXT, ID_BYTES) == 0;
}

void ADXB_ExecOneWav(ADXB_OBJ *adxb)
{
    if (adxb->pcm_encoding == ADXB_PCM4) {
        ADXB_ExecOneWav4(adxb);
    } else if (adxb->pcm_encoding == ADXB_PCM8) {
        ADXB_ExecOneWav8(adxb);
    } else if (adxb->pcm_encoding == ADXB_PCM16) {
        ADXB_ExecOneWav16(adxb);
    }
}

// the SPSD header's formats: 16-bit, 8-bit, and two of 4-bit
#define SPSD_PCM16 0
#define SPSD_PCM8 1
#define SPSD_PCM4 2
#define SPSD_PCM4_ALT 3

#define SPSD_PARAGRAPH_BYTES 16
#define SPSD_NCH_MASK 3 // the bits of nch that hold the channels less 1

// read the SPSD header at hdr as ADX_DecodeInfoAu reads an AU one. it ignores
// size, and never fails
int ADX_DecodeInfoSpsd(SpsdHeader *hdr, int size, short *hdrlen, char *enc,
                       char *bps, char *blklen, char *nch, int *sfreq,
                       int *total, int *blksmpl, short *pcm_encoding)
{
    *hdrlen = hdr->data_paragraphs * SPSD_PARAGRAPH_BYTES;
    *nch = (hdr->nch & SPSD_NCH_MASK) + 1;
    *sfreq = hdr->sfreq;
    // @bug logic: a format past SPSD_PCM4_ALT leaves *pcm_encoding as the
    // decoder's last stream left it
    // @hack redundant: the stores of *bps, *blklen, *blksmpl and *total,
    // which the stores after the switch replace
    switch (hdr->format) {
    case SPSD_PCM16:
        *bps = 16;
        *blklen = *nch * PCM16_BYTES;
        *blksmpl = 1;
        *total = hdr->data_bytes / PCM16_BYTES;
        *pcm_encoding = ADXB_PCM16;
        break;
    case SPSD_PCM8:
        *bps = 8;
        *blklen = *nch;
        *blksmpl = 1;
        *total = hdr->data_bytes;
        *pcm_encoding = ADXB_PCM8;
        break;
    case SPSD_PCM4:
    case SPSD_PCM4_ALT:
        *bps = 4;
        *blklen = *nch;
        *blksmpl = 2;
        *total = hdr->data_bytes * 2;
        *pcm_encoding = ADXB_PCM4;
        break;
    }
    // all SPSD formats use one 16-bit sample per block here
    *blklen = PCM16_BYTES;
    *blksmpl = 1;
    *total = hdr->data_bytes / PCM16_BYTES;
    *bps = 16;
    *enc = ADXB_ENC_PCM;
    return 0;
}

int ADXB_DecodeHeaderSpsd(ADXB_OBJ *adxb, char *hdr, int size)
{
    short hdrlen;
    adxb->unk_02 = 1;
    if (ADX_DecodeInfoSpsd((SpsdHeader *)hdr, size, &hdrlen, &adxb->enc,
                           &adxb->bps, &adxb->blklen, &adxb->nch, &adxb->sfreq,
                           &adxb->total, &adxb->blksmpl,
                           &adxb->pcm_encoding) < 0) {
        return 0;
    }
    adxb_begin_pcm(adxb, ADXB_FORMAT_SPSD);
    return hdrlen;
}

int ADXB_CheckSpsd(char *hdr)
{
    return memcmp(hdr, SPSD_ID_TEXT, ID_BYTES) == 0;
}
