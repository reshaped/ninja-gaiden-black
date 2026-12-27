// ADXENC predicts each channel independently and writes the header, compressed
// blocks and end marker to the output joint

#include <cri_adxt.h>
#include <limits.h>
#include <sj.h>
#include <stddef.h>
#include <string.h>
#include "adx/adx_header.h"
#include "adx/adxenc.h"
#include "adx/sj.h"
#include "adx/adxenc/text.inc"
#include "adx/adxenc/values.inc"

#define ADXENC_ABS(a) ((a) < 0 ? -(a) : (a))
#define ADXENC_CLIP(a)                                                         \
    ((a) >= SHRT_MIN ? ((a) > SHRT_MAX ? SHRT_MAX : (a)) : SHRT_MIN)
#define ADXENC_MAX(a, b) ((a) > (b) ? (a) : (b))
#define ADXENC_MIN(a, b) ((a) < (b) ? (a) : (b))

// a code is a residual in steps of the block's scale, CODE_BITS bits signed
#define CODE_BITS 4
#define CODE_MIN (-8)
#define CODE_MAX 7
// quantization step for residuals scaled to SHRT_MAX. add or subtract half a
// step to round to the nearest code
#define CODE_STEP (SHRT_MAX / CODE_MAX)
#define HALF_STEP (CODE_STEP / 2)

int adxenc_put_be(void *values, int width, int count, SJ_OBJ *sj);

// rebuild the predictor's next sample as a decoder does: its prediction from
// the last two, plus difference
static void adxenc_predictor_rebuild(AdxencPredictor *predictor,
                                     short difference)
{
    int value;
    if (predictor == 0) {
        return;
    }
    value = ((predictor->coef0 * predictor->hist1 +
              predictor->coef1 * predictor->hist2) >>
             ADX_COEF_SHIFT) +
            difference;
    value = ADXENC_MIN(ADXENC_MAX(value, SHRT_MIN), SHRT_MAX);
    predictor->hist2 = predictor->hist1;
    predictor->hist1 = (short)value;
}
static void adxenc_predictor_set_hist(AdxencPredictor *predictor, short hist1,
                                      short hist2)
{
    predictor->hist1 = hist1;
    predictor->hist2 = hist2;
}
static void adxenc_channel_set_hist(AdxencChannel *ch, short hist1, short hist2)
{
    ch->hist1 = hist1;
    ch->hist2 = hist2;
}
static void adxenc_predictor_get_hist(AdxencPredictor *predictor, short *hist1,
                                      short *hist2)
{
    *hist1 = predictor->hist1;
    *hist2 = predictor->hist2;
}
// copy size bytes to the data line and return size. if the free line has no
// single chunk large enough, write nothing and return zero. the 16-bit copy
// length requires size below 65536
static int adxenc_put_data(SJ_OBJ *sj, void *data, int size)
{
    SJCK chunk;
    sj->vtbl->GetChunk(sj, SJ_LIN_FREE, size, &chunk);
    if (chunk.len < size) {
        sj->vtbl->UngetChunk(sj, SJ_LIN_FREE, &chunk);
        return 0;
    }
    memcpy(chunk.data, data, (unsigned short)size);
    sj->vtbl->PutChunk(sj, SJ_LIN_DATA, &chunk);
    return size;
}
static int adxenc_put8(SJ_OBJ *sj, unsigned char value)
{
    return adxenc_put_data(sj, &value, 1);
}
static __forceinline int adxenc_put16(SJ_OBJ *sj, unsigned short value)
{
    return adxenc_put_be(&value, 2, 1, sj);
}
static __forceinline int adxenc_put_span(SJCK *chunk, SJ_OBJ *sj, void *data,
                                         int size)
{
    sj->vtbl->GetChunk(sj, SJ_LIN_FREE, size, chunk);
    if (chunk->len < size) {
        sj->vtbl->UngetChunk(sj, SJ_LIN_FREE, chunk);
        return 0;
    }
    memcpy(chunk->data, data, (unsigned short)size);
    sj->vtbl->PutChunk(sj, SJ_LIN_DATA, chunk);
    return size;
}
static void adxenc_predictor_set_coef(AdxencPredictor *predictor, short k0,
                                      short k1)
{
    predictor->coef0 = k0;
    predictor->coef1 = k1;
}
// set predictor coefficients for a cutoff of cof Hz and sample rate sfreq
static void adxenc_set_filter(AdxencChannel *ch, short cof, int sfreq)
{
    short k0, k1;
    ADX_GetCoefficient(cof, sfreq, &k0, &k1);
    ch->coef0 = k0;
    ch->coef1 = k1;
    adxenc_predictor_set_coef(ch->predictor, k0, k1);
}

