// alpha lookup tables, RGB and YCbCr conversion matrices and alpha conversion

#include <stddef.h>
#include "sofdec/cft/cft.h"
#include "sofdec/sfx/convert.h"
#include "sofdec/sfx/sfx.h"
#include "sofdec/sfx/sfxa.h"

#define ALPHA_BYTE 3 // of a pixel

#define TABLE_SCALE 64 // a table's entries are in 64ths
#define ALPHA_OPAQUE (255 * TABLE_SCALE)

// BT.601's weights of a sample at video levels on each color, in 64ths
#define LUMA_WEIGHT (CFT_LUMA_WEIGHT * TABLE_SCALE)
#define CB_BLUE_WEIGHT (CFT_CB_BLUE_WEIGHT * TABLE_SCALE)
#define CB_GREEN_WEIGHT (CFT_CB_GREEN_WEIGHT * TABLE_SCALE)
#define CR_GREEN_WEIGHT (CFT_CR_GREEN_WEIGHT * TABLE_SCALE)
#define CR_RED_WEIGHT (CFT_CR_RED_WEIGHT * TABLE_SCALE)

// a sample's share of a pixel's colors and alpha
typedef struct SfxArgbEntry {
    short blue;
    short green;
    short red;
    short alpha;
} SfxArgbEntry;

// a converter's table: a run of entries for each sample, by its value
typedef struct SfxArgbTable {
    SfxArgbEntry y[256];
    SfxArgbEntry cb[256];
    SfxArgbEntry cr[256];
} SfxArgbTable;

// the matrix from RGB to YCbCr at full levels, by rows of Y, Cb and Cr
double sfx_rgb_to_ycc[9] = {
#include "sofdec/sfx/alpha/sfx_rgb_to_ycc.inc"
};

// the same at video levels, which nothing reads
double sfx_rgb_to_video_ycc[9] = {
#include "sofdec/sfx/alpha/sfx_rgb_to_video_ycc.inc"
};

// the runs of the table sfx_make_full_table makes
SfxArgbEntry *sfx_full_table_y = NULL;
SfxArgbEntry *sfx_full_table_cb = NULL;
SfxArgbEntry *sfx_full_table_cr = NULL;

// the value to convert in place of each value of Cb
unsigned char sfx_full_curve_cb[256] = {0};

// the inverse of sfx_rgb_to_ycc in 64ths, by rows of red, green and blue
double sfx_ycc_to_rgb[9] = {0};

// luma's and Cr's curves, as sfx_full_curve_cb is Cb's
unsigned char sfx_full_curve_y[256] = {0};
unsigned char sfx_full_curve_cr[256] = {0};

// write src's luma into the alpha of dst's pixels
static void sfx_alpha_copy(CftYcc420 *src, CftArgb *dst)
{
    int height = dst->height;
    int width = dst->width;
    int to_step = dst->pitch - width * CFT_PIXEL_BYTES;
    int from_step = src->pitches[0] - width;
    unsigned char *to = dst->data + ALPHA_BYTE;
    unsigned char *from = src->planes[0];
    int x, y;
    for (y = 0; y < height; y++) {
        for (x = 0; x < width; x++) {
            *to = *from;
            from++;
            to += CFT_PIXEL_BYTES;
        }
        to += to_step;
        from += from_step;
    }
}

// the same, with each luma looked up in table
static void sfx_alpha_copy_by_table(CftYcc420 *src, CftArgb *dst,
                                    unsigned char *table)
{
    int height = dst->height;
    int width = dst->width;
    int to_step = dst->pitch - width * CFT_PIXEL_BYTES;
    int from_step = src->pitches[0] - width;
    unsigned char *to = dst->data + ALPHA_BYTE;
    unsigned char *from = src->planes[0];
    int x, y;
    for (y = 0; y < height; y++) {
        for (x = 0; x < width; x++) {
            *to = table[*from];
            from++;
            to += CFT_PIXEL_BYTES;
        }
        to += to_step;
        from += from_step;
    }
}

