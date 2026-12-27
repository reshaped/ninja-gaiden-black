// blend two chroma lines from the same field for each output line. SFX selects
// the C implementation here or its SSE counterpart

#include <math.h>
#include "sofdec/cft/cft.h"
#include "sofdec/sfx/convert.h"
#include "sofdec/cft/int2smp/text.inc"

// the SSE converters' table
unsigned char cft_int2smp_table[CFT_TABLE_SIZE] = {
#include "sofdec/cft/int2smp/cft_int2smp_table.inc"
};

unsigned int cft_int2smp_red[CFT_SAMPLES][CFT_SAMPLES];

unsigned char cft_int2smp_blue[CFT_SAMPLES][CFT_SAMPLES];

unsigned short cft_int2smp_green[CFT_SAMPLES][CFT_GREEN_INDEXES];

unsigned short cft_int2smp_green_index[CFT_SAMPLES][CFT_SAMPLES];

// a green index is twice what the chroma takes from green, plus this, so that
// none is below 0
#define GREEN_INDEX_BIAS 0x134
// the lowest bit of a color in a pixel
#define RED_SHIFT 16
#define GREEN_SHIFT 8

// x clamped to 0 to 255, with a half added so that conversion to int rounds
#define CFT_CLAMP(x) ((x) < 0.0 ? 0.0 : (x) > 255.0 ? 255.0 : (x) + 0.5)

void cft_int2smp_init(void)
{
    int cb;
    int cr;
    int luma;
    int chroma;
    int index;
    double cb_green;
    double gray;
    for (cb = 0; cb < CFT_SAMPLES; cb++) {
        cb_green = (cb - CFT_CHROMA_ZERO) * (2 * CFT_CB_GREEN_WEIGHT);
        for (cr = 0; cr < CFT_SAMPLES; cr++) {
            cft_int2smp_green_index[cb][cr] =
                (int)floor((cr - CFT_CHROMA_ZERO) * (2 * CFT_CR_GREEN_WEIGHT) +
                           cb_green + 0.5) +
                GREEN_INDEX_BIAS;
        }
    }
    for (luma = 0; luma < CFT_SAMPLES; luma++) {
        gray = (luma - CFT_VIDEO_BLACK) * CFT_LUMA_WEIGHT;
        for (chroma = 0; chroma < CFT_SAMPLES; chroma++) {
            // @hack type: narrow red from int to unsigned char before shifting
            cft_int2smp_red[luma][chroma] =
                (unsigned char)(int)CFT_CLAMP(
                    (chroma - CFT_CHROMA_ZERO) * CFT_CR_RED_WEIGHT + gray)
                << RED_SHIFT;
            cft_int2smp_blue[luma][chroma] = (int)CFT_CLAMP(
                (chroma - CFT_CHROMA_ZERO) * CFT_CB_BLUE_WEIGHT + gray);
        }
        // doubled, as the green indexes count half levels
        gray = gray * 2.0;
        for (index = 0; index < CFT_GREEN_INDEXES; index++) {
            cft_int2smp_green[luma][index] =
                (int)CFT_CLAMP((gray - (index - GREEN_INDEX_BIAS)) * 0.5)
                << GREEN_SHIFT;
        }
    }
}

// the mean of a and b weighted by a_eighths and b_eighths, rounded. the
// weights must sum to 8
static __inline int cft_blend(int a, int b, int a_eighths, int b_eighths)
{
    return (a_eighths * a + b_eighths * b + 4) >> 3;
}

// @hack spelling: CFT_WALK_EDGE, CFT_WALK_FIELD and CFT_WALK_LAST are macros
// that work in their caller's locals, where functions are enough. CFT_WALK_EDGE
// converts the two pixels at y into out. the first pixel takes the chroma at u
// and v, and the second takes the mean of that chroma and the next samples,
// rounded up. it steps y, out, u and v past them
#define CFT_WALK_EDGE(y, out, u, v)                                            \
    do {                                                                       \
        luma = *(y)++;                                                         \
        cb = (u)[0];                                                           \
        cr = (v)[0];                                                           \
        *(out) = cft_pixel(luma, cb, cr);                                      \
        (out)++;                                                               \
        luma = *(y)++;                                                         \
        for (i = 0; i < 1; i++)                                                \
            edge_cb = (u)[0];                                                  \
        cb = (edge_cb + (u)[1] + 1) >> 1;                                      \
        edge_cr = (v)[1];                                                      \
        cr = (edge_cr + (v)[0] + 1) >> 1;                                      \
        *(out) = cft_pixel(luma, cb, cr);                                      \
        (out)++;                                                               \
        (u)++;                                                                 \
        (v)++;                                                                 \
    } while (0)
