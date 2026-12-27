// picture metadata, decoding and frame skipping

#include <limits.h>
#include <sj.h>
#include <stddef.h>
#include "sofdec/mpv/header.h"
#include "sofdec/mpv/macroblock.h"
#include "sofdec/mpv/mpv.h"
#include "sofdec/sfd/error.h"
#include "sofdec/sfd/frame.h"

// the start codes that can follow a picture
#define PICTURE_BOUNDARIES                                                     \
    (MPV_DELIM_PICTURE | MPV_DELIM_GROUP | MPV_DELIM_SEQUENCE | MPV_DELIM_END)

// address increment codes indexed by increment. high byte is the code, low byte
// is its length in bits
const short mpv_increment_codes[MPV_INCREMENT_NONE] = {
#include "sofdec/mpv/api/mpv_increment_codes.inc"
};

int MPV_GetPicAtr(MpvHandle *mpv, MpvPicture *picture)
{
    if (MPVLIB_CheckHn(mpv) != 0) {
        return MPVERR_SetCode(NULL, MPV_ERR_GET_PIC_ATR);
    }
    *picture = mpv->picture;
    return 0;
}

int MPV_GetBitRate(MpvHandle *mpv, int *rate)
{
    if (MPVLIB_CheckHn(mpv) != 0) {
        return MPVERR_SetCode(NULL, MPV_ERR_GET_BIT_RATE);
    }
    *rate = mpv->bit_rate_code;
    return 0;
}

#define VBV_SIZE_UNIT 2048 // in bytes
#define BIT_RATE_UNIT 400 // bits per second
#define VBV_CLOCK 90000 // ticks per second

int mpv_get_vbv(MpvHandle *mpv, int *buffer, int *vbv_delay, int *bytes)
{
    if (MPVLIB_CheckHn(mpv) != 0) {
        return MPVERR_SetCode(NULL, MPV_ERR_GET_VBV);
    }
    *buffer = mpv->vbv_size_code * VBV_SIZE_UNIT;
    *vbv_delay = mpv->vbv_delay;
    if (mpv->bit_rate_code == MPV_BIT_RATE_VARIABLE) {
        *bytes = MPV_VBV_BYTES_VARIABLE;
    } else {
        // @bug arithmetic: at high bit rates the delay times the rate code can
        // exceed INT_MAX
        *bytes = mpv->vbv_delay * mpv->bit_rate_code /
                 (VBV_CLOCK * CHAR_BIT / BIT_RATE_UNIT);
    }
    return 0;
}

int MPV_GetLinkFlg(MpvHandle *mpv, int *closed_gop, int *broken_link)
{
    if (MPVLIB_CheckHn(mpv) != 0) {
        return MPVERR_SetCode(NULL, MPV_ERR_GET_LINK_FLG);
    }
    *closed_gop = mpv->closed_gop;
    *broken_link = mpv->broken_link;
    return 0;
}

// a B macroblock with one reference, zero motion and no residual fits in
// LOOKAHEAD_BITS. backward prediction uses one bit less, so either value of the
// last bit is valid
#define LOOKAHEAD_BITS 6
#define FORWARD_ZERO 0xb
#define FORWARD_BITS 6
#define BACKWARD_ZERO 0x16
#define BACKWARD_BITS 5
// zero motion in a P picture
#define PREDICTED_ZERO 7
#define PREDICTED_BITS 5
#define ESCAPE_CODE 8
#define ESCAPE_BITS 11
// the byte of a group header that holds its closed_gop flag
#define CLOSED_GOP_BYTE 7
#define CLOSED_GOP 0x40
#define INCREMENT_CODE(entry) ((unsigned int)(entry) >> 8)
#define INCREMENT_BITS(entry) ((entry) & 0xff)