// the library's version text. nothing reads adxenc_build
const char adxenc_build_text[] = ADXENC_BUILD_TEXT;
const char *adxenc_build = adxenc_build_text;

// maximum scale per block
int adxenc_max_scale = MAX_SCALE_INITIAL;

// copyright marker at the end of every encoded header
char *adxenc_copyright = HEADER_MARK_TEXT;

// 1 while ADXENC is set up. nothing reads it
int adxenc_initialized = 0;

// @hack type: adxenc_init_cnt is volatile instead of a plain int
volatile int adxenc_init_cnt = 0;

AdxencChannel adxenc_channels[ADXENC_CHANNEL_MAX];
Adxenc adxenc_obj[ADXENC_OBJ_MAX];
AdxencPredictor adxenc_predictors[ADXENC_PREDICTOR_MAX];

// append count big-endian values to the data line. return count or write
// nothing and return zero if they cannot fit in one chunk. widths other than 1,
// 2 or 4 bytes hang
int adxenc_put_be(void *values, int width, int count, SJ_OBJ *sj)
{
    SJCK chunk;
    int size = width * count;
    int i;
    sj->vtbl->GetChunk(sj, SJ_LIN_FREE, size, &chunk);
    if (chunk.len < size) {
        sj->vtbl->UngetChunk(sj, SJ_LIN_FREE, &chunk);
        return 0;
    }
    if (width == 4) {
        int *from = (int *)values;
        int *to = (int *)chunk.data;
        for (i = 0; i < count; i++) {
            *to++ = adx_swap32(*from++);
        }
    } else if (width == 2) {
        unsigned short *from = (unsigned short *)values;
        unsigned short *to = (unsigned short *)chunk.data;
        for (i = 0; i < count; i++) {
            *to++ = adx_swap16(*from++);
        }
    } else if (width == 1) {
        memcpy(chunk.data, values, (unsigned short)count);
    } else {
        for (;;)
            ;
    }
    sj->vtbl->PutChunk(sj, SJ_LIN_DATA, &chunk);
    return count;
}

// return a free predictor, or null when none is free
AdxencPredictor *adxenc_alloc_predictor(void)
{
    AdxencPredictor *predictor;
    int i;
    for (i = 0; i < ADXENC_PREDICTOR_MAX; i++) {
        predictor = &adxenc_predictors[i];
        if (predictor->used == 0) {
            break;
        }
    }
    if (i >= ADXENC_PREDICTOR_MAX) {
        return 0;
    }
    // @bug logic: no channel marks its predictor busy. concurrent encoders
    // share the first predictor and use the coefficients from the most recently
    // written header
    return predictor;
}

// return a free channel with a predictor, or null when none is free
AdxencChannel *adxenc_alloc_channel(int block_samples)
{
    AdxencPredictor *predictor = adxenc_alloc_predictor();
    AdxencChannel *ch;
    int i;
    if (predictor != 0) {
        for (i = 0; i < ADXENC_CHANNEL_MAX; i++) {
            ch = &adxenc_channels[i];
            if (ch->used == 0) {
                break;
            }
        }
        // @hack spelling: store block_samples and predictor before the if
        // instead of inside it
        ch->block_samples = block_samples;
        ch->predictor = predictor;
        if (i < ADXENC_CHANNEL_MAX) {
            ch->used = 1;
            return ch;
        }
    }
    return 0;
}

// keep sample's residual as residual[index], raise peak to it, and make sample
// the latest. index 0 starts a new block
void adxenc_predict(AdxencChannel *ch, int index, short sample)
{
    int value;
    short residual;
    int i;
    if (index == 0) {
        for (i = 0; i < ch->block_samples; i++) {
            ch->residual[i] = 0;
        }
        ch->peak = 0;
    }
    // @hack redundant: adxenc_set_filter already dereferenced ch
    if (ch == 0) {
        return;
    }
    value = sample - (ch->coef1 * ch->hist2 >> ADX_COEF_SHIFT) -
            (ch->coef0 * ch->hist1 >> ADX_COEF_SHIFT);
    residual = (short)ADXENC_CLIP(value);
    ch->residual[index] = residual;
    if (ADXENC_ABS(residual) > ch->peak) {
        ch->peak = ADXENC_ABS(residual);
    }
    ch->hist2 = ch->hist1;
    ch->hist1 = sample;
}

