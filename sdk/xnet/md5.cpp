// MD5, RFC 1321's digest of a message

#include <stdlib.h>
#include <string.h>
#include <windef.h>
#include "xnet/section.h"
#include "xnet/md5.h"

// the state RFC 1321 starts a message with
#define MD5_INIT_A 0x67452301
#define MD5_INIT_B 0xefcdab89
#define MD5_INIT_C 0x98badcfe
#define MD5_INIT_D 0x10325476

#define MD5_BLOCK_WORDS 16
#define MD5_BLOCK_BITS (MD5_BLOCK_WORDS * 32)
// where the message's length goes in the last block
#define MD5_LENGTH_BIT (MD5_BLOCK_BITS - 64)
#define MD5_PAD_BYTE 0x80 // the padding's first. the rest are 0

// F and G take one operation fewer than RFC 1321's forms
#define MD5_F(x, y, z) ((z) ^ ((x) & ((y) ^ (z))))
#define MD5_G(x, y, z) ((y) ^ ((z) & ((x) ^ (y))))
#define MD5_H(x, y, z) ((x) ^ (y) ^ (z))
#define MD5_I(x, y, z) ((y) ^ ((x) | ~(z)))
#define MD5_STEP(f, a, b, c, d, x, t, s)                                       \
    do {                                                                       \
        (a) += f((b), (c), (d)) + (x) + (t);                                   \
        (a) = _rotl((a), (s)) + (b);                                           \
    } while (0)

extern const DWORD xnet_md5_sines[64] = {
#include "xnet/md5/xnet_md5_sines.inc"
};

// add the block to the state, and clear it for the next. it returns TRUE
BOOL __stdcall xnet_md5_transform(XnMd5Context *context)
{
    // the block twice over, so that a round's index past 15 needs no wrap
    DWORD words[2 * MD5_BLOCK_WORDS];
    INT i;
    DWORD a = context->state[0];
    DWORD b = context->state[1];
    DWORD c = context->state[2];
    DWORD d = context->state[3];
    const DWORD *sine = xnet_md5_sines;
    for (i = 0; i != MD5_BLOCK_WORDS; i++) {
        words[i] = words[i + MD5_BLOCK_WORDS] = context->block[i];
        context->block[i] = 0;
    }
    // @hack spelling: in rounds 1 and 2, i starts at -16 instead of 0
    for (i = -16; i != 0; i += 4) {
        MD5_STEP(MD5_F, a, b, c, d, words[i + 16], sine[0], 7);
        MD5_STEP(MD5_F, d, a, b, c, words[i + 17], sine[1], 12);
        MD5_STEP(MD5_F, c, d, a, b, words[i + 18], sine[2], 17);
        MD5_STEP(MD5_F, b, c, d, a, words[i + 19], sine[3], 22);
        sine += 4;
    }
    for (i = -16; i != 0; i += 4) {
        MD5_STEP(MD5_G, a, b, c, d, words[i + 17], sine[0], 5);
        MD5_STEP(MD5_G, d, a, b, c, words[i + 22], sine[1], 9);
        MD5_STEP(MD5_G, c, d, a, b, words[i + 27], sine[2], 14);
        MD5_STEP(MD5_G, b, c, d, a, words[i + 16], sine[3], 20);
        sine += 4;
    }
    for (i = 16; i != 0; i -= 4) {
        MD5_STEP(MD5_H, a, b, c, d, words[i + 5], sine[0], 4);
        MD5_STEP(MD5_H, d, a, b, c, words[i + 8], sine[1], 11);
        MD5_STEP(MD5_H, c, d, a, b, words[i + 11], sine[2], 16);
        MD5_STEP(MD5_H, b, c, d, a, words[i + 14], sine[3], 23);
        sine += 4;
    }
    for (i = 16; i != 0; i -= 4) {
        MD5_STEP(MD5_I, a, b, c, d, words[i], sine[0], 6);
        MD5_STEP(MD5_I, d, a, b, c, words[i + 7], sine[1], 10);
        MD5_STEP(MD5_I, c, d, a, b, words[i + 14], sine[2], 15);
        MD5_STEP(MD5_I, b, c, d, a, words[i + 5], sine[3], 21);
        sine += 4;
    }
    context->state[0] += a;
    context->state[1] += b;
    context->state[2] += c;
    context->state[3] += d;
    return TRUE;
}

BOOL __stdcall xnet_md5_init(XnMd5Context *context)
{
    context->bits_low = context->bits_high = 0;
    memset(context->block, 0, sizeof(context->block));
    context->state[0] = MD5_INIT_A;
    context->state[1] = MD5_INIT_B;
    context->state[2] = MD5_INIT_C;
    context->state[3] = MD5_INIT_D;
    context->signature = XN_MD5_SIGNATURE;
    return TRUE;
}

BOOL __stdcall xnet_md5_update(XnMd5Context *context, const BYTE *data,
                               UINT size)
{
    const BYTE *at = data;
    UINT left = size;
    // where the next byte goes in the block
    UINT bit = context->bits_low % MD5_BLOCK_BITS;
    UINT size_bits = size * 8;
    BOOL ok = TRUE;
    if (context->signature != XN_MD5_SIGNATURE) {
        return FALSE;
    }
    context->bits_low += size_bits;
    context->bits_high += (context->bits_low < size_bits) + (size >> 29);
    DWORD *word;
    if (bit % 32 != 0) {
        word = &context->block[bit / 32];
        while (bit % 32 != 0 && left != 0) {
            *word |= *at++ << bit % 32;
            bit += 8;
            left--;
        }
    }
    do {
        UINT first = bit / 32;
        UINT count = left / 4 < MD5_BLOCK_WORDS - first
                         ? left / 4
                         : MD5_BLOCK_WORDS - first;
        word = &context->block[first];
        left -= count * 4;
        bit += count * 32;
        for (; count != 0; count--) {
            *word++ = at[0] | at[1] << 8 | at[2] << 16 | at[3] << 24;
            at += 4;
        }
        if (bit == MD5_BLOCK_BITS) {
            ok = ok && xnet_md5_transform(context);
            bit = 0;
            word -= MD5_BLOCK_WORDS;
        }
    } while (left >= 4);
    for (; left != 0; left--) {
        DWORD shifted = *at << bit % 32;
        at++;
        *word |= shifted;
        bit += 8;
    }
    return ok;
}

BOOL __stdcall xnet_md5_final(XnMd5Context *context)
{
    DWORD bits_low = context->bits_low;
    DWORD bits_high = context->bits_high;
    UINT bit = bits_low % MD5_BLOCK_BITS;
    BOOL ok = context->signature == XN_MD5_SIGNATURE;
    context->block[bit / 32] |= MD5_PAD_BYTE << bit % 32;
    bit += 8;
    // with no room left for the length, it goes in a block of its own
    if (bit > MD5_LENGTH_BIT) {
        ok = ok && xnet_md5_transform(context);
    }
    context->block[MD5_LENGTH_BIT / 32] = bits_low;
    context->block[MD5_LENGTH_BIT / 32 + 1] = bits_high;
    ok = ok && xnet_md5_transform(context);
    for (UINT i = 0; i < 4; i++) {
        DWORD state = context->state[i];
        context->digest[i * 4] = (BYTE)state;
        context->digest[i * 4 + 1] = (BYTE)(state >> 8);
        context->digest[i * 4 + 2] = (BYTE)(state >> 16);
        context->digest[i * 4 + 3] = (BYTE)(state >> 24);
    }
    context->signature = 0;
    return ok;
}
