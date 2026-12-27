// converters and buffers that SFX uses to convert a picture to 32-bit pixels.
// SFXCNV runs the converters each frame needs
#ifndef SOFDEC_SFX_CONVERT_H
#define SOFDEC_SFX_CONVERT_H

#include "sofdec/cft/cft.h"
#include "sofdec/sfx/sfxa.h"

#ifdef __cplusplus
extern "C" {
#endif

struct SfxFrame;
struct SfxHandle;

// the formats of SfxBuffer.format
#define SFX_BUFFER_PACKED 1 // the picture in planes[0] alone
#define SFX_BUFFER_PLANAR 3 // luma, Cb and Cr in planes[0] to planes[2]

typedef struct SfxBufferPlane {
    unsigned char *address;
    int width;
    int height;
    int pitch; // in bytes
} SfxBufferPlane;

typedef struct SfxBuffer {
    int format;
    SfxBufferPlane planes[3];
    int unk_34[4];
} SfxBuffer;

typedef struct SfxConvertParam {
    unsigned char *table; // the converter's, or null
    unsigned char *work; // for sfx_cnv_argb8888_int2smp
    int unk_8[6];
} SfxConvertParam;

// describe from and to to CFT
__inline void sfx_buffers_to_cft(SfxBuffer *from, SfxBuffer *to, CftYcc420 *src,
                                 CftArgb *dst)
{
    src->planes[0] = from->planes[0].address;
    src->planes[1] = from->planes[1].address;
    src->planes[2] = from->planes[2].address;
    src->pitches[0] = from->planes[0].pitch;
    src->pitches[1] = from->planes[1].pitch;
    src->pitches[2] = from->planes[2].pitch;
    dst->data = to->planes[0].address;
    dst->width = to->planes[0].width;
    dst->height = to->planes[0].height;
    dst->pitch = to->planes[0].pitch;
}

// converts from, a planar picture, into to's first plane
typedef void (*SfxConvertFunc)(SfxBuffer *from, SfxBuffer *to,
                               SfxConvertParam *prm);
// makes SFX_TABLE_USER's table, as sfx_make_full_table does
typedef void (*SfxTableFunc)(unsigned char *table);

// use the table in prm or the default CFT table if null. the output must be at
// least 2 by 2 pixels. each write covers 16 pixels, so the last write can
// extend beyond the row if the width isn't a multiple of 16
void sfx_cnv_argb8888(SfxBuffer *from, SfxBuffer *to, SfxConvertParam *prm);
// same conversion with even lines in the upper half and odd lines below
void sfx_cnv_argb8888_fields(SfxBuffer *from, SfxBuffer *to,
                             SfxConvertParam *prm);
// convert an interlaced picture through CFT's own tables, its chroma blended
// between the lines of each field. prm's table isn't read. its work must hold
// 12 bytes for each pixel of to's width, from the first 32-byte boundary on.
//
// from's chroma pitches must be equal, and to must be at least a pixel wide and
// a line high. pictures that cft_pictures_fit_sse refuses come out with an
// alpha of 0
void sfx_cnv_argb8888_int2smp(SfxBuffer *from, SfxBuffer *to,
                              SfxConvertParam *prm);
// write from's luma into the alpha of to's pixels, mapped through prm's
// 256-byte table if it has one
void sfx_cnv_alpha(SfxBuffer *from, SfxBuffer *to, SfxConvertParam *prm);

// to convert a frame, prepare it and an output, and then convert it. sfx's
// composition and its output's size must be set first. a width that isn't a
// multiple of 16 can be written past, as sfx_cnv_argb8888 says

// cut frm down to the width by height pixels at (x, y), and make out the
// SFX_BUFFER_PACKED output at address. a composition that keeps only the upper
// half of the picture gives half the height.
//
// out's pitch is sfx's out_pitch. an out_pitch of 0 gives a pitch of width
// bytes, which is a quarter of a line, and the lines then overlap
void sfx_prepare_convert(struct SfxHandle *sfx, struct SfxFrame *frm,
                         unsigned char *address, SfxBuffer *out, int x, int y,
                         int width, int height);
// convert frm into out by sfx's composition. where sud_has_flag_d returns 1 for
// its SUDPS block, frm is converted a field at a time. where sud_has_flag_i
// does, frm is converted by sfx_cnv_argb8888_int2smp. the call replaces sfx's
// converters and makers with SFX's own.
//
// a frame converted a field at a time leaves sfx's out_pitch doubled, so set
// the output's size again before the next
void sfx_convert_frame(struct SfxHandle *sfx, struct SfxFrame *frm,
                       SfxBuffer *out);

// the calls below are those sfx_convert_frame makes

// return 1 to convert frm a field at a time, by sfx's field_mode, else 0
int sfx_converts_by_field(struct SfxHandle *sfx, struct SfxFrame *frm);
// select the field converter if sfx_keeps_fields returns 1 and the frame's
// SUDPS block lacks flag D. sfx is unused
int sfxcnv_uses_field_converter(struct SfxHandle *sfx, struct SfxFrame *frm);
void sfx_set_cnv_func(struct SfxHandle *sfx, SfxConvertFunc func);
void sfx_set_alpha_func(struct SfxHandle *sfx, SfxConvertFunc func);
void sfx_set_sfxa_table_func(struct SfxHandle *sfx, SfxaTableFunc func);
void sfx_set_sfxa_alpha3_func_b(struct SfxHandle *sfx, SfxaAlphaFunc func);
void sfx_set_sfxa_alpha3_func_a(struct SfxHandle *sfx, SfxaAlphaFunc func);
void sfx_set_table_func(struct SfxHandle *sfx, SfxTableFunc func);
// convert the picture frm holds into out, and make the table its composition
// needs. a composition that converts nothing reports an error
void sfxcnv_ChkCompoByCbFunc(struct SfxHandle *sfx, struct SfxFrame *frm,
                             SfxBuffer *out);
// convert the two halves of frm's picture, one field each, into out's even and
// odd lines. sfx's out_pitch must not be 0. it leaves sfx, frm and out as it
// set them for the lower half
void sfxcnv_convert_fields(struct SfxHandle *sfx, struct SfxFrame *frm,
                           SfxBuffer *out);

#ifdef __cplusplus
}
#endif

#endif