// set the block's scale so that the peak takes at most CODE_MAX steps, and
// the factor that scales the peak to SHRT_MAX
void adxenc_set_scale(AdxencChannel *ch)
{
    int peak = ch->peak;
    ch->scale =
        ADXENC_MAX(ADXENC_MIN((peak - 1) / CODE_MAX + 1, adxenc_max_scale), 1);
    if (peak == 0) {
        ch->factor = SHRT_MAX;
    } else {
        ch->factor = (double)SHRT_MAX / peak;
    }
}

// copy count samples per channel and return the last channel's sample count. if
// any input is short, copy nothing and return zero. position is unused
int adxenc_read_input(Adxenc *enc, int position, int count, short **buffers)
{
    SJ_OBJ **in = enc->sji;
    SJCK chunk;
    int read = 0;
    int i;
    for (i = 0; i < enc->channels; i++) {
        read = in[i]->vtbl->GetNumData(in[i], SJ_LIN_DATA) / sizeof(short);
        if (read < count) {
            return 0;
        }
    }
    for (i = 0; i < enc->channels; i++) {
        // @bug memory: each request asks for count samples. if the ring wraps,
        // the second chunk can exceed the space left in buffers[i], losing
        // samples beyond count
        for (read = 0; read < count;) {
            in[i]->vtbl->GetChunk(in[i], SJ_LIN_DATA, count * sizeof(short),
                                  &chunk);
            memcpy(buffers[i] + read, chunk.data, chunk.len);
            // @hack type: cut the count to a short before adding it to read,
            // instead of adding the int
            read += (short)(chunk.len / sizeof(short));
            in[i]->vtbl->PutChunk(in[i], SJ_LIN_FREE, &chunk);
        }
    }
    return read;
}

// code the channel's block, and return 0. a first pass finds the scale. the
// second takes each residual from the samples a decoder will have rebuilt
int adxenc_analyze(Adxenc *enc, int channel)
{
    AdxencChannel *ch = enc->ch[channel];
    AdxencPredictor *predictor = ch->predictor;
    int i;
    short sample;
    short hist1;
    short hist2;
    int value;
    int nibble;
    int product;
    int difference;
    AdxencPredictor *current;
    adxenc_channel_set_hist(ch, enc->hist1[channel], enc->hist2[channel]);
    for (i = 0; i < enc->block_samples; i++) {
        adxenc_predict(ch, i, enc->pcm[channel][i]);
    }
    adxenc_set_scale(ch);
    adxenc_predictor_set_hist(ch->predictor, enc->hist1[channel],
                              enc->hist2[channel]);
    for (i = 0; i < enc->block_samples; i++) {
        sample = enc->pcm[channel][i];
        adxenc_predictor_get_hist(predictor, &hist1, &hist2);
        adxenc_channel_set_hist(ch, hist1, hist2);
        adxenc_predict(ch, i, sample);
        // @hack type: cast the ADXENC_CLIP result to short instead of using
        // it directly
        value = (short)ADXENC_CLIP((int)(ch->residual[i] * ch->factor));
        nibble =
            (value < 0 ? value - HALF_STEP : value + HALF_STEP) / CODE_STEP;
        nibble = ADXENC_MIN(ADXENC_MAX(CODE_MIN, nibble), CODE_MAX);
        ch->nibbles[i] = (signed char)nibble;
        product = ch->scale * nibble;
        if (product >= SHRT_MIN && product > SHRT_MAX) {
            difference = SHRT_MAX;
            current = ch->predictor;
        } else if (product < SHRT_MIN) {
            difference = SHRT_MIN;
            current = ch->predictor;
        } else {
            difference = product;
            current = ch->predictor;
        }
        adxenc_predictor_rebuild(current, (short)difference);
    }
    return 0;
}

