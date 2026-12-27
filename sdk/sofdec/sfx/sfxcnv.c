// build the lookup table for the composition and run the selected converters

#include <stddef.h>
#include <string.h>
#include "sofdec/cft/cft.h"
#include "sofdec/sfd/frame.h"
#include "sofdec/sfx/convert.h"
#include "sofdec/sfx/sfx.h"
#include "sofdec/sfx/sfxa.h"
#include "sofdec/sfx/sfxz.h"
#include "sofdec/sud.h"
#include "sofdec/sfx/sfxcnv/text.inc"

int sfx_converts_by_field(SfxHandle *sfx, SfxFrame *frm)
{
    int mode;
    int result;
    if (sfx_keeps_fields() == 1) {
        return 0;
    }
    mode = sfx_get_field_mode(sfx);
    switch (mode) {
    case SFX_FIELDS_BY_SUDPS:
        result = 0;
        // @hack redundant: the null test, which sud_has_flag_d makes too
        if (frm->sudps != NULL &&
            sud_has_flag_d(frm->sudps, frm->sudps_size) == 1 &&
            sfx_ignores_sudps_fields(sfx) == 0) {
            result = 1;
        }
        break;
    case SFX_FIELDS_NONE:
        result = 0;
        break;
    case SFX_FIELDS_ALL:
        result = 1;
        break;
    default:
        result = 0;
        break;
    }
    return result;
}

int sfxcnv_uses_field_converter(SfxHandle *sfx, SfxFrame *frm)
{
    int result = 0;
    if (sfx_keeps_fields() == 1) {
        result = 1;
    }
    // @hack redundant: the null test, which sud_has_flag_d makes too
    if (frm->sudps != NULL &&
        sud_has_flag_d(frm->sudps, frm->sudps_size) == 1) {
        result = 0;
    }
    return result;
}

// return 1 where sfx's composition takes its colors from the upper half of a
// picture alone, else 0. SFX_COMPO_AUTO gives 0 and reports an error
int sfxcnv_IsCnvUpHalf(SfxHandle *sfx)
{
    switch (sfx->compo) {
    case SFX_COMPO_OPAQUE:
    case SFX_COMPO_LUMA_KEY:
    case SFX_COMPO_ALPHA3:
    case SFX_COMPO_ALPHA3_A:
    case SFX_COMPO_ALPHA3_B:
    case SFX_COMPO_71:
    case SFX_COMPO_F1:
    case SFX_COMPO_111:
    case SFX_COMPO_TABLE:
        return 0;
    case SFX_COMPO_FULL_ALPHA:
    case SFX_COMPO_UPPER_HALF:
        return 1;
    default:
        sfx_error(NULL, NULL, UP_HALF_COMPO_INVALID_TEXT);
        return 0;
    }
}

static int sfxcnv_must_make_table(SfxHandle *sfx, int kind)
{
    int must = 1;
    if (sfx->table_kind == SFX_TABLE_KEEP) {
        return 0;
    }
    if (sfx->table_kind == kind) {
        switch (kind) {
        case SFX_TABLE_RAMP:
            if (sfxa_table_is_stale(sfx->sfxa) == 1) {
                break;
            }
            // fall through
        case SFX_TABLE_LEVELS:
        case SFX_TABLE_ALPHA3_A:
        case SFX_TABLE_ALPHA3_B:
        case SFX_TABLE_USER:
            must = 0;
            break;
        }
    }
    return must;
}

void sfxcnv_make_levels(unsigned char *table)
{
    sfxcnv_make_levels_inline(table);
}

void sfx_set_cnv_func(SfxHandle *sfx, SfxConvertFunc func)
{
    sfx->convert = func;
}

void sfx_set_alpha_func(SfxHandle *sfx, SfxConvertFunc func)
{
    sfx->convert_alpha = func;
}

void sfx_set_sfxa_table_func(SfxHandle *sfx, SfxaTableFunc func)
{
    sfx->sfxa->table_func = func;
}

void sfx_set_sfxa_alpha3_func_b(SfxHandle *sfx, SfxaAlphaFunc func)
{
    sfx->sfxa->alpha3_func_b = func;
}

void sfx_set_sfxa_alpha3_func_a(SfxHandle *sfx, SfxaAlphaFunc func)
{
    sfx->sfxa->alpha3_func_a = func;
}

void sfx_set_table_func(SfxHandle *sfx, SfxTableFunc func)
{
    sfx->table_func = func;
}

