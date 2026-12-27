// choose the SFX converters a frame needs and run them

#include <stddef.h>
#include "sofdec/sfx/convert.h"
#include "sofdec/sfx/sfx.h"
#include "sofdec/sud.h"

void sfx_convert_frame(SfxHandle *sfx, SfxFrame *frm, SfxBuffer *out)
{
    SfxConvertFunc convert;
    unsigned char *work;
    sfx->work = NULL;
    work = sfx->table + SFX_INT2SMP_WORK_OFFSET;
    if (sfxcnv_uses_field_converter(sfx, frm) == 1) {
        convert = sfx_cnv_argb8888_fields;
    } else if (sud_has_flag_i(frm->sudps, frm->sudps_size) == 1) {
        sfx->work = work;
        convert = sfx_cnv_argb8888_int2smp;
    } else {
        convert = sfx_cnv_argb8888;
    }
    sfx_set_cnv_func(sfx, convert);
    sfx_set_alpha_func(sfx, sfx_cnv_alpha);
    sfx_set_sfxa_table_func(sfx, sfx_make_ramp_table);
    sfx_set_sfxa_alpha3_func_b(sfx, sfx_make_alpha3_table_b);
    sfx_set_sfxa_alpha3_func_a(sfx, sfx_make_alpha3_table_a);
    sfx_set_table_func(sfx, sfx_make_full_table);
    if (sfx_converts_by_field(sfx, frm) == 1) {
        sfxcnv_convert_fields(sfx, frm, out);
    } else {
        sfxcnv_ChkCompoByCbFunc(sfx, frm, out);
    }
}
