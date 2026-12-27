// SFX handle management and frame cropping

#include <sj.h>
#include <stddef.h>
#include <string.h>
#include "adx/mwerr.h"
#include "sofdec/cft/cft.h"
#include "sofdec/sfx/sfx.h"
#include "sofdec/sfx/sfxa.h"
#include "sofdec/sfx/sfxz.h"
#include "sofdec/sfx/sfx/text.inc"

typedef struct SfxLibrary {
    int handles_used; // nothing reads it
    int handles_max;
    MW_ERRFN error_func;
    void *error_object;
    int error_count; // nothing reads it
    int video_levels; // what sfx_uses_video_levels returns
    SfxHandle handles[SFX_HANDLES];
    int unk_4b8[4];
} SfxLibrary;

const char *sfx_version = NULL; // nothing reads it

int sfx_init_count = 0; // 1 once SFX is started

int sfx_keep_fields = 0;

SfxLibrary sfx_lib;

static __inline void sfx_report_error(const char *message)
{
    sfx_lib.error_count++;
    if (sfx_lib.error_func != NULL) {
        sfx_lib.error_func(sfx_lib.error_object, message);
    }
}

static __inline void sfx_plane_skip_lines(SfxFramePlane *plane, int lines)
{
    plane->address += plane->pitch * lines;
    plane->height -= lines;
}

static __inline void sfx_plane_set_origin(SfxFramePlane *plane, int x, int y)
{
    plane->address += plane->pitch * y + x;
    plane->height -= y;
}

void sfx_set_error_func(MW_ERRFN func, void *object)
{
    sfx_lib.error_func = func;
    sfx_lib.error_object = object;
}

static void sfx_InitHn(SfxHandle *sfx, unsigned char *work, int size)
{
    memset(sfx, 0, sizeof(*sfx));
    // @hack redundant: the fields set to 0, which the memset cleared
    sfx->compo = SFX_COMPO_AUTO;
    sfx->out_pitch = 0;
    sfx->out_height = 0;
    sfx->unk_28 = 1;
    sfx->unk_2c = 0;
    sfx->table_kind = 0;
    sfx->table = (unsigned char *)(((int)work + SFX_TABLE_ALIGN - 1) &
                                   ~(SFX_TABLE_ALIGN - 1));
    sfx->unk_3c = sfx->table + 0x400;
    sfx->unk_40 = sfx->unk_3c + 0x400;
    sfx->unk_44 = sfx->unk_40 + 0x400;
    sfx->work = work;
    sfx->work_size = size;
    sfx->field_mode = SFX_FIELDS_BY_SUDPS;
    sfx->bottom_up = 0;
    sfx->used = 1;
}

void sfx_destroy_handle(SfxHandle *sfx)
{
    SfxaHandle *sfxa;
    if (sfx == NULL) {
        return;
    }
    sfxa = sfx->sfxa;
    sfx->used = 0;
    sfxz_destroy_handle(sfx->sfxz);
    sfxa_destroy_handle(sfxa);
    sfx_lib.handles_used--;
}

void sfx_error(SfxHandle *sfx, SfxFrame *frm, const char *message)
{
    sfx_report_error(message);
}

int sfx_uses_video_levels(void)
{
    return sfx_lib.video_levels;
}

int sfx_keeps_fields(void)
{
    return sfx_keep_fields;
}

