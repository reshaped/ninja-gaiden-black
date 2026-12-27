// SSE conversion for interlaced frames. each chroma sample covers two lines of
// its field

#include <mmintrin.h>
#include "sofdec/cft/cft.h"
#include "sofdec/cft/int1smp_sse/text.inc"
#include "sofdec/cft/int1smp_sse/values.inc"

// round the pixel width up to a whole run, then halve it for chroma
static __inline int cft_chroma_width(__m64 unused, int width)
{
    return ((width + CFT_SSE_RUN - 1) & ~(CFT_SSE_RUN - 1)) >> 1;
}

// a half in 64ths, in each of four shorts
const unsigned __int64 cft_sse_int1smp_round = ROUND_64THS;

// clang-format off
// word_index selects two Cb samples in mm2 and two Cr samples in mm3. sum their
// table entries with the rounding constant, the first pair in mm6 and the
// second in mm7. the upper 24 bits of edx must be zero
#define CHROMA_SUMS(word_index) \
    __asm { pextrw eax, mm2, word_index } \
    __asm { mov dl, al } \
    __asm { movq mm6, qword ptr [esi+edx*8+CFT_TABLE_CB] } \
    __asm { shr eax, 0x8 } \
    __asm { movq mm7, qword ptr [esi+eax*8+CFT_TABLE_CB] } \
    __asm { pextrw eax, mm3, word_index } \
    __asm { mov dl, al } \
    __asm { paddw mm6, qword ptr [esi+edx*8+CFT_TABLE_CR] } \
    __asm { shr eax, 0x8 } \
    __asm { paddw mm7, qword ptr [esi+eax*8+CFT_TABLE_CR] } \
    __asm { paddw mm6, qword ptr cft_sse_int1smp_round } \
    __asm { paddw mm7, qword ptr cft_sse_int1smp_round }
// convert the two pixels of word word_index of luma, both with sum's chroma.
// store them offset bytes into the run's line at out
#define CONVERT_PAIR(sum, luma, word_index, out, offset) \
    __asm { movq mm4, sum } \
    __asm { movq mm5, sum } \
    __asm { pextrw eax, luma, word_index } \
    __asm { mov dl, al } \
    __asm { paddw mm4, qword ptr [esi+edx*8] } \
    __asm { shr eax, 0x8 } \
    __asm { paddw mm5, qword ptr [esi+eax*8] } \
    __asm { psraw mm4, CFT_TABLE_FRACTION_BITS } \
    __asm { psraw mm5, CFT_TABLE_FRACTION_BITS } \
    __asm { packuswb mm4, mm5 } \
    __asm { mov edi, out } \
    __asm { movq qword ptr [edi+ecx*8+offset], mm4 }
// convert four pixels per line using the two chroma samples in chroma_word.
// left and right select the luma words in mm0 for out0 and mm1 for out1
// @bug logic: the last pair on out1 reuses the first sample in mm6. the second
// sample is in mm7. cft_get_mode returns 0 so the game skips this converter
#define CONVERT_WORD(chroma_word, left, right, offset) \
    CHROMA_SUMS(chroma_word) \
    CONVERT_PAIR(mm6, mm0, left, out0, offset) \
    CONVERT_PAIR(mm6, mm1, left, out1, offset) \
    CONVERT_PAIR(mm7, mm0, right, out0, offset+0x8) \
    CONVERT_PAIR(mm6, mm1, right, out1, offset+0x8)
// convert y0 and y1 to out0 and out1 using the shared chroma lines u and v
// @bug arithmetic: with cft_int2smp_table, 127 luma and Cb pairs give a blue
// sum above 32767. all have luma >= 236 and Cb >= 244. the 16-bit sum wraps
// negative and blue clamps to 0 instead of 255
// @asm operand: load table and the line pointers from the stack and compare ecx
// with chroma_width in memory
#define CONVERT_TWO_LINES(runs) \
    __asm { xor edx, edx } \
    __asm { mov esi, table } \
    __asm { mov ecx, 0x0 } \
    __asm { runs: } \
    __asm { mov edi, u } \
    __asm { movq mm2, qword ptr [edi+ecx*1] } \
    __asm { mov edi, v } \
    __asm { movq mm3, qword ptr [edi+ecx*1] } \
    __asm { mov edi, y0 } \
    __asm { movq mm0, qword ptr [edi+ecx*2] } \
    __asm { mov edi, y1 } \
    __asm { movq mm1, qword ptr [edi+ecx*2] } \
    CONVERT_WORD(0, 0, 1, 0x00) \
    CONVERT_WORD(1, 2, 3, 0x10) \
    __asm { mov edi, y0 } \
    __asm { movq mm0, qword ptr [edi+ecx*2+0x8] } \
    __asm { mov edi, y1 } \
    __asm { movq mm1, qword ptr [edi+ecx*2+0x8] } \
    CONVERT_WORD(2, 0, 1, 0x20) \
    CONVERT_WORD(3, 2, 3, 0x30) \
    __asm { add ecx, CFT_SSE_RUN / 2 } \
    __asm { cmp ecx, chroma_width } \
    __asm { jl runs } \
    __asm { emms }
// clang-format on

void cft_sse_Ycc420plnToArgb8888Int1smp(CftYcc420 *from, CftArgb *to,
                                        unsigned char *table,
                                        unsigned char *work)
{
    unsigned char *y0;
    unsigned char *u;
    unsigned char *v;
    unsigned char *y1;
    unsigned char *out0;
    unsigned char *out1;
    int chroma_width;
    int height;
    int y_skip;
    int out_skip;
    int line;
    cft_set_own_name(OWN_NAME_TEXT);
    height = (to->height + CFT_STEP_LINES - 1) & ~(CFT_STEP_LINES - 1);
    // @hack spelling: the call passes cft_chroma_width an MMX value that it
    // doesn't read. writing the same rounding and halving here gives
    // chroma_width without the call
    chroma_width = cft_chroma_width(_mm_setzero_si64(), to->width);
    // from a step's second line to the next step's first
    y_skip = from->pitches[0] * (CFT_STEP_LINES - 1);
    out_skip = to->pitch * (CFT_STEP_LINES - 1);
    y0 = from->planes[0];
    u = from->planes[1];
    v = from->planes[2];
    out0 = to->data;
    y1 = y0 + from->pitches[0] * 2;
    out1 = to->data + to->pitch * 2;
    for (line = 0; line < height; line += CFT_STEP_LINES) {
        // luma lines 4k and 4k + 2, which take chroma line 2k
        CONVERT_TWO_LINES(even_runs);
        u += from->pitches[1];
        v += from->pitches[1];
        y0 += from->pitches[0];
        y1 += from->pitches[0];
        out0 += to->pitch;
        out1 += to->pitch;
        // luma lines 4k + 1 and 4k + 3, which take chroma line 2k + 1
        CONVERT_TWO_LINES(odd_runs);
        u += from->pitches[1];
        v += from->pitches[1];
        y0 += y_skip;
        y1 += y_skip;
        out0 += out_skip;
        out1 += out_skip;
    }
}