int MPV_IsEmptyBpic(unsigned char *data, int size, int macroblocks)
{
    char *p;
    int position;
    unsigned int cache;
    unsigned int next;
    unsigned int code;
    unsigned int bit;
    unsigned int value;
    short entry;
    unsigned char length;
    MPV_BITS_START(data);
    MPV_GET_WORD(code);
    if (code != MPV_FIRST_SLICE_CODE) {
        return 0;
    }
    // after the quantizer scale, expect no extra information, then a macroblock
    // address increment of one
    MPV_GET_BITS(code, MPV_QUANTIZER_BITS);
    MPV_GET_BIT(bit);
    if (bit != 0) {
        return 0;
    }
    MPV_GET_BIT(bit);
    if (bit == 0) {
        return 0;
    }
    MPV_PEEK_BITS(value, LOOKAHEAD_BITS);
    switch (value) {
    case FORWARD_ZERO:
        MPV_SKIP_BITS(FORWARD_BITS);
        break;
    case BACKWARD_ZERO:
    case BACKWARD_ZERO + 1:
        MPV_SKIP_BITS(BACKWARD_BITS);
        break;
    default:
        return 0;
    }
    // the next increment must reach the last macroblock. each escape adds 33
    macroblocks--;
    do {
        MPV_PEEK_BITS(value, ESCAPE_BITS);
        if (value != ESCAPE_CODE) {
            break;
        }
        MPV_SKIP_BITS(ESCAPE_BITS);
        macroblocks -= MPV_ESCAPE_INCREMENT;
    } while (macroblocks > MPV_ESCAPE_INCREMENT);
    if (macroblocks <= 0 || macroblocks > MPV_ESCAPE_INCREMENT) {
        return 0;
    }
    entry = mpv_increment_codes[macroblocks];
    length = INCREMENT_BITS(entry);
    MPV_GET_BITS(value, length);
    if (value != INCREMENT_CODE(entry)) {
        return 0;
    }
    MPV_PEEK_BITS(value, LOOKAHEAD_BITS);
    switch (value) {
    case FORWARD_ZERO:
        MPV_SKIP_BITS(FORWARD_BITS);
        break;
    case BACKWARD_ZERO:
    case BACKWARD_ZERO + 1:
        MPV_SKIP_BITS(BACKWARD_BITS);
        break;
    default:
        return 0;
    }
    return MPV_BYTES_USED(data, position) <= size;
}

int mpv_is_droppable_p_picture(unsigned char *data, int size, int macroblocks)
{
    char *p;
    int position;
    unsigned int cache;
    unsigned int next;
    unsigned int code;
    unsigned int bit;
    unsigned int value;
    short entry;
    unsigned char length;
    unsigned char *end;
    int used;
    unsigned char *found;
    int kind;
    MPV_BITS_START(data);
    MPV_GET_WORD(code);
    if (code != MPV_FIRST_SLICE_CODE) {
        return 0;
    }
    MPV_GET_BITS(code, MPV_QUANTIZER_BITS);
    MPV_GET_BIT(bit);
    if (bit != 0) {
        return 0;
    }
    MPV_GET_BIT(bit);
    if (bit == 0) {
        return 0;
    }
    MPV_PEEK_BITS(value, PREDICTED_BITS);
    if (value != PREDICTED_ZERO) {
        return 0;
    }
    MPV_SKIP_BITS(PREDICTED_BITS);
    macroblocks--;
    do {
        MPV_PEEK_BITS(value, ESCAPE_BITS);
        if (value != ESCAPE_CODE) {
            break;
        }
        MPV_SKIP_BITS(ESCAPE_BITS);
        macroblocks -= MPV_ESCAPE_INCREMENT;
    } while (macroblocks > MPV_ESCAPE_INCREMENT);
    if (macroblocks <= 0 || macroblocks > MPV_ESCAPE_INCREMENT) {
        return 0;
    }
    entry = mpv_increment_codes[macroblocks];
    length = INCREMENT_BITS(entry);
    MPV_GET_BITS(value, length);
    if (value != INCREMENT_CODE(entry)) {
        return 0;
    }
    MPV_PEEK_BITS(value, PREDICTED_BITS);
    if (value != PREDICTED_ZERO) {
        return 0;
    }
    MPV_SKIP_BITS(PREDICTED_BITS);
    end = (unsigned char *)p - 8 + ((position + 7) >> 3);
    used = end - data;
    if (used > size) {
        return 0;
    }
    found = MPV_SearchDelim(end, size - used, PICTURE_BOUNDARIES);
    while (found != NULL) {
        kind = MPV_CheckDelim(found);
        // @bug memory: the search guarantees only four bytes. the picture and
        // group header reads below can extend past the buffer
        if (kind & MPV_DELIM_PICTURE) {
            // @bug logic: the test reads VBV delay bits 14..12. the picture
            // type is (found[5] >> 3) & 7. a variable-rate delay of 0xffff
            // always fails the B picture test
            if (((found[5] & 3) << 1 | found[6] >> 7) != SFD_PICTURE_B) {
                return 0;
            }
        } else if (!(kind & MPV_DELIM_SEQUENCE)) {
            if (kind & MPV_DELIM_END) {
                if (found - data + MPV_START_CODE_BYTES > size) {
                    return 0;
                }
            } else if (!(kind & MPV_DELIM_GROUP) ||
                       !(found[CLOSED_GOP_BYTE] & CLOSED_GOP) ||
                       found - data + CLOSED_GOP_BYTE > size) {
                return 0;
            }
            return 1;
        }
        used = found - data + 1;
        {
            unsigned char **cursor = &found;
            ++*cursor;
        }
        found = MPV_SearchDelim(found, size - used, PICTURE_BOUNDARIES);
    }
    return 0;
}

