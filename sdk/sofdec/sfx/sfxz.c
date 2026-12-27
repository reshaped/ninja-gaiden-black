// the SFXZ library builds a depth table indexed by luma. a ramp maps luma to
// z over the picture's range. the handle's near and far planes turn each z
// into a depth

#include <sj.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "sofdec/sfx/sfx.h"
#include "sofdec/sfx/sfxz.h"
#include "sofdec/sfx/sfxz/text.inc"

#define Z_FAR 0x7fffffff // z at the far plane, in 31 bits

// the bands of a ramp, by the luma each starts at. below the first, z is 0
#define RAMP_NEAR 9 // the range's near end
#define RAMP_START 17 // a rise toward its far end
#define RAMP_END 224 // its far end
#define RAMP_FAR 240 // Z_FAR

// fills table with the depths of the 256 values of z
typedef void (*SfxzTableFunc)(unsigned int *z, float znear, float zfar,
                              void *table);

// a block of the SFX information, found by its tag
typedef struct SfxzTag {
    // 1 once the block has been looked for, found or not
    // @hack type: volatile int instead of plain int
    volatile int set;
    SJCK chunk; // its contents, null where none was found
    int unk_c;
} SfxzTag;

struct SfxzHandle {
    int used;
    int depth; // 16 for 16-bit depths, else 24-bit ones. it stays 0
    SfxzTag inf; // SFXZ's block of the SFX information
    SfxzTag hdr; // the header block in it, which nothing reads
    SfxzTag frm; // the frame block in it, with a record for each frame
    int unk_38;
    // the projection's near and far planes, which stay 0
    float znear;
    float zfar;
    SfxzTableFunc table_func; // makes the depths, where it isn't null
    int unk_48; // set to 0. nothing reads it
};

typedef struct SfxzLibrary {
    int handles_used; // nothing reads it
    // 1 to make a depth the top bits of z, whatever the planes. it stays 0
    int linear;
    int handles_max;
    SfxzHandle handles[SFXZ_HANDLES];
} SfxzLibrary;

SfxzLibrary sfxz_lib;

// return the contents of the block tagged tag in the frame block, or null
static unsigned char *sfxz_frame_block_find(SfxzHandle *sfxz, const char *tag)
{
    SJCK block;
    SJCK found;
    if (sfxz->frm.set != 1 || sfxz->frm.chunk.data == NULL) {
        return NULL;
    }
    block.data = sfxz->frm.chunk.data;
    block.len = sfxz->frm.chunk.len;
    SJ_SearchTag(&block, tag, SFX_END_TAG_TEXT, &found);
    return found.data;
}

void sfxz_destroy_handle(SfxzHandle *sfxz)
{
    if (sfxz == NULL) {
        return;
    }
    sfxz->used = 0;
    sfxz_lib.handles_used--;
}

// find the header and frame blocks in sfxz's block of the SFX information
static void sfxz_read_inf(SfxzHandle *sfxz)
{
    SJCK inf;
    SJCK found;
    if (sfxz->inf.chunk.data == NULL) {
        sfxz->hdr.set = 1;
        sfxz->hdr.chunk.data = NULL;
        sfxz->hdr.chunk.len = 0;
        sfxz->frm.set = 1;
        sfxz->frm.chunk.data = NULL;
        sfxz->frm.chunk.len = 0;
        return;
    }
    inf.data = sfxz->inf.chunk.data;
    inf.len = sfxz->inf.chunk.len;
    SJ_SearchTag(&inf, HEADER_TAG_TEXT, SFX_END_TAG_TEXT, &found);
    sfxz->hdr.set = 1;
    sfxz->hdr.chunk = found;
    SJ_SearchTag(&inf, FRAME_TAG_TEXT, SFX_END_TAG_TEXT, &found);
    sfxz->frm.set = 1;
    sfxz->frm.chunk = found;
}