static void sfxcnv_MakeCftSrcBuf(SfxHandle *sfx, SfxFrame *frm, SfxBuffer *buf)
{
    switch (frm->buffer_format) {
    case 1:
        buf->format = SFX_BUFFER_PACKED;
        buf->planes[0].address = frm->planes[0].address;
        buf->planes[0].width = frm->width;
        buf->planes[0].height = frm->planes[0].height;
        buf->planes[0].pitch = frm->planes[0].pitch;
        break;
    case 2:
        buf->format = SFX_BUFFER_PACKED;
        buf->planes[0].address = frm->planes[0].address;
        buf->planes[0].width = frm->width;
        buf->planes[0].height = frm->planes[0].height;
        buf->planes[0].pitch = frm->planes[0].pitch;
        break;
    case SFD_BUFFER_PLANAR:
        buf->format = SFX_BUFFER_PLANAR;
        buf->planes[0].address = frm->planes[0].address;
        buf->planes[0].width = frm->width;
        buf->planes[0].height = frm->planes[0].height;
        buf->planes[0].pitch = frm->planes[0].pitch;
        buf->planes[1].address = frm->planes[1].address;
        buf->planes[1].width = frm->width / 2;
        buf->planes[1].height = frm->planes[1].height;
        buf->planes[1].pitch = frm->planes[1].pitch;
        buf->planes[2].address = frm->planes[2].address;
        buf->planes[2].width = frm->width / 2;
        buf->planes[2].height = frm->planes[2].height;
        buf->planes[2].pitch = frm->planes[2].pitch;
        break;
    default:
        sfx_error(sfx, frm, SOURCE_FORMAT_INVALID_TEXT);
        break;
    }
}

// write the luma of the lower half of frm's picture into the alpha of out's
// pixels, brought up from video levels by sfx's table
static void sfxcnv_ExecCopyAlphaByCbFunc(SfxHandle *sfx, SfxFrame *frm,
                                         SfxBuffer *out)
{
    SfxBuffer from;
    SfxConvertParam prm;
    SfxBuffer to;
    sfxcnv_MakeCftSrcBuf(sfx, frm, &from);
    switch (frm->buffer_format) {
    case 1:
    case 2:
        // @bug uninitialized: only SFD_BUFFER_PLANAR sets the destination
        // address. other formats still reach sfx_cnv_alpha with an unset
        // address, even after a reported error
        break;
    case SFD_BUFFER_PLANAR: {
        int half = from.planes[0].pitch * from.planes[0].height / 2;
        from.planes[0].address += half;
        // @bug logic: where chroma's pitch is half of luma's, half / 2 skips a
        // whole plane of chroma, not half of one. sfx_cnv_alpha reads only
        // luma
        from.planes[1].address += half / 2;
        from.planes[2].address += half / 2;
        to.planes[0].address = out->planes[0].address;
        to.planes[0].width = out->planes[0].width;
        to.planes[0].height = out->planes[0].height;
        if (sfx->out_pitch == 0) {
            to.planes[0].pitch = from.planes[0].width * CFT_PIXEL_BYTES;
        } else {
            to.planes[0].pitch = sfx->out_pitch;
        }
        break;
    }
    default:
        sfx_error(sfx, frm, ALPHA_FORMAT_INVALID_TEXT);
        break;
    }
    if (sfx_uses_video_levels() == 1) {
        prm.table = sfx->table;
    } else {
        prm.table = NULL;
    }
    if (sfx->convert_alpha != NULL) {
        sfx->convert_alpha(&from, &to, &prm);
    }
}

// convert frm into out, through sfx's table where use_table is 1
static void sfxcnv_convert_by_func(SfxHandle *sfx, SfxFrame *frm,
                                   SfxBuffer *out, int use_table)
{
    unsigned char *table;
    SfxBuffer from;
    SfxConvertParam prm;
    memset(&from, 0, sizeof(from));
    sfxcnv_MakeCftSrcBuf(sfx, frm, &from);
    table = use_table == 1 ? sfx->table : NULL;
    prm.table = table;
    prm.work = sfx->work;
    if (sfx_is_bottom_up(sfx) == 1 &&
        sfxcnv_uses_field_converter(sfx, frm) != 1) {
        out->planes[0].address +=
            (out->planes[0].height - 1) * out->planes[0].pitch;
        out->planes[0].pitch = -out->planes[0].pitch;
    }
    if (sfx->convert != NULL) {
        sfx->convert(&from, out, &prm);
    }
}

void sfx_prepare_convert(SfxHandle *sfx, SfxFrame *frm, unsigned char *address,
                         SfxBuffer *out, int x, int y, int width, int height)
{
    frm->width = width;
    frm->height = height;
    sfx_frame_set_origin(frm, x, y);
    out->planes[0].address = address;
    out->planes[0].width = frm->width;
    out->planes[0].height =
        sfxcnv_IsCnvUpHalf(sfx) == 1 ? frm->height / 2 : frm->height;
    // @bug arithmetic: a zero out_pitch defaults to width in pixels, missing
    // the CFT_PIXEL_BYTES multiplier. each row overwrites the last three
    // quarters of the previous row
    out->planes[0].pitch = sfx->out_pitch == 0 ? frm->width : sfx->out_pitch;
    out->format = SFX_BUFFER_PACKED;
}