// pack the codes of the channel's block into its bytes, high nibble first
void adxenc_quantize(Adxenc *enc, int channel)
{
    short *residual = enc->residual[channel];
    short *scaled = enc->scaled[channel];
    short *decoded = enc->decoded[channel];
    unsigned char *data = enc->data[channel];
    int byte = -1;
    // @hack type: declare sample_in_byte as unsigned short instead of int. the
    // shift takes its low byte
    unsigned short sample_in_byte = 0;
    int per_byte = CHAR_BIT / enc->bits;
    AdxencChannel *ch = enc->ch[channel];
    int i;
    int value;
    int nibble;
    unsigned char code;
    short r;
    for (i = 0; i < enc->block_samples; i++) {
        // @hack redundant: adxenc_set_filter already dereferenced ch
        r = ch == 0 ? 0 : ch->residual[i];
        residual[i] = r;
        value = (int)(r * ch->factor);
        value = ADXENC_CLIP(value);
        scaled[i] = (short)value;
        nibble =
            (scaled[i] < 0 ? value - HALF_STEP : value + HALF_STEP) / CODE_STEP;
        nibble = ADXENC_MIN(ADXENC_MAX(CODE_MIN, nibble), CODE_MAX);
        value = (int)(ch->scale * nibble * ch->factor);
        decoded[i] = (short)ADXENC_CLIP(value);
        if (i % per_byte == 0) {
            data[++byte] = 0;
            sample_in_byte = 1;
        }
        code =
            (unsigned char)((unsigned int)nibble << (CHAR_BIT - enc->bits)) >>
            (CHAR_BIT - enc->bits);
        data[byte] |=
            code << ((per_byte - (unsigned char)sample_in_byte) * enc->bits);
        sample_in_byte++;
    }
}

// encode one block per channel, padding the final block with zeros. return
// samples per block or zero for insufficient or exhausted input
int adxenc_encode_block(Adxenc *enc)
{
    short *buffers[ADXENC_MAX_NCH];
    int count;
    int i;
    AdxencChannel *ch;
    AdxencPredictor *predictor;
    short hist1;
    short hist2;
    buffers[0] = enc->pcm[0];
    buffers[1] = enc->pcm[1];
    count = ADXENC_MIN(enc->block_samples, enc->total - enc->position);
    if (adxenc_read_input(enc, enc->position, count, buffers) == 0) {
        return 0;
    }
    if (count < enc->block_samples) {
        for (i = 0; i < enc->channels; i++) {
            // @hack redundant: a test of buffers[i], which is never null
            if (buffers[i] != 0) {
                memset(buffers[i] + count, 0,
                       (enc->block_samples - count) * sizeof(short));
            }
        }
    }
    enc->position += enc->block_samples;
    for (i = 0; i < enc->channels; i++) {
        adxenc_analyze(enc, i);
        ch = enc->ch[i];
        predictor = ch->predictor;
        enc->scale[i] = ch->scale;
        enc->factor[i] = ch->factor;
        adxenc_predictor_get_hist(predictor, &hist1, &hist2);
        enc->hist1[i] = hist1;
        enc->hist2[i] = hist2;
        adxenc_quantize(enc, i);
    }
    return enc->block_samples;
}

// put each channel's block on the output, and return their bytes. a block
// whose codes are all 0 gets a word of 0, unscrambled
int adxenc_write_block(Adxenc *enc)
{
    SJ_OBJ *sj = enc->sjo;
    int written;
    int i;
    short word;
    unsigned short key;
    unsigned char c;
    for (i = 0, written = 0; i < enc->channels; i++) {
        int *block = (int *)enc->data[i];
        key = enc->key;
        word = (short)((enc->scale[i] - 1) ^ key);
        enc->key = (enc->key_mul * key + enc->key_add) & ADXPD_KEY_BITS;
        if (block[0] == 0 && block[1] == 0 && block[2] == 0 && block[3] == 0) {
            word = 0;
        }
        c = (unsigned char)(word >> 8);
        adxenc_put_data(sj, &c, 1);
        c = (unsigned char)word;
        adxenc_put_data(sj, &c, 1);
        // @bug logic: nothing tests the put's result. codes that the free line
        // can't take in one chunk are left out, but written counts them
        adxenc_put_data(sj, block, sizeof(enc->data[i]));
        written += ADXPD_BLOCK_BYTES;
    }
    return written;
}

// code blocks while the output has room and samples are left, and return the
// bytes written
int adxenc_encode(Adxenc *enc)
{
    SJ_OBJ *sj = enc->sjo;
    int written = 0;
    while (sj->vtbl->GetNumData(sj, SJ_LIN_FREE) / ADXPD_BLOCK_BYTES /
               enc->channels >
           0) {
        if (adxenc_encode_block(enc) == 0) {
            break;
        }
        written += adxenc_write_block(enc);
        if (enc->position >= enc->total) {
            break;
        }
    }
    return written;
}