void sfx_make_ramp_table(int mode, int low, int high, unsigned char *table)
{
    SfxArgbTable *runs = (SfxArgbTable *)table;
    SfxArgbEntry *y = runs->y;
    SfxArgbEntry *cb = runs->cb;
    SfxArgbEntry *cr = runs->cr;
    int i;
    double scale;
    int range;
    short value;
    for (i = 0; i < 256; i++) {
        value = (short)((i - CFT_VIDEO_BLACK) * LUMA_WEIGHT + 0.5);
        y[i].blue = value;
        y[i].green = value;
        y[i].red = value;
        cb[i].blue = (short)((i - CFT_CHROMA_ZERO) * CB_BLUE_WEIGHT + 0.5);
        cb[i].green = (short)(0.5 - (i - CFT_CHROMA_ZERO) * CB_GREEN_WEIGHT);
        cb[i].red = 0;
        cb[i].alpha = 0;
        cr[i].blue = 0;
        cr[i].green = (short)(0.5 - (i - CFT_CHROMA_ZERO) * CR_GREEN_WEIGHT);
        cr[i].red = (short)((i - CFT_CHROMA_ZERO) * CR_RED_WEIGHT + 0.5);
        cr[i].alpha = 0;
    }
    range = high - low;
    scale = 255.0 / range;
    if (mode == SFXA_RAMP_DOWN) {
        for (i = 0; i < 256; i++) {
            if (i < low) {
                y[i].alpha = ALPHA_OPAQUE;
            } else if (i > high) {
                y[i].alpha = 0;
            } else {
                y[i].alpha =
                    (short)((int)((range - (i - low)) * scale) * TABLE_SCALE);
            }
        }
    } else {
        for (i = 0; i < 256; i++) {
            if (i < low) {
                y[i].alpha = 0;
            } else if (i > high) {
                y[i].alpha = ALPHA_OPAQUE;
            } else {
                y[i].alpha = (short)((int)((i - low) * scale) * TABLE_SCALE);
            }
        }
    }
}

// fill a table's chroma runs, at video levels
static __forceinline void sfx_make_chroma_runs(SfxArgbEntry *cb,
                                               SfxArgbEntry *cr)
{
    int i;
    for (i = 0; i < 256; i++) {
        cb[i].blue = (short)((i - CFT_CHROMA_ZERO) * CB_BLUE_WEIGHT + 0.5);
        cb[i].green = (short)(0.5 - (i - CFT_CHROMA_ZERO) * CB_GREEN_WEIGHT);
        cb[i].red = 0;
        cb[i].alpha = 0;
        cr[i].blue = 0;
        cr[i].green = (short)(0.5 - (i - CFT_CHROMA_ZERO) * CR_GREEN_WEIGHT);
        cr[i].red = (short)((i - CFT_CHROMA_ZERO) * CR_RED_WEIGHT + 0.5);
        cr[i].alpha = 0;
    }
}

// the bands of sfx_make_alpha3_table_a, by the luma each starts at
#define A_MID 9
#define A_HIGH 134
// where the middle band's gray rises from black, and the high one's falls to
// it. each changes by 255 over A_SPAN of luma
#define A_MID_BLACK 16.0
#define A_HIGH_BLACK 251.0
#define A_SPAN 110

void sfx_make_alpha3_table_a(unsigned char *table, unsigned char low,
                             unsigned char mid, unsigned char high)
{
    SfxArgbTable *runs = (SfxArgbTable *)table;
    SfxArgbEntry *y = runs->y;
    SfxArgbEntry *cb = runs->cb;
    SfxArgbEntry *cr = runs->cr;
    double level;
    int i;
    short value;
    sfx_make_chroma_runs(cb, cr);
    for (i = 0; i < A_MID; i++) {
        y[i].blue = 0;
        y[i].green = 0;
        y[i].red = 0;
        // @bug arithmetic: omitting the scale factor of 64 reduces the output
        // alpha to low >> 6. SFXA always passes 0 for low
        y[i].alpha = low;
    }
    for (i = A_MID; i < A_HIGH; i++) {
        level = i - A_MID_BLACK;
        level = level < 0.0 ? 0.0 : level > 255.0 ? 255.0 : level;
        value = (short)(level * (255.0 / A_SPAN * TABLE_SCALE) + 0.5);
        y[i].blue = value;
        y[i].green = value;
        y[i].red = value;
        y[i].alpha = mid * TABLE_SCALE;
    }
    for (i = A_HIGH; i < 256; i++) {
        level = A_HIGH_BLACK - i;
        level = level < 0.0 ? 0.0 : level > 255.0 ? 255.0 : level;
        value = (short)(level * (255.0 / A_SPAN * TABLE_SCALE) + 0.5);
        y[i].blue = value;
        y[i].green = value;
        y[i].red = value;
        y[i].alpha = high * TABLE_SCALE;
    }
}

