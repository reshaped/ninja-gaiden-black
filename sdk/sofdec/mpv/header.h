// MPEG-1 start codes, headers and bit reader. consumed bytes move from the SJ
// data line to the free line for reuse
#ifndef SOFDEC_MPV_HEADER_H
#define SOFDEC_MPV_HEADER_H
#include <sj.h>

#include "sofdec/mpv/mpv.h"

#ifdef __cplusplus
extern "C" {
#endif

// start code search mask bits
#define MPV_DELIM_ALL (-1)
#define MPV_DELIM_SLICE 0x1
#define MPV_DELIM_FIRST_SLICE 0x2 // also sets MPV_DELIM_SLICE
#define MPV_DELIM_PICTURE 0x4
#define MPV_DELIM_GROUP 0x8
#define MPV_DELIM_EXTENSION 0x10
#define MPV_DELIM_USER_DATA 0x20
#define MPV_DELIM_SEQUENCE 0x40
#define MPV_DELIM_END 0x80
#define MPV_START_CODE_BYTES 4
// big-endian start codes. slice codes add a one-based row number to 0x100
#define MPV_PICTURE_START_CODE 0x100
#define MPV_FIRST_SLICE_CODE 0x101
#define MPV_LAST_SLICE_CODE 0x1af
#define MPV_USER_DATA_START_CODE 0x1b2
#define MPV_SEQUENCE_HEADER_CODE 0x1b3
#define MPV_EXTENSION_START_CODE 0x1b5
#define MPV_SEQUENCE_END_CODE 0x1b7
#define MPV_GROUP_START_CODE 0x1b8
#define MPV_QUANTIZER_BITS 5
// 23 consecutive zero bits mark the end of a slice
#define MPV_START_CODE_ZEROS 23
// at or below this threshold, return the remaining bytes and refill
#define MPV_REFILL_BYTES 0x800
// MPV_MISSED_DELIMITER shares this value. a missed delimiter sets the handle
// error, while a sequence end leaves it alone
#define MPV_END_OF_SEQUENCE (-2)

// the reader uses four locals corresponding to MpvBits. cache and next hold
// consecutive big-endian words, position counts consumed bits in cache and p
// points past both words

// @hack type: the first byte loads as signed. the three shifts discard its sign
// extension
#define MPV_READ_WORD(v)                                                       \
    do {                                                                       \
        v = *p++;                                                              \
        v = (v << 8) | (unsigned char)*p++;                                    \
        v = (v << 8) | (unsigned char)*p++;                                    \
        v = (v << 8) | (unsigned char)*p++;                                    \
    } while (0)
// start at data, reading from the aligned word containing it
#define MPV_BITS_START(data)                                                   \
    do {                                                                       \
        p = (char *)((unsigned int)(data) & ~3);                               \
        position = ((char *)(data) - p) * 8;                                   \
        MPV_READ_WORD(cache);                                                  \
        cache <<= position;                                                    \
        MPV_READ_WORD(next);                                                   \
    } while (0)
// count a partially consumed byte as a full byte
#define MPV_BYTES_USED(data, bit) (p - 8 - (char *)(data) + (((bit) + 7) >> 3))
#define MPV_GET_BIT(v)                                                         \
    do {                                                                       \
        v = (int)cache < 0;                                                    \
        if (position == 31) {                                                  \
            position = 0;                                                      \
            cache = next;                                                      \
            MPV_READ_WORD(next);                                               \
        } else {                                                               \
            position++;                                                        \
            cache <<= 1;                                                       \
        }                                                                      \
    } while (0)
// consume 1 to 31 bits
#define MPV_GET_BITS(v, n)                                                     \
    do {                                                                       \
        if (position >= 32 - (n)) {                                            \
            position += (n) - 32;                                              \
            if (position != 0) {                                               \
                v = ((next >> ((n) - position)) | cache) >> (32 - (n));        \
                cache = next << position;                                      \
            } else {                                                           \
                v = cache >> (32 - (n));                                       \
                cache = next;                                                  \
            }                                                                  \
            MPV_READ_WORD(next);                                               \
        } else {                                                               \
            position += (n);                                                   \
            v = cache >> (32 - (n));                                           \
            cache <<= (n);                                                     \
        }                                                                      \
    } while (0)
#define MPV_GET_WORD(v)                                                        \
    do {                                                                       \
        if (position != 0) {                                                   \
            v = (next >> (32 - position)) | cache;                             \
            cache = next << position;                                          \
        } else {                                                               \
            v = cache;                                                         \
            cache = next;                                                      \
        }                                                                      \
        MPV_READ_WORD(next);                                                   \
    } while (0)
// read 1 to 32 bits without advancing
#define MPV_PEEK_BITS(v, n)                                                    \
    do {                                                                       \
        v = cache >> (32 - (n));                                               \
        if (position > 32 - (n)) {                                             \
            v |= next >> (64 - (n) - position);                                \
        }                                                                      \
    } while (0)
// save or restore the bit reader across decoder calls
#define MPV_BITS_STORE(bits)                                                   \
    do {                                                                       \
        (bits).cache = cache;                                                  \
        (bits).next = next;                                                    \
        (bits).position = position;                                            \
        (bits).p = p;                                                          \
    } while (0)
#define MPV_BITS_LOAD(bits)                                                    \
    do {                                                                       \
        cache = (bits).cache;                                                  \
        next = (bits).next;                                                    \
        position = (bits).position;                                            \
        p = (bits).p;                                                          \
    } while (0)
// skip 0 to 31 bits. this macro expands to multiple statements
#define MPV_SKIP_BITS(n)                                                       \
    position += (n);                                                           \
    if (position >= 32) {                                                      \
        position -= 32;                                                        \
        cache = next << position;                                              \
        MPV_READ_WORD(next);                                                   \
    } else {                                                                   \
        cache <<= (n);                                                         \
    }

// zigzag scan in IDCT order
extern signed char *mpv_scan;
// default intra quantizer matrix in IDCT order
extern unsigned char *mpv_default_intra_matrix;

void mpv_reconstruct_init(void);

// classify a four-byte start code, returning zero for unknown codes
int MPV_CheckDelim(const unsigned char *p);
// find the first complete start code selected by mask, or return null
unsigned char *MPV_SearchDelim(unsigned char *data, int size, int mask);
// search backwards over size bytes ending at cursor
unsigned char *MPV_BsearchDelim(unsigned char *cursor, int size, int mask);
// return used bytes to the free line and put the rest back at the front of the
// data line. chunk must come from the head of the data line
__inline void mpv_sj_consume(SJ_OBJ *sj, SJCK *chunk, int used)
{
    SJCK rest;
    SJ_SplitChunk(chunk, used, chunk, &rest);
    sj->vtbl->PutChunk(sj, SJ_LIN_FREE, chunk);
    sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &rest);
}
// stop at the next start code and return its mask. if none is found, keep the
// last three bytes as a possible prefix and return zero
int mpv_sj_find_start(SJ_OBJ *sj);
// move up to size bytes from the front of one SJ line to the end of the other.
// return the number moved, limited to a single chunk
int mpv_sj_move(SJ_OBJ *sj, int side, int size);