// a stream with loops pads its end block to a sector's end
#define SECTOR_BYTES 0x800

// append ADX_END_MARK, a count and that many zero bytes. return the byte count
// or write nothing and return zero if there is insufficient room
int adxenc_write_end(Adxenc *enc)
{
    SJ_OBJ *sj = enc->sjo;
    int written = enc->written;
    int size;
    int padding;
    if (enc->loops <= 0) {
        size = enc->block_size;
    } else {
        size = (enc->block_size + written + SECTOR_BYTES - 1) / SECTOR_BYTES *
                   SECTOR_BYTES -
               written;
    }
    padding = size - ADX_PREFIX_LEN;
    if (sj->vtbl->GetNumData(sj, SJ_LIN_FREE) < size) {
        return 0;
    }
    adxenc_put16(sj, ADX_END_MARK);
    adxenc_put16(sj, (unsigned short)padding);
    while (padding-- > 0) {
        adxenc_put8(sj, 0);
    }
    return size;
}

// the bytes after the prefix through the starting samples, and of the loops'
// lead-in and count
#define FORMAT_BYTES 0x1c
#define LOOP_COUNT_BYTES 4
// each loop's type
#define LOOP_TYPE 1
// the CINF block's id, the bytes of an AINF or CINF block's id and size,
// and the bytes of an AINF block after them
#define CINF_ID ('C' << 24 | 'I' << 16 | 'N' << 8 | 'F')
#define INFO_HEADER_BYTES 8
#define AINF_BYTES 0x18