// the bands of sfx_make_alpha3_table_b, by the luma each starts at
#define B_MID 48
#define B_HIGH 130
#define B_LOW_COLOR (-1160) // darker than black
// luma at which the middle band starts rising from black
#define B_MID_BLACK 68.0
#define B_MID_SPAN 55
// luma at which the high band's gray fades to black
#define B_HIGH_BLACK 247.0
#define B_HIGH_SPAN 111

void sfx_make_alpha3_table_b(unsigned char *table, unsigned char low,
                             unsigned char mid, unsigned char high)
{
    SfxArgbTable *runs = (SfxArgbTable *)table;
    SfxArgbEntry *y = runs->y;
    SfxArgbEntry *cb = runs->cb;
    SfxArgbEntry *cr = runs->cr;
    double level;
    int i;
    short value;
    sfx_make_chroma_runs(cb, cr);
    for (i = 0; i < B_MID; i++) {
        y[i].blue = B_LOW_COLOR;
        y[i].green = B_LOW_COLOR;
        y[i].red = B_LOW_COLOR;
        // @bug arithmetic: low isn't scaled, as in sfx_make_alpha3_table_a
        y[i].alpha = low;
    }
    for (i = B_MID; i < B_HIGH; i++) {
        level = i - B_MID_BLACK;
        level = level < 0.0 ? 0.0 : level > 255.0 ? 255.0 : level;
        value = (short)(level * (255.0 / B_MID_SPAN * TABLE_SCALE) + 0.5);
        y[i].blue = value;
        y[i].green = value;
        y[i].red = value;
        y[i].alpha = mid * TABLE_SCALE;
    }
    for (i = B_HIGH; i < 256; i++) {
        level = B_HIGH_BLACK - i;
        level = level < 0.0 ? 0.0 : level > 255.0 ? 255.0 : level;
        value = (short)(level * (255.0 / B_HIGH_SPAN * TABLE_SCALE) + 0.5);
        y[i].blue = value;
        y[i].green = value;
        y[i].red = value;
        y[i].alpha = high * TABLE_SCALE;
    }
}

// luma's curve rises by 1 for every two values over its middle, and faster at
// both ends. chroma's rises by 1 for every three about CFT_CHROMA_ZERO, and
// runs straight from there to 0 and to 255
static void sfx_make_full_curves(void)
{
    int i, n, end;
    i = 0;
    n = 0;
    while (i < 16) {
        sfx_full_curve_y[i++] = n++;
        sfx_full_curve_y[i++] = n;
        n += 2;
    }
    for (; i < 176; i += 2) {
        sfx_full_curve_y[i] = n;
        sfx_full_curve_y[i + 1] = n;
        n++;
    }
    for (; i < 192; i++) {
        sfx_full_curve_y[i] = n++;
    }
    for (; i < 256; i++) {
        sfx_full_curve_y[i] = n < 255 ? n : 255;
        n += 2;
    }
    for (i = CFT_CHROMA_ZERO, n = CFT_CHROMA_ZERO; i > 104; i -= 3) {
        sfx_full_curve_cb[i] = n;
        sfx_full_curve_cr[i] = n;
        sfx_full_curve_cb[i - 1] = n;
        sfx_full_curve_cr[i - 1] = n;
        sfx_full_curve_cb[i - 2] = n;
        sfx_full_curve_cr[i - 2] = n;
        n--;
    }
    for (end = i; i >= 0; i--) {
        sfx_full_curve_cb[i] = n * i / end;
        sfx_full_curve_cr[i] = n * i / end;
    }
    for (i = CFT_CHROMA_ZERO, n = CFT_CHROMA_ZERO; i < 152; i += 3) {
        sfx_full_curve_cb[i] = n;
        sfx_full_curve_cr[i] = n;
        sfx_full_curve_cb[i + 1] = n;
        sfx_full_curve_cr[i + 1] = n;
        sfx_full_curve_cb[i + 2] = n;
        sfx_full_curve_cr[i + 2] = n;
        n++;
    }
    for (end = i; i <= 255; i++) {
        sfx_full_curve_cb[i] = n + (i - end) * (255 - n) / (255 - end);
        sfx_full_curve_cr[i] = n + (i - end) * (255 - n) / (255 - end);
    }
}