// fill z with the ramp whose range runs from near_end to far_end
static void sfxz_make_ramp(unsigned int *z, unsigned int near_end,
                           unsigned int far_end)
{
    int i;
    if (far_end == Z_FAR + 1U) {
        far_end = Z_FAR;
    }
    if (near_end == Z_FAR + 1U) {
        near_end = Z_FAR;
    }
    for (i = 0; i < RAMP_NEAR; i++) {
        z[i] = 0;
    }
    for (i = RAMP_NEAR; i < RAMP_START; i++) {
        z[i] = near_end;
    }
    // @hack redundant: the rising ramp also handles equal endpoints
    if (near_end == far_end) {
        for (i = RAMP_START; i < RAMP_END; i++) {
            z[i] = near_end;
        }
    } else {
        for (i = RAMP_START; i < RAMP_END; i++) {
            z[i] = near_end + (i - RAMP_START) * ((far_end - near_end) /
                                                  (RAMP_END - RAMP_START));
        }
    }
    for (i = RAMP_END; i < RAMP_FAR; i++) {
        z[i] = far_end;
    }
    for (i = RAMP_FAR; i < 256; i++) {
        z[i] = Z_FAR;
    }
}

// the same for luma at video levels, whose values are first brought up to full
// ones. it works in the 0x500 bytes after z
static void sfxz_make_video_ramp(unsigned int *z, unsigned int near_end,
                                 unsigned int far_end)
{
    unsigned int *ramp = z + 256;
    unsigned char *levels = (unsigned char *)(ramp + 256);
    int i;
    sfxcnv_make_levels_inline(levels);
    if (far_end == Z_FAR + 1U) {
        far_end = Z_FAR;
    }
    if (near_end == Z_FAR + 1U) {
        near_end = Z_FAR;
    }
    for (i = 0; i < RAMP_NEAR; i++) {
        ramp[i] = 0;
    }
    for (i = RAMP_NEAR; i < RAMP_START; i++) {
        ramp[i] = near_end;
    }
    // @hack redundant: a loop for equal ends, as there
    if (near_end == far_end) {
        for (i = RAMP_START; i < RAMP_END; i++) {
            ramp[i] = near_end;
        }
    } else {
        for (i = RAMP_START; i < RAMP_END; i++) {
            ramp[i] = near_end + (i - RAMP_START) * ((far_end - near_end) /
                                                     (RAMP_END - RAMP_START));
        }
    }
    for (i = RAMP_END; i < RAMP_FAR; i++) {
        ramp[i] = far_end;
    }
    for (i = RAMP_FAR; i < 256; i++) {
        ramp[i] = Z_FAR;
    }
    for (i = 0; i < 256; i++) {
        z[i] = ramp[levels[i]];
    }
}

SfxzHandle *sfxz_create_handle(void)
{
    SfxzHandle *sfxz = NULL;
    int i;
    for (i = 0; i < sfxz_lib.handles_max; i++) {
        SfxzHandle *handle = &sfxz_lib.handles[i];
        if (handle->used == 0) {
            sfxz = handle;
            break;
        }
    }
    if (sfxz == NULL) {
        return NULL;
    }
    // @hack spelling: depth is initialized after znear, zfar and table_func,
    // out of declaration order
    sfxz->znear = 0.0F;
    sfxz->zfar = 0.0F;
    sfxz->table_func = NULL;
    sfxz->unk_48 = 0;
    sfxz->depth = 0;
    sfxz_lib.handles_used++;
    sfxz->used = 1;
    return sfxz;
}

void sfxz_set_inf(SfxzHandle *sfxz, unsigned char *data, int size)
{
    sfxz->inf.set = 1;
    sfxz->inf.chunk.data = data;
    sfxz->inf.chunk.len = size;
    sfxz_read_inf(sfxz);
}