SfxHandle *sfx_create_handle(unsigned char *work, int size, int width,
                             int height)
{
    SfxHandle *sfx = NULL;
    SfxzHandle *sfxz;
    SfxaHandle *sfxa;
    int i;
    for (i = 0; i < sfx_lib.handles_max; i++) {
        SfxHandle *handle = &sfx_lib.handles[i];
        if (handle->used == 0) {
            sfx = handle;
            break;
        }
    }
    if (sfx == NULL) {
        return NULL;
    }
    if (size < SFX_WORK_SIZE(width)) {
        sfx_report_error(WORK_SIZE_SHORT_TEXT);
        return NULL;
    }
    sfx_InitHn(sfx, work, size);
    sfxz = sfxz_create_handle();
    if (sfxz == NULL) {
        sfx_report_error(SFXZ_HANDLE_FAILED_TEXT);
        sfx_destroy_handle(sfx);
        return NULL;
    }
    sfx->sfxz = sfxz;
    sfxa = sfxa_create_handle();
    if (sfxa == NULL) {
        sfx_error(NULL, NULL, SFXA_HANDLE_FAILED_TEXT);
        sfx_destroy_handle(sfx);
        return NULL;
    }
    sfx->sfxa = sfxa;
    sfx_lib.handles_used++;
    return sfx;
}

void sfx_init_library(void)
{
    if (sfx_init_count >= 1) {
        return;
    }
    memset(&sfx_lib, 0, sizeof(sfx_lib));
    sfx_version = VERSION_TEXT;
    sfx_lib.handles_max = SFX_HANDLES;
    sfx_lib.video_levels = 1;
    cft_init();
    sfx_sud_init();
    sfxz_init_library();
    sfxa_init_library();
    sfx_init_count++;
    sfx_keep_fields = 0;
}

void sfx_set_out_size(SfxHandle *sfx, int pitch, int height)
{
    sfx->out_pitch = pitch;
    sfx->out_height = height;
}

void sfx_get_out_size(SfxHandle *sfx, int *pitch, int *height)
{
    *pitch = sfx->out_pitch;
    *height = sfx->out_height;
}

void sfx_set_unk_10(SfxHandle *sfx, int value)
{
    sfx->unk_10 = value;
}

void sfx_set_info(SfxHandle *sfx, unsigned char *data, int size)
{
    SJCK info;
    SJCK found;
    SfxzHandle *sfxz = sfx->sfxz;
    sfx->sfx_info.data = data;
    sfx->sfx_info.len = size;
    info.data = data;
    info.len = size;
    // @hack redundant: the test. a failed search sets found to null and 0
    if (SJ_SearchTag(&info, SFXZ_TAG_TEXT, SFX_END_TAG_TEXT, &found) == NULL) {
        sfxz_set_inf(sfxz, NULL, 0);
    } else {
        sfxz_set_inf(sfxz, found.data, found.len);
    }
    sfx->info_set = 1;
}

void sfx_get_info(SfxHandle *sfx, unsigned char **data, int *size)
{
    if (sfx->info_set != 1) {
        *data = NULL;
        *size = 0;
        return;
    }
    *data = sfx->sfx_info.data;
    *size = sfx->sfx_info.len;
}

int sfx_get_field_mode(SfxHandle *sfx)
{
    return sfx->field_mode;
}

int sfx_ignores_sudps_fields(SfxHandle *sfx)
{
    return sfx->ignores_sudps_fields;
}

int sfx_is_bottom_up(SfxHandle *sfx)
{
    return sfx->bottom_up;
}

void sfx_frame_set_height(SfxFrame *frm, int height)
{
    height = height / 2 * 2;
    frm->planes[0].height = height;
    frm->planes[1].height = height / 2;
    frm->planes[2].height = height / 2;
}

void sfx_frame_skip_lines(SfxFrame *frm, int lines)
{
    lines = lines / 2 * 2;
    sfx_plane_skip_lines(&frm->planes[0], lines);
    sfx_plane_skip_lines(&frm->planes[1], lines / 2);
    sfx_plane_skip_lines(&frm->planes[2], lines / 2);
}

void sfx_frame_set_origin(SfxFrame *frm, int x, int y)
{
    y = y / 2 * 2;
    x = x / 2 * 2;
    sfx_plane_set_origin(&frm->planes[0], x, y);
    sfx_plane_set_origin(&frm->planes[1], x / 2, y / 2);
    sfx_plane_set_origin(&frm->planes[2], x / 2, y / 2);
}

void sfx_set_compo(SfxHandle *sfx, int compo)
{
    sfx->compo = compo;
}