// set inverse to the inverse of m, in 64ths
static void sfx_matrix_invert(double *m, double *inverse)
{
    double a = m[0], b = m[1], c = m[2];
    double d = m[3], e = m[4], f = m[5];
    double g = m[6], h = m[7], k = m[8];
    // @hack spelling: the products are evaluated in a different order than they
    // appear in the determinant
    double dh = d * h;
    double fg = f * g;
    double ek = e * k;
    double eg = e * g;
    double dk = d * k;
    double fh = f * h;
    double p, q, inverse_det;
    p = a * ek;
    p += b * fg;
    p += c * dh;
    q = a * fh;
    q += b * dk;
    q += c * eg;
    inverse_det = 1.0 / (p - q);
    inverse[0] = (ek - fh) * inverse_det * TABLE_SCALE;
    inverse[1] = (b * k - c * h) * inverse_det * -TABLE_SCALE;
    inverse[2] = (b * f - c * e) * inverse_det * TABLE_SCALE;
    inverse[3] = (dk - fg) * inverse_det * -TABLE_SCALE;
    inverse[4] = (a * k - c * g) * inverse_det * TABLE_SCALE;
    inverse[5] = (a * f - c * d) * inverse_det * -TABLE_SCALE;
    inverse[6] = (dh - eg) * inverse_det * TABLE_SCALE;
    inverse[7] = (a * h - b * g) * inverse_det * -TABLE_SCALE;
    inverse[8] = (a * e - b * d) * inverse_det * TABLE_SCALE;
}

void sfx_cnv_alpha(SfxBuffer *from, SfxBuffer *to, SfxConvertParam *prm)
{
    CftArgb dst;
    CftYcc420 src;
    sfx_buffers_to_cft(from, to, &src, &dst);
    if (prm->table == NULL) {
        sfx_alpha_copy(&src, &dst);
    } else {
        sfx_alpha_copy_by_table(&src, &dst, prm->table);
    }
}

static void sfx_make_full_runs(void)
{
    SfxArgbEntry *y;
    SfxArgbEntry *cb;
    SfxArgbEntry *cr;
    int i;
    sfx_matrix_invert(sfx_rgb_to_ycc, sfx_ycc_to_rgb);
    // @hack spelling: the pointers are loaded in Cb, Y, Cr order
    cb = sfx_full_table_cb;
    y = sfx_full_table_y;
    cr = sfx_full_table_cr;
    for (i = 0; i < 256; i++) {
        y[i].red = (short)(sfx_full_curve_y[i] * sfx_ycc_to_rgb[0] + 0.5);
        y[i].green = (short)(sfx_full_curve_y[i] * sfx_ycc_to_rgb[3] + 0.5);
        y[i].blue = (short)(sfx_full_curve_y[i] * sfx_ycc_to_rgb[6] + 0.5);
        y[i].alpha = ALPHA_OPAQUE;
        // @hack type: the subtraction uses CFT_CHROMA_ZERO as a double
        cb[i].red = (short)((sfx_full_curve_cb[i] - (double)CFT_CHROMA_ZERO) *
                                sfx_ycc_to_rgb[1] +
                            0.5);
        cb[i].green = (short)((sfx_full_curve_cb[i] - (double)CFT_CHROMA_ZERO) *
                                  sfx_ycc_to_rgb[4] +
                              0.5);
        cb[i].blue = (short)((sfx_full_curve_cb[i] - (double)CFT_CHROMA_ZERO) *
                                 sfx_ycc_to_rgb[7] +
                             0.5);
        cb[i].alpha = 0;
        cr[i].red = (short)((sfx_full_curve_cr[i] - (double)CFT_CHROMA_ZERO) *
                                sfx_ycc_to_rgb[2] +
                            0.5);
        cr[i].green = (short)((sfx_full_curve_cr[i] - (double)CFT_CHROMA_ZERO) *
                                  sfx_ycc_to_rgb[5] +
                              0.5);
        cr[i].blue = (short)((sfx_full_curve_cr[i] - (double)CFT_CHROMA_ZERO) *
                                 sfx_ycc_to_rgb[8] +
                             0.5);
        cr[i].alpha = 0;
    }
}

void sfx_make_full_table(unsigned char *table)
{
    SfxArgbTable *runs = (SfxArgbTable *)table;
    sfx_full_table_y = runs->y;
    sfx_full_table_cb = runs->cb;
    sfx_full_table_cr = runs->cr;
    sfx_make_full_curves();
    sfx_make_full_runs();
}