// the same with lines a and b blended for chroma. it steps only y and out
#define CFT_WALK_FIELD(y, out, ua, ub, va, vb, a_eighths, b_eighths)           \
    do {                                                                       \
        luma = *(y)++;                                                         \
        cb = cft_blend((ua)[0], (ub)[0], a_eighths, b_eighths);                \
        cr = cft_blend((va)[0], (vb)[0], a_eighths, b_eighths);                \
        *(out) = cft_pixel(luma, cb, cr);                                      \
        (out)++;                                                               \
        luma = *(y)++;                                                         \
        cb_next = cft_blend((ua)[1], (ub)[1], a_eighths, b_eighths);           \
        cr_next = cft_blend((va)[1], (vb)[1], a_eighths, b_eighths);           \
        cb = (cb + cb_next + 1) >> 1;                                          \
        cr = (cr + cr_next + 1) >> 1;                                          \
        *(out) = cft_pixel(luma, cb, cr);                                      \
        (out)++;                                                               \
    } while (0)
// convert a line's last pair at y into out with one chroma for both. the pair
// is one pixel where the caller's odd is set
#define CFT_WALK_LAST(y, out, last_cb, last_cr)                                \
    do {                                                                       \
        luma = *(y)++;                                                         \
        cb = (last_cb);                                                        \
        cr = (last_cr);                                                        \
        *(out) = cft_pixel(luma, cb, cr);                                      \
        (out)++;                                                               \
        if (!odd) {                                                            \
            luma = *(y)++;                                                     \
            *(out) = cft_pixel(luma, cb, cr);                                  \
            (out)++;                                                           \
        }                                                                      \
    } while (0)

