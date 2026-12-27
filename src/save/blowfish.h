// Blowfish, which enciphers a save file's contents in blocks of 8 bytes
#ifndef SAVE_BLOWFISH_H
#define SAVE_BLOWFISH_H

#define BLOWFISH_BLOCK 8
#define BLOWFISH_ROUNDS 16
#define BLOWFISH_S_BOXES 4
#define BLOWFISH_S_BOX_WORDS 256

// the subkeys blowfish_init makes from a key
struct BlowfishContext {
    unsigned long p[BLOWFISH_ROUNDS + 2];
    unsigned long s[BLOWFISH_S_BOXES][BLOWFISH_S_BOX_WORDS];
};

// set context up for the keybytes bytes of key. keybytes must be at least 1
void __stdcall blowfish_init(BlowfishContext *context, unsigned char *key,
                             int keybytes);
// encipher size bytes in place, if `from` and `to` are the same. if they
// differ, decipher `from` into `to` instead. size must be a multiple of
// BLOWFISH_BLOCK, or the call writes past its own stack buffer. it returns
// size
unsigned int __stdcall blowfish_buffer_cipher(BlowfishContext *context,
                                              unsigned long *from,
                                              unsigned long *to,
                                              unsigned int size);
// decipher size bytes of `from` into `to`, which may be the same. size is
// rounded up to whole blocks
void __stdcall blowfish_buffer_decipher(BlowfishContext *context,
                                        unsigned long *from, unsigned long *to,
                                        unsigned int size);

#endif