// write the header to sj, padding with zeros up to the final adxenc_copyright.
// return the header size in bytes. if the free line lacks a single chunk large
// enough, return zero without writing. a later write failure returns zero and
// leaves earlier writes in place
int adxenc_write_header(Adxenc *enc, SJ_OBJ *sj)
{
    // @hack type: keep the CINF size in a union with the chunk for byte puts
    // and read it back, instead of using size alone
    union {
        SJCK chunk;
        int size;
    } scratch;
    SJCK cinf;
    SJCK copyright;
    SJCK room_chunk;
    // @hack type: the 32-bit values passed to adxenc_put_be and the CINF data
    // pointer share a union
    union {
        unsigned int value;
        void *data;
    } arg;
    int length = strlen(adxenc_copyright);
    int position;
    int room;
    int end;
    int i;

#define HEADER_BYTE(byte_value)                                                \
    {                                                                          \
        unsigned char data = (byte_value);                                     \
        int len = 1;                                                           \
        sj->vtbl->GetChunk(sj, SJ_LIN_FREE, len, &scratch.chunk);              \
        if (scratch.chunk.len < len) {                                         \
            sj->vtbl->UngetChunk(sj, SJ_LIN_FREE, &scratch.chunk);             \
            goto fail;                                                         \
        }                                                                      \
        memcpy(scratch.chunk.data, &data, len);                                \
        sj->vtbl->PutChunk(sj, SJ_LIN_DATA, &scratch.chunk);                   \
    }

    sj->vtbl->GetChunk(sj, SJ_LIN_FREE, INT_MAX, &room_chunk);
    room = room_chunk.len;
    sj->vtbl->UngetChunk(sj, SJ_LIN_FREE, &room_chunk);
    if (room < enc->header_size + ADX_PREFIX_LEN) {
        return 0;
    }
    if (adxenc_put16(sj, ADX_MARK) != 1) {
        goto fail;
    }
    if (adxenc_put16(sj, enc->header_size) != 1) {
        goto fail;
    }
    HEADER_BYTE(enc->encoding);
    HEADER_BYTE(enc->block_size);
    HEADER_BYTE(enc->bits);
    HEADER_BYTE(enc->channels);
    arg.value = enc->rate;
    if (adxenc_put_be(&arg.value, 4, 1, sj) != 1) {
        goto fail;
    }
    arg.value = enc->samples;
    if (adxenc_put_be(&arg.value, 4, 1, sj) != 1) {
        goto fail;
    }
    if (adxenc_put16(sj, enc->cutoff) != 1) {
        goto fail;
    }
    HEADER_BYTE(ADX_IDLY_VERSION);
    HEADER_BYTE(enc->key != 0 ? ADX_KEYS_OWN : 0);
    // 4 bytes nothing reads
    arg.value = 0;
    if (adxenc_put_be(&arg.value, 4, 1, sj) != 1) {
        goto fail;
    }
    if (adxenc_put16(sj, enc->start_hist1[0]) != 1) {
        goto fail;
    }
    if (adxenc_put16(sj, enc->start_hist2[0]) != 1) {
        goto fail;
    }
    if (adxenc_put16(sj, enc->start_hist1[1]) != 1) {
        goto fail;
    }
    if (adxenc_put16(sj, enc->start_hist2[1]) != 1) {
        goto fail;
    }
#undef HEADER_BYTE

    position = FORMAT_BYTES;
    if (enc->loops > 0) {
        if (adxenc_put16(sj, enc->insert_samples) != 1) {
            goto fail;
        }
        if (adxenc_put16(sj, enc->loops) != 1) {
            goto fail;
        }
        position = FORMAT_BYTES + LOOP_COUNT_BYTES;
        for (i = 0; i < enc->loops; i++) {
            if (adxenc_put16(sj, i) != 1) {
                goto fail;
            }
            if (adxenc_put16(sj, LOOP_TYPE) != 1) {
                goto fail;
            }
            arg.value = enc->loop_start;
            if (adxenc_put_be(&arg.value, 4, 1, sj) != 1) {
                goto fail;
            }
            arg.value = enc->loop_start_byte;
            if (adxenc_put_be(&arg.value, 4, 1, sj) != 1) {
                goto fail;
            }
            arg.value = enc->loop_end;
            if (adxenc_put_be(&arg.value, 4, 1, sj) != 1) {
                goto fail;
            }
            arg.value = enc->loop_end_byte;
            if (adxenc_put_be(&arg.value, 4, 1, sj) != 1) {
                goto fail;
            }
            position += ADX_LOOP_LEN;
        }
    }
    if (enc->ainf == 1) {
        // without loops, the header stores zero for both the lead-in and loop
        // count
        if (enc->loops == 0) {
            arg.value = 0;
            if (adxenc_put_be(&arg.value, 4, 1, sj) != 1) {
                goto fail;
            }
            position += LOOP_COUNT_BYTES;
        }
        arg.value = ADX_AINF_ID;
        if (adxenc_put_be(&arg.value, 4, 1, sj) != 1) {
            goto fail;
        }
        arg.value = AINF_BYTES;
        if (adxenc_put_be(&arg.value, 4, 1, sj) != 1) {
            goto fail;
        }
        position += INFO_HEADER_BYTES;
        sj->vtbl->GetChunk(sj, SJ_LIN_FREE, sizeof(enc->ainf_id),
                           &scratch.chunk);
        if (scratch.chunk.len < (int)sizeof(enc->ainf_id)) {
            sj->vtbl->UngetChunk(sj, SJ_LIN_FREE, &scratch.chunk);
            goto fail;
        }
        memcpy(scratch.chunk.data, enc->ainf_id, sizeof(enc->ainf_id));
        sj->vtbl->PutChunk(sj, SJ_LIN_DATA, &scratch.chunk);
        if (adxenc_put16(sj, enc->volume) != 1) {
            goto fail;
        }
        // a word nothing reads
        if (adxenc_put16(sj, 0) != 1) {
            goto fail;
        }
        if (adxenc_put16(sj, enc->pan[0]) != 1) {
            goto fail;
        }
        if (adxenc_put16(sj, enc->pan[1]) != 1) {
            goto fail;
        }
        {
            unsigned char payload = AINF_BYTES;
            unsigned char consumed;
            int n;
            for (n = 0; n < sizeof(payload); n++) {
                (&consumed)[n] = (&payload)[n];
            }
            position += consumed;
        }
    }
    if (enc->cinf == 1) {
        if (enc->loops == 0) {
            arg.value = 0;
            if (adxenc_put_be(&arg.value, 4, 1, sj) != 1) {
                goto fail;
            }
            position += LOOP_COUNT_BYTES;
        }
        arg.value = CINF_ID;
        if (adxenc_put_be(&arg.value, 4, 1, sj) != 1) {
            goto fail;
        }
        arg.value = enc->cinf_size;
        if (adxenc_put_be(&arg.value, 4, 1, sj) != 1) {
            goto fail;
        }
        position += INFO_HEADER_BYTES;
        {
            int size = enc->cinf_size;
            int written;
            scratch.size = size;
            if (size != 0 && (arg.data = enc->cinf_data) != 0) {
                sj->vtbl->GetChunk(sj, SJ_LIN_FREE, size, &cinf);
                if (cinf.len < size) {
                    sj->vtbl->UngetChunk(sj, SJ_LIN_FREE, &cinf);
                    written = 0;
                } else {
                    memcpy(cinf.data, arg.data, (unsigned short)size);
                    sj->vtbl->PutChunk(sj, SJ_LIN_DATA, &cinf);
                    written = scratch.size;
                }
                if (written != enc->cinf_size) {
                    goto fail;
                }
                position += enc->cinf_size;
            }
        }
    }
    end = enc->header_size - length;
    // @hack spelling: write out the put of a zero instead of calling
    // adxenc_put8
    for (; position < end; position++) {
        int len = 1;
        sj->vtbl->GetChunk(sj, SJ_LIN_FREE, len, &scratch.chunk);
        if (scratch.chunk.len < len) {
            sj->vtbl->UngetChunk(sj, SJ_LIN_FREE, &scratch.chunk);
            goto fail;
        }
        {
            unsigned char zero = 0;
            memcpy(scratch.chunk.data, &zero, len);
        }
        sj->vtbl->PutChunk(sj, SJ_LIN_DATA, &scratch.chunk);
    }
    if (adxenc_put_span(&copyright, sj, adxenc_copyright, length) != length) {
        goto fail;
    }
    return position + length + ADX_PREFIX_LEN;

fail:
    return 0;
}