// lines 0 and 1, and any past the last whole step, take one chroma line each
static void cft_c_Ycc420plnToArgb8888Int2smp(CftYcc420 *from, CftArgb *to)
{
    unsigned char *y0;
    unsigned char *y1;
    unsigned char *y2;
    unsigned char *y3;
    unsigned char *u0;
    unsigned char *u1;
    unsigned char *u2;
    unsigned char *u3;
    unsigned char *v0;
    unsigned char *v1;
    unsigned char *v2;
    unsigned char *v3;
    unsigned int *out0;
    unsigned int *out1;
    unsigned int *out2;
    unsigned int *out3;
    int width;
    int line;
    int odd;
    int y_skip;
    int uv_skip;
    int y_step_skip;
    int uv_step_skip;
    // @hack type: out_skip and out_step_skip are unsigned. dividing them and
    // the pitch by sizeof uses unsigned arithmetic. address wraparound
    // preserves negative pitches. the signed form uses ints and CFT_PIXEL_BYTES
    unsigned int out_skip;
    unsigned int out_step_skip;
    unsigned int pairs;
    unsigned int pair;
    int luma;
    // @hack type: cb, cr, cb_next and cr_next use unsigned int, although int
    // works for all four
    unsigned int cb;
    unsigned int cr;
    unsigned int cb_next;
    unsigned int cr_next;
    int edge_cb;
    int edge_cr;
    unsigned int i;
    unsigned int pixels;
    CftArgb *to_copy;
    {
        const unsigned char *bytes_from = (const unsigned char *)&to;
        unsigned char *bytes_to = (unsigned char *)&to_copy;
        for (i = 0; i < sizeof(to_copy); i++) {
            bytes_to[i] = bytes_from[i];
        }
    }
    cft_set_own_name(OWN_NAME_TEXT);
    out0 = (unsigned int *)to_copy->data;
    y0 = from->planes[0];
    u0 = from->planes[1];
    v0 = from->planes[2];
    width = to_copy->width;
    odd = width & 1;
    // @hack spelling: a byte loop copies width into pairs, then a one-pass loop
    // adds odd. pairs = (width + odd) >> 1 covers both steps
    pixels = width;
    {
        const unsigned char *bytes_from = (const unsigned char *)&pixels;
        unsigned char *bytes_to = (unsigned char *)&pairs;
        for (i = 0; i < sizeof(pairs); i++) {
            bytes_to[i] = bytes_from[i];
        }
    }
    for (i = 1; i > 0; i--) {
        pairs += odd;
    }
    pairs >>= 1;
    y_skip = from->pitches[0] - width;
    uv_skip = from->pitches[1] - pairs;
    out_skip = to->pitch - width * CFT_PIXEL_BYTES;
    y_step_skip = from->pitches[0] * CFT_STEP_LINES - width;
    uv_step_skip = from->pitches[1] * (CFT_STEP_LINES / 2) - pairs;
    out_step_skip = to->pitch * CFT_STEP_LINES - width * CFT_PIXEL_BYTES;
    for (line = 0;
         line < (CFT_EDGE_LINES < to->height ? CFT_EDGE_LINES : to->height);
         ++line) {
        for (pair = pairs - 1; pair > 0; pair--) {
            CFT_WALK_EDGE(y0, out0, u0, v0);
        }
        CFT_WALK_LAST(y0, out0, u0[0], v0[0]);
        u0++;
        v0++;
        y0 += y_skip;
        u0 += uv_skip;
        v0 += uv_skip;
        out0 += out_skip / sizeof(unsigned int);
    }
    // a step from luma line 4k + 2 blends chroma lines 2k to 2k + 3
    out1 = out0 + to->pitch / sizeof(unsigned int);
    out2 = out0 + to->pitch / sizeof(unsigned int) * 2;
    out3 = out0 + to->pitch / sizeof(unsigned int) * 3;
    y1 = y0 + from->pitches[0];
    y2 = y0 + from->pitches[0] * 2;
    y3 = y0 + from->pitches[0] * 3;
    u0 = from->planes[1];
    u1 = u0 + from->pitches[1];
    u2 = u0 + from->pitches[1] * 2;
    u3 = u0 + from->pitches[1] * 3;
    v0 = from->planes[2];
    v1 = v0 + from->pitches[2];
    v2 = v0 + from->pitches[2] * 2;
    v3 = v0 + from->pitches[2] * 3;
    for (; line + CFT_STEP_LINES - 1 < to->height; line += CFT_STEP_LINES) {
        for (pair = pairs - 1; pair > 0; pair--) {
            CFT_WALK_FIELD(y0, out0, u0, u2, v0, v2, 5, 3);
            CFT_WALK_FIELD(y1, out1, u1, u3, v1, v3, 7, 1);
            CFT_WALK_FIELD(y2, out2, u0, u2, v0, v2, 1, 7);
            CFT_WALK_FIELD(y3, out3, u1, u3, v1, v3, 3, 5);
            u0++;
            v0++;
            u1++;
            v1++;
            u2++;
            v2++;
            u3++;
            v3++;
        }
        CFT_WALK_LAST(y0, out0, cft_blend(u0[0], u2[0], 5, 3),
                      cft_blend(v0[0], v2[0], 5, 3));
        CFT_WALK_LAST(y1, out1, cft_blend(u1[0], u3[0], 7, 1),
                      cft_blend(v1[0], v3[0], 7, 1));
        CFT_WALK_LAST(y2, out2, cft_blend(u0[0], u2[0], 1, 7),
                      cft_blend(v0[0], v2[0], 1, 7));
        CFT_WALK_LAST(y3, out3, cft_blend(u1[0], u3[0], 3, 5),
                      cft_blend(v1[0], v3[0], 3, 5));
        u0++;
        v0++;
        u1++;
        v1++;
        u2++;
        v2++;
        u3++;
        v3++;
        y0 += y_step_skip;
        y1 += y_step_skip;
        y2 += y_step_skip;
        y3 += y_step_skip;
        u0 += uv_step_skip;
        u1 += uv_step_skip;
        u2 += uv_step_skip;
        u3 += uv_step_skip;
        v0 += uv_step_skip;
        v1 += uv_step_skip;
        v2 += uv_step_skip;
        v3 += uv_step_skip;
        out0 += out_step_skip / sizeof(unsigned int);
        out1 += out_step_skip / sizeof(unsigned int);
        out2 += out_step_skip / sizeof(unsigned int);
        out3 += out_step_skip / sizeof(unsigned int);
    }
    for (; line < to->height; ++line) {
        for (pair = pairs - 1; pair > 0; pair--) {
            CFT_WALK_EDGE(y0, out0, u0, v0);
        }
        CFT_WALK_LAST(y0, out0, u0[0], v0[0]);
        u0++;
        v0++;
        y0 += y_skip;
        u0 += uv_skip;
        v0 += uv_skip;
        out0 += out_skip / sizeof(unsigned int);
    }
}

void sfx_cnv_argb8888_int2smp(SfxBuffer *from, SfxBuffer *to,
                              SfxConvertParam *prm)
{
    CftArgb dst;
    CftYcc420 src;
    unsigned char *work;
    src.planes[0] = from->planes[0].address;
    src.planes[1] = from->planes[1].address;
    src.planes[2] = from->planes[2].address;
    src.pitches[0] = from->planes[0].pitch;
    src.pitches[1] = from->planes[1].pitch;
    src.pitches[2] = from->planes[2].pitch;
    dst.data = to->planes[0].address;
    dst.width = to->planes[0].width;
    dst.height = to->planes[0].height;
    dst.pitch = to->planes[0].pitch;
    work = prm->work;
    if (cft_get_mode()) {
        cft_Ycc420plnToArgb8888Int1smp(&src, &dst, cft_int2smp_table, work);
        return;
    }
    if (cft_has_sse() && cft_pictures_fit_sse(&src, &dst)) {
        cft_sse_Ycc420plnToArgb8888Int2smp(&src, &dst, cft_int2smp_table, work);
        return;
    }
    cft_c_Ycc420plnToArgb8888Int2smp(&src, &dst);
}
