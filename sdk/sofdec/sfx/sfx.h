// the SFX library converts a movie's decoded pictures to 32-bit pixels. the
// movie's composition determines the alpha
#ifndef SOFDEC_SFX_SFX_H
#define SOFDEC_SFX_SFX_H
#include <sj.h>

#include "adx/mwerr.h"
#include "sofdec/cft/cft.h"
#include "sofdec/sfx/convert.h"

#ifdef __cplusplus
extern "C" {
#endif

struct SfxzHandle;

#define SFX_HANDLES 8

// a handle's work holds its table, moved up to a boundary of SFX_TABLE_ALIGN,
// and then sfx_cnv_argb8888_int2smp's work of 12 bytes for each pixel of the
// width. that converter moves its work up to a boundary itself
#define SFX_TABLE_ALIGN 32
#define SFX_TABLE_ROOM 0x2000
#define SFX_INT2SMP_WORK_OFFSET (SFX_TABLE_ROOM + SFX_TABLE_ALIGN - 1)
#define SFX_WORK_SIZE(width)                                                   \
    (((width) / 2 + (width)) * 8 +                                             \
     (SFX_INT2SMP_WORK_OFFSET + 2 * (SFX_TABLE_ALIGN - 1)))

// the compositions: how a picture carries its alpha. those that name a table
// convert through it, and the rest through CFT's own. a frame that
// sfx_cnv_argb8888_int2smp converts uses CFT's own tables, whatever its
// composition
// converts nothing: the first frame reports an error, and leaves the handle
// under SFX_COMPO_OPAQUE
#define SFX_COMPO_AUTO 0
// through SFX_TABLE_USER where SfxFrame.user_table is 1
#define SFX_COMPO_OPAQUE 0x11
// color in the upper half of the picture, and alpha in the luma of the lower
#define SFX_COMPO_FULL_ALPHA 0x21
#define SFX_COMPO_LUMA_KEY 0x31 // alpha by luma, through SFX_TABLE_RAMP
// assign an alpha to each of three luma bands. SFX_COMPO_ALPHA3 selects
// SFX_COMPO_ALPHA3_A when SfxFrame.compo requests it, otherwise
// SFX_COMPO_ALPHA3_B
#define SFX_COMPO_ALPHA3 0x41
#define SFX_COMPO_ALPHA3_A 0x51 // through SFX_TABLE_ALPHA3_A
#define SFX_COMPO_ALPHA3_B 0x61 // through SFX_TABLE_ALPHA3_B
#define SFX_COMPO_UPPER_HALF 0x101 // the upper half of the picture alone
#define SFX_COMPO_TABLE 0x1001 // through SFX_TABLE_USER
// no frame is converted under these
#define SFX_COMPO_71 0x71
#define SFX_COMPO_F1 0xf1
#define SFX_COMPO_111 0x111

// the luma of white at video levels, and the scale from them to full ones
#define SFX_VIDEO_WHITE 235
#define SFX_VIDEO_SCALE ((float)CFT_LUMA_WEIGHT)

// a handle caches one table at a time. changing kinds invalidates it. rebuild
// stale ramps and recompute the depth table every frame
#define SFX_TABLE_LEVELS 1 // full-range luma indexed by video luma
#define SFX_TABLE_RAMP 2 // made by sfxa_make_ramp_table
#define SFX_TABLE_ALPHA3_A 4 // made by sfxa_make_alpha3_table_a
#define SFX_TABLE_ALPHA3_B 5 // made by sfxa_make_alpha3_table_b
// the depths, made by sfxz_make_table. no composition asks for either
#define SFX_TABLE_DEPTH 0xb
#define SFX_TABLE_0D 0xd
#define SFX_TABLE_USER 0x15 // made by SfxHandle.table_func
#define SFX_TABLE_KEEP 0x64 // skip table generation

typedef struct SfxFramePlane {
    unsigned char *address;
    int pitch; // in bytes
    int height;
    int unk_c;
} SfxFramePlane;

// a decoded picture to convert
typedef struct SfxFrame {
    // it must be SFD_BUFFER_PLANAR. the layouts 1 and 2 put the whole picture
    // in planes[0], and the converters then read its chroma through null
    int buffer_format;
    SfxFramePlane planes[3]; // luma, then Cb and Cr
    int unk_34[4];
    int width;
    int height;
    int movie_frame; // its number in its movie, from 0
    SJCK sfx_info; // its movie's, as sfx_get_info gives it
    // unk_58 and unk_5c are set to 0. nothing reads them
    int unk_58;
    int unk_5c;
    int pstruct; // SFD_TOP_FIELD, SFD_BOTTOM_FIELD or SFD_FRAME_PICTURE
    int chroma_format; // MPEG-2's code, 1 to 3
    int progressive; // as SfdFrameFormat.progressive
    int unk_6c; // nothing reads it
    int unk_70; // nothing reads it
    int chromapos[2]; // each 0 or 1
    int unk_7c[3];
    unsigned char *sudps; // its SUDPS block (sud.h), or null
    int sudps_size;
    int user_table; // 1 has SFX_COMPO_OPAQUE use SFX_TABLE_USER
    int compo; // its movie's SFX_COMPO_
} SfxFrame;

// the frames to convert a field at a time
#define SFX_FIELDS_NONE 0
#define SFX_FIELDS_ALL 1
#define SFX_FIELDS_BY_SUDPS (-1) // those whose SUDPS block has its D flag

typedef struct SfxHandle {
    int used;
    int compo; // an SFX_COMPO_
    int out_pitch; // in bytes, or 0 before sfx_set_out_size
    int out_height;
    int unk_10; // nothing reads it
    int info_set; // 1 once sfx_set_info has run
    SJCK sfx_info;
    int unk_20;
    struct SfxzHandle *sfxz;
    int unk_28; // set to 1. nothing reads it
    int unk_2c; // set to 0. nothing reads it
    SfxaHandle *sfxa;
    int table_kind; // the SFX_TABLE_ in table, or 0
    unsigned char *table;
    // these are 0x400, 0x800 and 0xc00 bytes into table. nothing reads them
    unsigned char *unk_3c;
    unsigned char *unk_40;
    unsigned char *unk_44;
    int unk_48;
    int unk_4c;
    // all the work sfx_create_handle was given, until the first frame. from
    // then on it is the work of sfx_cnv_argb8888_int2smp, or null where another
    // converter takes the frame
    unsigned char *work;
    int work_size;
    int field_mode; // an SFX_FIELDS_, always SFX_FIELDS_BY_SUDPS
    // 1 has SFX_FIELDS_BY_SUDPS pick no frame. always 0
    int ignores_sudps_fields;
    int unk_60;
    int bottom_up; // 1 writes pictures bottom up. always 0
    SfxConvertFunc convert;
    SfxConvertFunc convert_alpha; // for SFX_COMPO_FULL_ALPHA
    SfxTableFunc table_func;
    int unk_74[8];
} SfxHandle;

// start SFX, and CFT, SUD, SFXZ and SFXA under it, once however often called
void sfx_init_library(void);
// have SFX report its errors to func, with object. sfx_init_library clears it,
// so set it after
void sfx_set_error_func(MW_ERRFN func, void *object);
// return a free handle that works in work, for pictures of width, or null when
// every one is in use. it also returns null, and reports an error, when size is
// less than SFX_WORK_SIZE(width). height isn't read
SfxHandle *sfx_create_handle(unsigned char *work, int size, int width,
                             int height);
void sfx_destroy_handle(SfxHandle *sfx); // a null sfx is ignored
// report message. sfx and frm aren't read
void sfx_error(SfxHandle *sfx, SfxFrame *frm, const char *message);

// after initialization, always returns 1 for video-range luma (16 to 235)
int sfx_uses_video_levels(void);
// always returns 0 in this build, so the converter keeps the fields together
int sfx_keeps_fields(void);

void sfx_set_compo(SfxHandle *sfx, int compo);
// set the size of what the frames after are written into, its pitch in bytes
void sfx_set_out_size(SfxHandle *sfx, int pitch, int height);
void sfx_get_out_size(SfxHandle *sfx, int *pitch, int *height);
void sfx_set_unk_10(SfxHandle *sfx, int value);
int sfx_get_field_mode(SfxHandle *sfx);
int sfx_ignores_sudps_fields(SfxHandle *sfx);
int sfx_is_bottom_up(SfxHandle *sfx);
// give sfx its movie's SFX information, tagged blocks it reads in place. data
// must stay there until it is given another
void sfx_set_info(SfxHandle *sfx, unsigned char *data, int size);
// give what sfx_set_info was given, or null and 0 before it has run
void sfx_get_info(SfxHandle *sfx, unsigned char **data, int *size);

// these cut a frame down to the part to convert. lines and pixels are rounded
// toward 0 to even numbers, since a chroma sample covers two of each

// make frm's planes height lines of luma high. it leaves frm->height alone
void sfx_frame_set_height(SfxFrame *frm, int height);
// drop the top lines of frm's planes
void sfx_frame_skip_lines(SfxFrame *frm, int lines);
// move frm's planes to the pixel (x, y), and drop the lines above it
void sfx_frame_set_origin(SfxFrame *frm, int x, int y);

// these make the tables sfx_cnv_argb8888 converts by, which cft.h lays out

// give colors at full levels, each sample first bent by a curve of SFX's. every
// alpha is 255
void sfx_make_full_table(unsigned char *table);
// give colors at video levels. alpha runs from 0 to 255 as luma does from low
// to high, or from 255 to 0 under SFXA_RAMP_DOWN
void sfx_make_ramp_table(int mode, int low, int high, unsigned char *table);
// each luma band has its own grayscale and alpha. in sfx_make_alpha3_table_a
// the middle and high bands start at 9 and 134. in sfx_make_alpha3_table_b they
// start at 48 and 130. both leave low unscaled, so the resulting alpha is low
// divided by 64
void sfx_make_alpha3_table_a(unsigned char *table, unsigned char low,
                             unsigned char mid, unsigned char high);
void sfx_make_alpha3_table_b(unsigned char *table, unsigned char low,
                             unsigned char mid, unsigned char high);
void sfx_sud_init(void); // start SUD, for sfx_init_library

// fill levels with SFX_TABLE_LEVELS' 256 bytes
__forceinline void sfxcnv_make_levels_inline(unsigned char *levels)
{
    int i;
    for (i = 0; i < CFT_VIDEO_BLACK; i++) {
        levels[i] = 0;
    }
    for (i = CFT_VIDEO_BLACK; i <= SFX_VIDEO_WHITE; i++) {
        levels[i] = (unsigned char)((i - CFT_VIDEO_BLACK) * SFX_VIDEO_SCALE);
    }
    for (i = SFX_VIDEO_WHITE + 1; i < 256; i++) {
        levels[i] = 255;
    }
}

#ifdef __cplusplus
}
#endif

#endif
