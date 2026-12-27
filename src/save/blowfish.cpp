// Schneier's Blowfish, over a block and over a buffer

#include <string.h>
#include "save/blowfish.h"
#include "save/system_save.h"

static inline unsigned long blowfish_f(BlowfishContext *context,
                                       unsigned long x)
{
    return ((context->s[0][x >> 24] + context->s[1][(x >> 16) & 0xff]) ^
            context->s[2][(x >> 8) & 0xff]) +
           context->s[3][x & 0xff];
}
static inline void blowfish_round(BlowfishContext *context, unsigned long &a,
                                  unsigned long b, int n)
{
    a ^= blowfish_f(context, b) ^ context->p[n];
}

// what a key's subkeys start from: the hexadecimal digits of pi's fraction
unsigned long blowfish_initial_p[BLOWFISH_ROUNDS + 2] = {
#include "save/blowfish/blowfish_initial_p.inc"
};

unsigned long blowfish_initial_s[BLOWFISH_S_BOXES][BLOWFISH_S_BOX_WORDS] = {
#include "save/blowfish/blowfish_initial_s.inc"
};

void blowfish_encipher(unsigned long *left, unsigned long *right,
                       BlowfishContext *context)
{
    unsigned long l = *left;
    unsigned long r = *right;

    l ^= context->p[0];
    blowfish_round(context, r, l, 1);
    blowfish_round(context, l, r, 2);
    blowfish_round(context, r, l, 3);
    blowfish_round(context, l, r, 4);
    blowfish_round(context, r, l, 5);
    blowfish_round(context, l, r, 6);
    blowfish_round(context, r, l, 7);
    blowfish_round(context, l, r, 8);
    blowfish_round(context, r, l, 9);
    blowfish_round(context, l, r, 10);
    blowfish_round(context, r, l, 11);
    blowfish_round(context, l, r, 12);
    blowfish_round(context, r, l, 13);
    blowfish_round(context, l, r, 14);
    blowfish_round(context, r, l, 15);
    blowfish_round(context, l, r, 16);
    r ^= context->p[17];

    *right = l;
    *left = r;
}

void blowfish_decipher(unsigned long *left, unsigned long *right,
                       BlowfishContext *context)
{
    unsigned long l = *left;
    unsigned long r = *right;

    l ^= context->p[17];
    blowfish_round(context, r, l, 16);
    blowfish_round(context, l, r, 15);
    blowfish_round(context, r, l, 14);
    blowfish_round(context, l, r, 13);
    blowfish_round(context, r, l, 12);
    blowfish_round(context, l, r, 11);
    blowfish_round(context, r, l, 10);
    blowfish_round(context, l, r, 9);
    blowfish_round(context, r, l, 8);
    blowfish_round(context, l, r, 7);
    blowfish_round(context, r, l, 6);
    blowfish_round(context, l, r, 5);
    blowfish_round(context, r, l, 4);
    blowfish_round(context, l, r, 3);
    blowfish_round(context, r, l, 2);
    blowfish_round(context, l, r, 1);
    r ^= context->p[0];

    *left = r;
    *right = l;
}

void __stdcall blowfish_init(BlowfishContext *context, unsigned char *key,
                             int keybytes)
{
    memcpy(context->p, blowfish_initial_p, sizeof(context->p));
    memcpy(context->s, blowfish_initial_s, sizeof(context->s));

    int at = 0;
    for (int i = 0; i < BLOWFISH_ROUNDS + 2; i++) {
        context->p[i] ^= key[at] << 24 | key[(at + 1) % keybytes] << 16 |
                         key[(at + 2) % keybytes] << 8 |
                         key[(at + 3) % keybytes];
        at = (at + 4) % keybytes;
    }

    unsigned long left = 0;
    unsigned long right = 0;
    for (int i = 0; i < BLOWFISH_ROUNDS + 2; i += 2) {
        blowfish_encipher(&left, &right, context);
        context->p[i] = left;
        context->p[i + 1] = right;
    }
    for (int i = 0; i < BLOWFISH_S_BOXES; i++) {
        for (int j = 0; j < BLOWFISH_S_BOX_WORDS; j += 2) {
            blowfish_encipher(&left, &right, context);
            context->s[i][j] = left;
            context->s[i][j + 1] = right;
        }
    }
}

unsigned int __stdcall blowfish_buffer_cipher(BlowfishContext *context,
                                              unsigned long *from,
                                              unsigned long *to,
                                              unsigned int size)
{
    unsigned long block[2];
    unsigned int length = (size + BLOWFISH_BLOCK - 1) & ~(BLOWFISH_BLOCK - 1);
    unsigned int rest = size % BLOWFISH_BLOCK;
    unsigned int blocks = size / BLOWFISH_BLOCK;
    if (from == to) {
        for (unsigned int i = 0; i < blocks; i++) {
            block[0] = to[0];
            block[1] = to[1];
            blowfish_encipher(&block[0], &block[1], context);
            to[0] = block[0];
            to[1] = block[1];
            to += 2;
        }
        if (rest > 0) {
            memcpy(block, to, rest);
            // @bug memory: &block[rest] is rest words in, not rest bytes, so
            // the zeros land past block. the game's one caller pads size to
            // whole blocks, so it never comes here
            memset(&block[rest], 0, BLOWFISH_BLOCK - rest);
            blowfish_encipher(&block[0], &block[1], context);
            to[0] = block[0];
            to[1] = block[1];
        }
    } else {
        // @bug logic: separate buffers select deciphering here instead of
        // enciphering. the game's only caller works in place and skips this
        // branch
        for (unsigned int i = 0; i < blocks; i++) {
            block[0] = from[0];
            block[1] = from[1];
            blowfish_decipher(&block[0], &block[1], context);
            to[0] = block[0];
            to[1] = block[1];
            from += 2;
            to += 2;
        }
        if (rest > 0) {
            memcpy(block, from, rest);
            // @bug memory: the zeros land past block here too
            memset(&block[rest], 0, BLOWFISH_BLOCK - rest);
            blowfish_decipher(&block[0], &block[1], context);
            to[0] = block[0];
            to[1] = block[1];
        }
    }
    return length;
}

void __stdcall blowfish_buffer_decipher(BlowfishContext *context,
                                        unsigned long *from, unsigned long *to,
                                        unsigned int size)
{
    unsigned long block[2];
    if (from == to) {
        for (unsigned int i = 0; i < size; i += BLOWFISH_BLOCK) {
            block[0] = to[0];
            block[1] = to[1];
            blowfish_decipher(&block[0], &block[1], context);
            to[0] = block[0];
            to[1] = block[1];
            to += 2;
        }
    } else {
        for (unsigned int i = 0; i < size; i += BLOWFISH_BLOCK) {
            block[0] = from[0];
            block[1] = from[1];
            blowfish_decipher(&block[0], &block[1], context);
            to[0] = block[0];
            to[1] = block[1];
            from += 2;
            to += 2;
        }
    }
}

// @hack link: the linker drops this unused function. removing it changes how
// unlock_set receives its arguments on the stack
void unlocks_set_all(void)
{
    for (int i = 0; i < UNLOCKS; i++) {
        unlock_set(i, 1, 0);
    }
}