// set *near_end and *far_end to the ends of frame's range of z, or to 0 and
// Z_FAR where the information gives no size of a record. a record is text,
// three hexadecimal numbers whose last two are the ends
void sfxz_get_range(SfxzHandle *sfxz, int frame, unsigned int *near_end,
                    unsigned int *far_end)
{
    unsigned char *text;
    int size;
    int number;
    unsigned int record_near;
    unsigned int record_far;
    text = sfxz_frame_block_find(sfxz, RECORD_SIZE_TAG_TEXT);
    if (text == NULL) {
        *near_end = 0;
        *far_end = Z_FAR;
        return;
    }
    sscanf((char *)text, RECORD_SIZE_FORMAT_TEXT, &size);
    text = sfxz_frame_block_find(sfxz, RECORDS_TAG_TEXT);
    if (text == NULL) {
        // @bug uninitialized: a frame block with a record size but no records
        // leaves *far_end unset. the table still uses it
        *near_end = Z_FAR;
        return;
    }
    sscanf((char *)text + frame * size, RECORD_FORMAT_TEXT, &number,
           &record_near, &record_far);
    *near_end = record_near;
    *far_end = record_far;
}

// a depth is f / (f - n) * (1 - n / z) of its largest value, with z scaled so
// that Z_FAR is f. a z of 0 is raised to 1, in the ramp itself
static void sfxz_make_z16(SfxzHandle *sfxz, unsigned int *z,
                          unsigned short *table)
{
    float znear = sfxz->znear;
    float zfar = sfxz->zfar;
    int i;
    if (sfxz_lib.linear == 1) {
        for (i = 0; i < 256; i++) {
            table[i] = (unsigned short)(z[i] >> 15);
        }
    } else {
        double n = znear;
        double f = zfar;
        double q = f * (1.0 / (f - n));
        double c = 65535.0 * q;
        double d = q * n * 65535.0;
        for (i = 0; i < 256; i++) {
            if (z[i] == 0) {
                z[i] = 1;
            }
            table[i] = (unsigned short)(c - d / (z[i] * f / Z_FAR));
        }
    }
}

// the same in 24 bits, at the top of each word
static void sfxz_make_z24(SfxzHandle *sfxz, unsigned int *z,
                          unsigned int *table)
{
    float znear = sfxz->znear;
    float zfar = sfxz->zfar;
    int i;
    if (sfxz_lib.linear == 1) {
        for (i = 0; i < 256; i++) {
            table[i] = (z[i] & 0xffffff80) << 1;
        }
    } else {
        double n = znear;
        double f = zfar;
        double q = f * (1.0 / (f - n));
        double c = 16777215.0 * q;
        double d = q * n * 16777215.0;
        for (i = 0; i < 256; i++) {
            if (z[i] == 0) {
                z[i] = 1;
            }
            table[i] = (unsigned int)(c - d / (z[i] * f / Z_FAR)) << 8;
        }
    }
}

void sfxz_init_library(void)
{
    memset(&sfxz_lib, 0, sizeof(sfxz_lib));
    sfxz_lib.handles_max = SFXZ_HANDLES;
    // @hack redundant: linear, which the memset cleared
    sfxz_lib.linear = 0;
}

// @hack spelling: far_end precedes near_end here. sfxz_make_ramp takes the
// endpoints in reverse order
static void sfxz_make_z_table(SfxzHandle *sfxz, unsigned int far_end,
                              unsigned int near_end, void *table)
{
    unsigned int *z = (unsigned int *)table + 256;
    memset(table, 0, 256 * sizeof(unsigned int));
    if (sfx_uses_video_levels() == 1) {
        sfxz_make_video_ramp(z, near_end, far_end);
    } else {
        sfxz_make_ramp(z, near_end, far_end);
    }
    if (sfxz->table_func == NULL) {
        if (sfxz->depth == 16) {
            sfxz_make_z16(sfxz, z, table);
        } else {
            sfxz_make_z24(sfxz, z, table);
        }
    } else {
        sfxz->table_func(z, sfxz->znear, sfxz->zfar, table);
    }
}

void sfxz_make_table(SfxzHandle *sfxz, int frame, void *table)
{
    unsigned int far_end;
    unsigned int near_end;
    sfxz_get_range(sfxz, frame, &near_end, &far_end);
    sfxz_make_z_table(sfxz, far_end, near_end, table);
}
