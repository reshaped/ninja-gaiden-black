// D-picture slice decoder, version check and MPEG-2 stubs

#include <limits.h>
#include <sj.h>
#include <string.h>
#include "sofdec/mpv/header.h"
#include "sofdec/mpv/mpv.h"
#include "sofdec/mpv/decode/text.inc"

int mpv_decode_mpeg2_header(MpvHandle *mpv, SJ_OBJ *sj)
{
    return -1;
}

int mpv_decode_mpeg2_picture(MpvHandle *mpv, SJ_OBJ *sj,
                             MpvDecodeRequest *request)
{
    return -1;
}

int mpv_check_version(const char *version, int object_size, int picture_size)
{
    if (strcmp(MPV_VERSION_NUMBER_TEXT, version) != 0) {
        return -1;
    }
    if (object_size != MPV_OBJECT_SIZE) {
        return -1;
    }
    if (picture_size != MPV_PICTURE_SIZE) {
        return -1;
    }
    return 0;
}

int mpv_decode_d_slice(MpvHandle *mpv, SJ_OBJ *sj)
{
    SJCK *chunk = &mpv->chunk;
    unsigned int cache;
    unsigned int next;
    int position;
    char *p;
    unsigned int peek;
    unsigned int entry;
    int start;
    int increment;
    int step;
    unsigned int bit;
    int bits_in_byte;
    int used;
    sj->vtbl->GetChunk(sj, SJ_LIN_DATA, INT_MAX, chunk);
    MPV_BITS_START(chunk->data);
    MPV_SKIP_BITS(mpv->start_bit);
    for (;;) {
        MPV_PEEK_BITS(peek, MPV_START_CODE_ZEROS);
        if (peek == 0) {
            break;
        }
        start = mpv->macroblock;
        for (;;) {
            MPV_PEEK_BITS(peek, MPV_INCREMENT_PEEK_BITS);
            if ((peek >> MPV_INCREMENT_LONG_BITS) == 0) {
                entry = mpv_intra_increment_long[peek];
            } else {
                entry = mpv_intra_increment_short[peek >>
                                                  MPV_INCREMENT_SHORT_SHIFT];
            }
            MPV_SKIP_BITS(MPV_INCREMENT_LENGTH(entry));
            increment = MPV_INCREMENT(entry);
            if (increment == MPV_INCREMENT_STUFFING) {
                continue;
            }
            if (increment != MPV_INCREMENT_ESCAPE) {
                break;
            }
            mpv->macroblock += MPV_ESCAPE_INCREMENT;
        }
        if (increment == MPV_INCREMENT_NONE) {
            break;
        }
        mpv->macroblock += increment;
        mpv->type = MPV_INCREMENT_FLAGS(entry);
        if (mpv->macroblock > mpv->last_macroblock) {
            break;
        }
        step = mpv->macroblock - start;
        mpv->x += step;
        while (mpv->x >= mpv->picture.mb_width) {
            mpv->x -= mpv->picture.mb_width;
            mpv->y++;
        }
        if (step == -2) {
            break;
        }
        MPV_BITS_STORE(mpv->bits);
        // @bug logic: D pictures contain only DC coefficients. the intra
        // decoder reads beyond the first block looking for an end code
        mpv->decode[0](mpv);
        mpv->reconstruct_intra(mpv);
        if (mpv->stop) {
            break;
        }
        if (--mpv->countdown <= 0) {
            mpv->countdown = mpv->countdown_start;
            mpv->countdown_func(mpv->countdown_object);
        }
        MPV_BITS_LOAD(mpv->bits);
        // mandatory end marker
        MPV_GET_BIT(bit);
        if (bit != 1) {
            break;
        }
        bits_in_byte = position & 7;
        used = MPV_BYTES_USED(chunk->data, position - bits_in_byte);
        if (mpv->chunk.len - used > MPV_REFILL_BYTES) {
            continue;
        }
        mpv_sj_consume(sj, chunk, used);
        sj->vtbl->GetChunk(sj, SJ_LIN_DATA, INT_MAX, chunk);
        MPV_BITS_START(chunk->data);
        MPV_SKIP_BITS(bits_in_byte);
    }
    mpv_sj_consume(sj, chunk, MPV_BYTES_USED(chunk->data, position));
    return mpv_sj_find_start(sj);
}