int MPV_DecodeFrm(MpvHandle *handle, SJ_OBJ *sj, MpvDecodeRequest *request)
{
    MpvHandle *mpv = handle;
    int faults;
    int recoveries;
    int result;
    if (MPVLIB_CheckHn(mpv) != 0) {
        return MPVERR_SetCode(NULL, MPV_ERR_DECODE_FRM);
    }
    if (mpv->mpeg == MPV_MPEG_2) {
        return mpv_decode_mpeg2_picture(mpv, sj, request);
    }
    faults = mpv->error.fault_count;
    recoveries = mpv->error.recover_count;
    mpv->request = *request;
    mpv_set_current_frame(mpv);
    mpv_set_block_pitches(mpv);
    mpv_set_subtract_at(mpv);
    mpv_set_macroblock_decoders(mpv);
    mpv_set_block_decoders(mpv);
    result = mpv_decode_slices(mpv, sj);
    mpv_picture_done_hook(mpv);
    *request->picture = mpv->picture;
    request->faults = mpv->error.fault_count - faults;
    request->recoveries = mpv->error.recover_count - recoveries;
    return result;
}

int MPV_SkipFrm(MpvHandle *mpv, SJ_OBJ *sj)
{
    int result;
    int kind;
    if (MPVLIB_CheckHn(mpv) != 0) {
        return MPVERR_SetCode(NULL, MPV_ERR_SKIP_FRM);
    }
    result = MPV_ERR_NO_DELIMITER;
    for (kind = mpv_sj_find_start(sj); kind != 0;
         kind = mpv_sj_find_start(sj)) {
        if (kind & PICTURE_BOUNDARIES) {
            result = 0;
            break;
        }
        if (mpv_sj_move(sj, SJ_LIN_DATA, MPV_START_CODE_BYTES) !=
            MPV_START_CODE_BYTES) {
            break;
        }
    }
    return MPVERR_SetCode(mpv, result);
}

void mpv_request_stop(MpvHandle *mpv)
{
    if (MPVLIB_CheckHn(mpv) != 0) {
        MPVERR_SetCode(NULL, MPV_ERR_REQUEST_STOP);
        return;
    }
    mpv->stop = 1;
    if (mpv->mpeg == MPV_MPEG_2) {
        mpv_picture_done_hook(mpv);
    }
}
