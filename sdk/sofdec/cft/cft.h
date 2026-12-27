// CFT converts planar YCbCr 4:2:0 pictures to 32-bit ARGB
#ifndef SOFDEC_CFT_CFT_H
#define SOFDEC_CFT_CFT_H

#include <stdlib.h>

#ifdef __cplusplus
extern "C" {
#endif

// a picture whose chroma planes are half as wide and half as high as its luma.
// its width and height are those of the CftArgb it is converted into
typedef struct CftYcc420 {
    unsigned char *planes[3]; // luma, Cb and Cr
    int pitches[3]; // in bytes
    int unk_18; // nothing reads it
} CftYcc420;

// a picture of 32-bit pixels: blue, green, red and alpha from the low byte
typedef struct CftArgb {
    unsigned char *data; // the top line
    int width;
    int height;
    int pitch; // in bytes, and negative where the picture lies bottom up
    int unk_10; // nothing reads it
    int unk_14; // nothing reads it
} CftArgb;

#define CFT_PIXEL_BYTES 4
#define CFT_SAMPLES 256 // the values a luma or a chroma sample takes

// the SSE and MMX tables hold 256 luma entries followed by 256 Cb and 256 Cr
// entries. each entry contributes four signed shorts in blue, green, red and
// alpha order, with six fractional bits. add the three contributions per
// channel, shift right by six and clamp to 0..255. the 16-bit sums can wrap
// negative before clamping
#define CFT_TABLE_CB 0x800 // the byte where Cb's entries start
#define CFT_TABLE_CR 0x1000 // and where Cr's do
#define CFT_TABLE_SIZE 0x1800
#define CFT_TABLE_FRACTION_BITS 6

// BT.601's video levels, and how much of a color a step of luma or chroma
// makes. green falls as either chroma rises
#define CFT_VIDEO_BLACK 16 // the luma of black
#define CFT_CHROMA_ZERO 128 // the chroma of a gray
#define CFT_LUMA_WEIGHT 1.164
#define CFT_CB_BLUE_WEIGHT 2.017
#define CFT_CB_GREEN_WEIGHT 0.392
#define CFT_CR_GREEN_WEIGHT 0.813
#define CFT_CR_RED_WEIGHT 1.596

// cft_pixel's tables. red's, blue's and green's hold a color already shifted to
// its place in the pixel
#define CFT_GREEN_INDEXES 1024 // cft_int2smp_green_index stays below it
extern unsigned int cft_int2smp_red[CFT_SAMPLES][CFT_SAMPLES]; // [y][v]
extern unsigned char cft_int2smp_blue[CFT_SAMPLES][CFT_SAMPLES]; // [y][u]
// [y][cft_int2smp_green_index[u][v]]
extern unsigned short cft_int2smp_green[CFT_SAMPLES][CFT_GREEN_INDEXES];
extern unsigned short cft_int2smp_green_index[CFT_SAMPLES][CFT_SAMPLES];

// the pixel of luma y, Cb u and Cr v, with an alpha of 0. cft_init must have
// filled the tables
__inline unsigned int cft_pixel(int y, int u, int v)
{
    return cft_int2smp_green[y][cft_int2smp_green_index[u][v]] |
           cft_int2smp_red[y][v] | cft_int2smp_blue[y][u];
}

// fill the tables that cft_pixel reads
void cft_init(void);
void cft_init_hook(void); // empty in this build. cft_init calls it
void cft_int2smp_init(void); // fills them for cft_init
// each returns 1, since the Xbox's processor has both
int cft_has_sse(void);
int cft_has_mmx(void);
// each converter gives its own name here, and nothing reads it
void cft_set_own_name(const char *name);
// the mode stays at 0. a nonzero mode would make sfx_cnv_argb8888_int2smp call
// cft_Ycc420plnToArgb8888Int1smp
int cft_get_mode(void);

// the converters of interlaced pictures. lines alternate between two fields in
// luma and in chroma, and a luma line takes its chroma from its own field. each
// needs a to->pitch that is a multiple of CFT_PIXEL_BYTES.
//
// pictures fit for SSE have a to->width that is a multiple of CFT_SSE_RUN but
// not 0, and a to->height that is a multiple of CFT_STEP_LINES. to->pitch,
// negative or not, spans at least a line's bytes
#define CFT_SSE_RUN 16 // the pixels an SSE converter takes at a time
#define CFT_SSE_ALIGNMENT 16 // in bytes, of from's planes and to->data
#define CFT_STEP_LINES 4 // the luma lines converted at a time, 2 a field
#define CFT_EDGE_LINES 2 // the luma lines before the steps, or after them

// returns 1 where the pictures are fit for SSE, and from's planes and to->data
// all start on CFT_SSE_ALIGNMENT boundaries, else 0. a to->width of 0 passes
// too
__forceinline int cft_pictures_fit_sse(CftYcc420 *from, CftArgb *to)
{
    return (((unsigned int)from->planes[0] | (unsigned int)from->planes[1] |
             (unsigned int)from->planes[2] | (unsigned int)to->data) &
            (CFT_SSE_ALIGNMENT - 1)) == 0 &&
           (to->height & (CFT_STEP_LINES - 1)) == 0 &&
           (to->width & (CFT_SSE_RUN - 1)) == 0 &&
           // @hack redundant: the pitch test rounds to->width up to a multiple
           // of CFT_SSE_RUN, but the test above passes only such multiples.
           // to->width alone gives the same value
           abs(to->pitch) >=
               ((to->width + CFT_SSE_RUN - 1) & ~(CFT_SSE_RUN - 1)) *
                   CFT_PIXEL_BYTES;
}

// convert with each chroma sample repeated over two pixels of two lines of its
// field. luma line n takes chroma line n / 4 * 2 + n % 2. to->width must be at
// least 1, and from's two chroma pitches equal. work is not read.
//
// pictures that cft_pictures_fit_sse passes go to the SSE converter below, with
// table. the others are converted through cft_init's tables, with an alpha of
// 0, and table is not read
void cft_Ycc420plnToArgb8888Int1smp(CftYcc420 *from, CftArgb *to,
                                    unsigned char *table, unsigned char *work);
// the same through table, for pictures fit for SSE. a quarter of the pixels
// come out with the wrong chroma: in the lower two of every four lines, the
// last two of every four pixels take the chroma of the first two
void cft_sse_Ycc420plnToArgb8888Int1smp(CftYcc420 *from, CftArgb *to,
                                        unsigned char *table,
                                        unsigned char *work);
// convert through table, for pictures fit for SSE of 4 lines or more. chroma is
// interpolated between the two nearest lines of its field, and between two
// samples of a line. the top two luma lines and the bottom two take one chroma
// line each. from its first 32-byte boundary on, work must hold 12 bytes for
// each pixel of a line
void cft_sse_Ycc420plnToArgb8888Int2smp(CftYcc420 *from, CftArgb *to,
                                        unsigned char *table,
                                        unsigned char *work);

#ifdef __cplusplus
}
#endif

#endif
