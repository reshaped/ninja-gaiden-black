// ADXPD kernels for mono, stereo and stereo mixed down to mono

#include <limits.h>
#include "adx/adx_header.h"
#include "adx/adxpd.h"

// the masks of a block's word
#define END_BIT 0x8000
#define SCALE_BITS 0x1fff

#define ADXPD_CLIP(a)                                                          \
    if ((a) > SHRT_MAX || (a) < SHRT_MIN) {                                    \
        if ((a) < SHRT_MIN)                                                    \
            (a) = SHRT_MIN;                                                    \
        else                                                                   \
            (a) = SHRT_MAX;                                                    \
    }

// @hack spelling: copy one byte at a time in place of a single assignment
#define BYTE_COPY(to, from)                                                    \
    do {                                                                       \
        int n;                                                                 \
        for (n = 0; n < (int)sizeof(from); n++)                                \
            ((unsigned char *)&(to))[n] = ((const unsigned char *)&(from))[n]; \
    } while (0)

// each nibble, 0 to 15, read as a signed number from -8 to 7
const int adxpd_nibbles[16] = {
#include "adx/adxpd_decode/adxpd_nibbles.inc"
};

// the same times 65,536, as floats. nothing reads this table or the next two
const float adxpd_nibbles_f[16] = {
#include "adx/adxpd_decode/adxpd_nibbles_f.inc"
};

// high nibble lookup indexed by the full byte
const float adxpd_high_nibbles_f[256] = {
#include "adx/adxpd_decode/adxpd_high_nibbles_f.inc"
};

// low nibble lookup indexed by the full byte
const float adxpd_low_nibbles_f[256] = {
#include "adx/adxpd_decode/adxpd_low_nibbles_f.inc"
};

// nonzero to mix a stereo run's two channels into one. nothing sets it
int adxpd_mix_ste = 0;

int adxpd_decode_mono(unsigned char *ibuf, int nblk, short *obuf, short *dly,
                      short k0, short k1, unsigned short *key,
                      unsigned short mul, unsigned short add)
{
    int d0 = dly[0];
    int d1 = dly[1];
    int i;
    int j;
    unsigned short word;
    unsigned short last_key;
    short scale;
    int byte;
    int sample;
    unsigned char *cursor;
    BYTE_COPY(cursor, ibuf);
    ibuf = cursor;
    for (i = 0; i < nblk; i++) {
        word = adx_swap16(*(unsigned short *)ibuf);
        if (word & END_BIT) {
            return i;
        }
        last_key = *key;
        scale = (short)(((word ^ last_key) & SCALE_BITS) + 1);
        *key = (last_key * mul + add) & ADXPD_KEY_BITS;
        ibuf += sizeof(word);
        for (j = 0; j < ADXPD_BLOCK_SAMPLES / 2; j++) {
            byte = *(signed char *)ibuf;
            ibuf++;
            sample =
                ((k0 * d0 + k1 * d1) >> ADX_COEF_SHIFT) + (byte >> 4) * scale;
            ADXPD_CLIP(sample);
            d1 = d0;
            d0 = sample;
            *obuf++ = (short)sample;
            sample = ((k0 * d0 + k1 * d1) >> ADX_COEF_SHIFT) +
                     adxpd_nibbles[byte & 0xf] * scale;
            ADXPD_CLIP(sample);
            d1 = d0;
            d0 = sample;
            *obuf++ = (short)sample;
        }
    }
    dly[0] = (short)d0;
    dly[1] = (short)d1;
    return nblk;
}

#define MIX_TENTHS 7 // the gain on the two channels' sum, in tenths

// write the two channels' mix to both outputs
int adxpd_decode_stereo_mixed(unsigned char *ibuf, int nblk, short *obufl,
                              short *dlyl, short *obufr, short *dlyr, short k0,
                              short k1, unsigned short *key, unsigned short mul,
                              unsigned short add)
{
    int l0;
    int l1;
    int r0;
    int r1;
    int pairs;
    int i;
    unsigned char *p;
    int j;
    int scale;
    unsigned short word;
    unsigned short last_key;
    short lscale;
    short rscale;
    int lbyte;
    int rbyte;
    int l;
    int r;
    int sample;
    int lhigh;
    int rhigh;
    int llow;
    int rlow;
    p = ibuf;
    l0 = dlyl[0];
    l1 = dlyl[1];
    r0 = dlyr[0];
    r1 = dlyr[1];
    pairs = nblk / 2;
    for (i = 0; i < pairs; i++) {
        word = adx_swap16(*(unsigned short *)p);
        if (word & END_BIT) {
            return i * 2;
        }
        last_key = *key;
        lscale = (short)(((word ^ last_key) & SCALE_BITS) + 1);
        *key = (last_key * mul + add) & ADXPD_KEY_BITS;
        word = adx_swap16(*(unsigned short *)(p + ADXPD_BLOCK_BYTES));
        if (word & END_BIT) {
            return i * 2;
        }
        last_key = *key;
        rscale = (short)(((word ^ last_key) & SCALE_BITS) + 1);
        *key = (last_key * mul + add) & ADXPD_KEY_BITS;
        scale = lscale;
        p += sizeof(word);
        for (j = 0; j < ADXPD_BLOCK_SAMPLES / 2; j++) {
            lbyte = *(signed char *)p;
            rbyte = *(signed char *)(p + ADXPD_BLOCK_BYTES);
            lhigh = lbyte >> 4;
            rhigh = rbyte >> 4;
            p++;
            l = ((k0 * l0 + k1 * l1) >> ADX_COEF_SHIFT) + lhigh * scale;
            ADXPD_CLIP(l);
            l1 = l0;
            BYTE_COPY(l0, l);
            r = ((k0 * r0 + k1 * r1) >> ADX_COEF_SHIFT) + rhigh * rscale;
            ADXPD_CLIP(r);
            r1 = r0;
            BYTE_COPY(r0, r);
            sample = (l0 + r0) * MIX_TENTHS / 10;
            ADXPD_CLIP(sample);
            // @hack spelling: at each nibble, store the right output first and
            // step both pointers after, instead of *obufl++ = then *obufr++ =
            *obufr = (short)sample;
            *obufl = (short)sample;
            obufl++;
            obufr++;
            llow = adxpd_nibbles[lbyte & 0xf];
            rlow = adxpd_nibbles[rbyte & 0xf];
            l = ((k0 * l0 + k1 * l1) >> ADX_COEF_SHIFT) + llow * scale;
            ADXPD_CLIP(l);
            l1 = l0;
            BYTE_COPY(l0, l);
            r = ((k0 * r0 + k1 * r1) >> ADX_COEF_SHIFT) + rlow * rscale;
            ADXPD_CLIP(r);
            r1 = r0;
            r0 = r;
            sample = (l0 + r0) * MIX_TENTHS / 10;
            ADXPD_CLIP(sample);
            *obufr = (short)sample;
            *obufl = (short)sample;
            obufl++;
            obufr++;
        }
        p += ADXPD_BLOCK_BYTES;
    }
    dlyl[0] = (short)l0;
    dlyl[1] = (short)l1;
    dlyr[0] = (short)r0;
    dlyr[1] = (short)r1;
    return nblk;
}