static void sfxcnv_MakeTable(SfxHandle *sfx, SfxFrame *frm, int kind)
{
    if (sfxcnv_must_make_table(sfx, kind) != 1) {
        return;
    }
    sfx->table_kind = kind;
    switch (kind) {
    case SFX_TABLE_DEPTH:
    case SFX_TABLE_0D:
        sfxz_make_table(sfx->sfxz, frm->movie_frame, sfx->table);
        break;
    case SFX_TABLE_RAMP:
        sfxa_make_ramp_table(sfx->sfxa, frm->movie_frame, sfx->table);
        break;
    case SFX_TABLE_ALPHA3_A:
        sfxa_make_alpha3_table_a(sfx->sfxa, frm->movie_frame, sfx->table);
        break;
    case SFX_TABLE_ALPHA3_B:
        sfxa_make_alpha3_table_b(sfx->sfxa, frm->movie_frame, sfx->table);
        break;
    case SFX_TABLE_USER:
        if (sfx->table_func != NULL) {
            sfx->table_func(sfx->table);
        }
        break;
    case SFX_TABLE_LEVELS:
        sfxcnv_make_levels(sfx->table);
        break;
    default:
        sfx_error(sfx, frm, TABLE_KIND_INVALID_TEXT);
        break;
    }
}

void sfxcnv_make_table(SfxHandle *sfx, SfxFrame *frm, int kind)
{
    sfxcnv_MakeTable(sfx, frm, kind);
}

void sfxcnv_ChkCompoByCbFunc(SfxHandle *sfx, SfxFrame *frm, SfxBuffer *out)
{
    int compo = sfx->compo;
    int kind;
    if (compo == SFX_COMPO_AUTO) {
        sfx->compo = sfxa_get_compo_mode(frm, COMPO_TAG_TEXT);
    }
    // @bug logic: the switch tests compo as it was before SFX_COMPO_AUTO is
    // replaced, so the call that replaces it reports an error and converts
    // nothing
    switch (compo) {
    case SFX_COMPO_OPAQUE:
        if (frm->user_table == 1) {
            goto table;
        }
        sfxcnv_convert_by_func(sfx, frm, out, 0);
        break;
    case SFX_COMPO_FULL_ALPHA:
        sfxcnv_make_table(sfx, frm, SFX_TABLE_LEVELS);
        sfxcnv_convert_by_func(sfx, frm, out, 0);
        sfxcnv_ExecCopyAlphaByCbFunc(sfx, frm, out);
        break;
    case SFX_COMPO_LUMA_KEY:
        sfxcnv_make_table(sfx, frm, SFX_TABLE_RAMP);
        sfxcnv_convert_by_func(sfx, frm, out, 1);
        break;
    case SFX_COMPO_TABLE:
    table:
        sfxcnv_make_table(sfx, frm, SFX_TABLE_USER);
        sfxcnv_convert_by_func(sfx, frm, out, 1);
        break;
    case SFX_COMPO_UPPER_HALF:
        sfxcnv_convert_by_func(sfx, frm, out, 0);
        break;
    case SFX_COMPO_ALPHA3:
    case SFX_COMPO_ALPHA3_A:
    case SFX_COMPO_ALPHA3_B:
        if (sfx->compo == SFX_COMPO_ALPHA3_A) {
            kind = SFX_TABLE_ALPHA3_A;
        } else if (sfx->compo == SFX_COMPO_ALPHA3_B ||
                   frm->compo != SFX_COMPO_ALPHA3_A) {
            kind = SFX_TABLE_ALPHA3_B;
        } else {
            kind = SFX_TABLE_ALPHA3_A;
        }
        sfxcnv_make_table(sfx, frm, kind);
        sfxcnv_convert_by_func(sfx, frm, out, 1);
        break;
    default:
        sfx_error(sfx, frm, COMPO_INVALID_TEXT);
        break;
    }
}

void sfxcnv_convert_fields(SfxHandle *sfx, SfxFrame *frm, SfxBuffer *out)
{
    int pitch;
    int out_height;
    int height = frm->height;
    int half;
    sfx_get_out_size(sfx, &pitch, &out_height);
    sfx_set_out_size(sfx, pitch * 2, height);
    frm->height = frm->height / 2;
    half = height / 2;
    sfx_frame_set_height(frm, half);
    sfx_prepare_convert(sfx, frm, out->planes[0].address, out, 0, 0, frm->width,
                        frm->height);
    sfxcnv_ChkCompoByCbFunc(sfx, frm, out);
    // @hack redundant: the size, set already
    sfx_set_out_size(sfx, pitch * 2, height);
    sfx_frame_set_height(frm, height);
    sfx_frame_skip_lines(frm, half);
    out->planes[0].address += pitch;
    sfx_prepare_convert(sfx, frm, out->planes[0].address, out, 0, 0, frm->width,
                        frm->height);
    sfxcnv_ChkCompoByCbFunc(sfx, frm, out);
    // @bug logic: sfx's size is not set back to pitch and out_height. unless
    // sfx_set_out_size comes first, the next frame is written at twice pitch,
    // or by fields at four times it
}