void ADXENC_Init(void)
{
    if (adxenc_init_cnt == 0) {
        adxenc_initialized++;
        memset(adxenc_obj, 0, sizeof(adxenc_obj));
    }
    adxenc_init_cnt++;
}

void ADXENC_Finish(void)
{
    if (--adxenc_init_cnt == 0) {
        adxenc_initialized--;
        memset(adxenc_obj, 0, sizeof(adxenc_obj));
    }
}

// the encoding, the rate and the cutoff a new encoder writes
#define ADX_ENCODING 3
#define DEF_SFREQ 44100
#define DEF_COF 500
// the whole header is a multiple of this many bytes
#define HEADER_ALIGN 4

Adxenc *ADXENC_Create(int nch, SJ_OBJ **sji, SJ_OBJ *sjo)
{
    Adxenc *enc;
    int i;
    for (i = 0; i < ADXENC_OBJ_MAX; i++) {
        if (adxenc_obj[i].used == 0) {
            break;
        }
    }
    if (i == ADXENC_OBJ_MAX) {
        return 0;
    }
    enc = &adxenc_obj[i];
    enc->num_sj = (char)nch;
    for (i = 0; i < nch; i++) {
        enc->sji[i] = sji[i];
    }
    enc->sjo = sjo;
    enc->stat = ADXENC_STAT_STOP;
    enc->unk_28 = 0;
    enc->written = 0;
    enc->position = 0;
    enc->unk_34 = ADX_ENDLESS;
    enc->header_size = ADX_CalcHdrInfoLen(0, 0, ADX_PREFIX_LEN, HEADER_ALIGN);
    enc->encoding = ADX_ENCODING;
    enc->channels = nch;
    enc->rate = DEF_SFREQ;
    enc->bits = CODE_BITS;
    enc->block_size = ADXPD_BLOCK_BYTES;
    enc->block_samples = ADXPD_BLOCK_SAMPLES;
    enc->samples = ADX_ENDLESS;
    enc->cutoff = DEF_COF;
    enc->insert_samples = 0;
    enc->loops = 0;
    enc->loop_start = 0;
    enc->loop_start_byte = 0;
    enc->loop_end = 0;
    enc->loop_end_byte = 0;
    enc->unk_38 = 0;
    enc->total = 0;
    enc->unk_40 = ADX_ENDLESS;
    // @bug memory: a null channel is kept, and adxenc_set_filter then writes
    // through it. channels run out only once ADXENC_Init or ADXENC_Finish has
    // freed encoders that held them
    enc->ch[0] = adxenc_alloc_channel(enc->block_samples);
    enc->ch[1] = adxenc_alloc_channel(enc->block_samples);
    enc->pan[0] = ADXT_PAN_AUTO;
    enc->pan[1] = ADXT_PAN_AUTO;
    enc->start_hist2[0] = 0;
    enc->start_hist1[0] = 0;
    enc->start_hist2[1] = 0;
    enc->start_hist1[1] = 0;
    enc->ainf = 0;
    enc->volume = 0;
    memset(enc->ainf_id, 0, sizeof(enc->ainf_id));
    enc->used = 1;
    return enc;
}