int adxpd_decode_stereo_split(unsigned char *ibuf, int nblk, short *obufl,
                              short *dlyl, short *obufr, short *dlyr, short k0,
                              short k1, unsigned short *key, unsigned short mul,
                              unsigned short add)
{
    int l0;
    int l1;
    int r0;
    int r1;
    int pairs;
    int i;
    unsigned char *p;
    int j;
    unsigned short word;
    unsigned short last_key;
    short lscale;
    short rscale;
    int lbyte;
    int rbyte;
    int l;
    int r;
    int lhigh;
    int rhigh;
    int llow;
    int rlow;
    p = ibuf;
    l0 = dlyl[0];
    l1 = dlyl[1];
    r0 = dlyr[0];
    r1 = dlyr[1];
    pairs = nblk / 2;
    for (i = 0; i < pairs; i++) {
        word = adx_swap16(*(unsigned short *)p);
        if (word & END_BIT) {
            return i * 2;
        }
        last_key = *key;
        lscale = (short)(((word ^ last_key) & SCALE_BITS) + 1);
        *key = (last_key * mul + add) & ADXPD_KEY_BITS;
        word = adx_swap16(*(unsigned short *)(p + ADXPD_BLOCK_BYTES));
        if (word & END_BIT) {
            return i * 2;
        }
        last_key = *key;
        rscale = (short)(((word ^ last_key) & SCALE_BITS) + 1);
        *key = (last_key * mul + add) & ADXPD_KEY_BITS;
        p += sizeof(word);
        for (j = 0; j < ADXPD_BLOCK_SAMPLES / 2; j++) {
            lbyte = *(signed char *)p;
            rbyte = *(signed char *)(p + ADXPD_BLOCK_BYTES);
            lhigh = lbyte >> 4;
            rhigh = rbyte >> 4;
            p++;
            l = ((k0 * l0 + k1 * l1) >> ADX_COEF_SHIFT) + lhigh * lscale;
            ADXPD_CLIP(l);
            l1 = l0;
            BYTE_COPY(l0, l);
            r = ((k0 * r0 + k1 * r1) >> ADX_COEF_SHIFT) + rhigh * rscale;
            ADXPD_CLIP(r);
            r1 = r0;
            BYTE_COPY(r0, r);
            *obufl++ = (short)l0;
            *obufr++ = (short)r;
            llow = adxpd_nibbles[lbyte & 0xf];
            rlow = adxpd_nibbles[rbyte & 0xf];
            l = ((k0 * l0 + k1 * l1) >> ADX_COEF_SHIFT) + llow * lscale;
            ADXPD_CLIP(l);
            l1 = l0;
            BYTE_COPY(l0, l);
            r = ((k0 * r0 + k1 * r1) >> ADX_COEF_SHIFT) + rlow * rscale;
            ADXPD_CLIP(r);
            r1 = r0;
            r0 = r;
            *obufl++ = (short)l0;
            *obufr++ = (short)r;
        }
        p += ADXPD_BLOCK_BYTES;
    }
    dlyl[0] = (short)l0;
    dlyl[1] = (short)l1;
    dlyr[0] = (short)r0;
    dlyr[1] = (short)r1;
    return nblk;
}

int adxpd_decode_stereo(unsigned char *ibuf, int nblk, short *obufl,
                        short *dlyl, short *obufr, short *dlyr, short k0,
                        short k1, unsigned short *key, unsigned short mul,
                        unsigned short add)
{
    if (adxpd_mix_ste == 0) {
        return adxpd_decode_stereo_split(ibuf, nblk, obufl, dlyl, obufr, dlyr,
                                         k0, k1, key, mul, add);
    }
    return adxpd_decode_stereo_mixed(ibuf, nblk, obufl, dlyl, obufr, dlyr, k0,
                                     k1, key, mul, add);
}