// if no start code remains, MPV_DecodePicAtr and mpv_decode_slices report and
// return MPV_END_OF_INPUT when recovery is enabled or MPV_MISSED_DELIMITER
// otherwise
//
// if extra picture or slice header data reaches the chunk boundary, neither
// line gets the chunk back. the ring loses that capacity until reset

// parse headers up to the next slice or sequence end. leave sj at the start
// code and return 0 for a slice or MPV_END_OF_SEQUENCE for a sequence end. the
// caller consumes the end code. MPEG-2 returns -1
int MPV_DecodePicAtr(MpvHandle *handle, SJ_OBJ *sj);
// parse headers from chunk and report bytes consumed in *used. if all SJMEM
// joints are busy, return -1 without changing *used
int mpv_decode_chunk(MpvHandle *mpv, SJCK *chunk, int *used);
// decode until the last macroblock, a non-slice start code or a stop request.
// an early return of 0 counts as a fault unless a stop was requested
int mpv_decode_slices(MpvHandle *mpv, SJ_OBJ *sj);

// user data includes its start code and ends before the next start code. if the
// next code is missing, reserve the last three bytes as a possible prefix

// copy user data at the selected header level into sj, dropping any excess.
// call func after each copy if set. a null sj disables both
void mpv_set_user_data_sj(MpvHandle *mpv, int level, SJ_OBJ *sj,
                          MpvUserDataFunc func, void *object);
// also copy up to size bytes of picture user data into buffer, overwriting the
// previous copy. pass null to disable
void mpv_set_picture_user_buffer(MpvHandle *mpv, unsigned char *buffer,
                                 int size);
// get the buffer and the byte count from the last MPV_DecodePicAtr. either
// output pointer may be null
void mpv_get_picture_user_data(MpvHandle *mpv, unsigned char **buffer,
                               int *size);

#ifdef __cplusplus
}
#endif

#endif