static void adxenc_free_channel(AdxencChannel *ch)
{
    if (ch != 0) {
        // @hack redundant: the store to used, which the memset repeats
        ch->used = 0;
        memset(ch, 0, sizeof(*ch));
    }
}

void ADXENC_Destroy(Adxenc *enc)
{
    if (enc == 0) {
        return;
    }
    adxenc_lock();
    adxenc_free_channel(enc->ch[0]);
    adxenc_free_channel(enc->ch[1]);
    // the fields from sji on are never set, or are set before they are read
    memset(enc, 0, offsetof(Adxenc, sji));
    adxenc_unlock();
}

void ADXENC_Start(Adxenc *enc)
{
    SJCK chunk;
    int size;
    int i;
    for (i = 0; i < enc->channels; i++) {
        size = enc->insert_samples * sizeof(short);
        if (size > 0) {
            enc->sji[i]->vtbl->GetChunk(enc->sji[i], SJ_LIN_FREE, size, &chunk);
            if (chunk.len != size) {
                enc->sji[i]->vtbl->UngetChunk(enc->sji[i], SJ_LIN_FREE, &chunk);
                for (;;)
                    ;
            }
            memset(chunk.data, 0, chunk.len);
            enc->sji[i]->vtbl->PutChunk(enc->sji[i], SJ_LIN_DATA, &chunk);
        }
    }
    enc->unk_28 = 0;
    enc->written = 0;
    enc->position = 0;
    enc->term = 0;
    enc->stat = ADXENC_STAT_HEADER;
}

void ADXENC_TermSupply(Adxenc *enc)
{
    enc->term = 1;
}

void ADXENC_SetFormat(Adxenc *enc, int nch, int sfreq, int total)
{
    enc->channels = nch;
    enc->rate = sfreq;
    enc->total = total;
    enc->samples = total;
    enc->header_size = ADXENC_FORMAT_HEADER_SIZE;
}

// write the header once each input holds a sample, and start the coding. the
// header gives each channel's first sample as both of its starting ones
void adxenc_start_stream(Adxenc *enc)
{
    SJ_OBJ *sjo = enc->sjo;
    SJCK chunk;
    int written;
    int i;
    for (i = 0; i < enc->channels; i++) {
        enc->sji[i]->vtbl->GetChunk(enc->sji[i], SJ_LIN_DATA, sizeof(short),
                                    &chunk);
        // @hack spelling: break and then test i instead of returning directly
        if (chunk.len == 0) {
            break;
        }
        enc->start_hist1[i] = enc->start_hist2[i] = *(short *)chunk.data;
        enc->sji[i]->vtbl->UngetChunk(enc->sji[i], SJ_LIN_DATA, &chunk);
    }
    if (i < enc->channels) {
        return;
    }
    for (i = 0; i < enc->channels; i++) {
        enc->hist1[i] = enc->start_hist1[i];
        enc->hist2[i] = enc->start_hist2[i];
    }
    written = adxenc_write_header(enc, sjo);
    if (written == 0) {
        return;
    }
    enc->written += written;
    for (i = 0; i < enc->channels; i++) {
        adxenc_set_filter(enc->ch[i], enc->cutoff, enc->rate);
    }
    enc->stat = ADXENC_STAT_EXEC;
}

// code blocks until total's samples are coded or term is set, and then put the
// end block
void adxenc_exec(Adxenc *enc)
{
    int written;
    while (enc->term == 0) {
        do {
            written = adxenc_encode(enc);
            if (written == 0) {
                return;
            }
            enc->written += written;
        } while (enc->position < enc->total);
        enc->term = 1;
    }
    if (adxenc_write_end(enc) > 0) {
        enc->stat = ADXENC_STAT_END;
    }
}

void ADXENC_ExecServer(void)
{
    Adxenc *enc;
    int i;
    for (i = 0; i < ADXENC_OBJ_MAX; i++) {
        enc = &adxenc_obj[i];
        if (enc->used == 1) {
            if (enc->stat == ADXENC_STAT_HEADER) {
                adxenc_start_stream(enc);
            } else if (enc->stat == ADXENC_STAT_EXEC) {
                adxenc_exec(enc);
            }
        }
    }
}
