// whole-frame conversion to ARGB8888 using SSE or MMX, with SFX entry points

#include <stddef.h>
#include "sofdec/cft/cft.h"
#include "sofdec/sfx/convert.h"
#include "sofdec/cft/argb8888/text.inc"

// the chroma samples of a run, which make 16 pixels of each of two lines
#define RUN_SAMPLES 8

// the table of a converter whose prm->table is null
unsigned char cft_default_table[CFT_TABLE_SIZE] = {
#include "sofdec/cft/argb8888/cft_default_table.inc"
};

// clang-format off
// ecx indexes the first chroma sample in this run. load upper luma into mm0 and
// mm1, lower luma into mm2 and mm3, Cb into mm4 and Cr into mm5. edi and ebx
// point to the two output lines
// @asm operand: load y0, y1, u, v, out0 and out1 from the stack into the
// specified registers
#define LOAD_RUN() \
    __asm { mov edi, y0 } \
    __asm { movq mm0, qword ptr [edi+ecx*2] } \
    __asm { movq mm1, qword ptr [edi+ecx*2+0x8] } \
    __asm { mov edi, y1 } \
    __asm { movq mm2, qword ptr [edi+ecx*2] } \
    __asm { movq mm3, qword ptr [edi+ecx*2+0x8] } \
    __asm { mov edi, u } \
    __asm { movq mm4, qword ptr [edi+ecx] } \
    __asm { mov edi, v } \
    __asm { movq mm5, qword ptr [edi+ecx] } \
    __asm { mov edi, out0 } \
    __asm { mov ebx, out1 }
// add the luma table entry indexed by eax to sum and store the pixel at dest
#define STORE_PIXEL(sum, dest) \
    __asm { paddw sum, qword ptr [esi+eax*8] } \
    __asm { psraw sum, CFT_TABLE_FRACTION_BITS } \
    __asm { packuswb sum, sum } \
    __asm { movd dword ptr [dest], sum }

// leave the low or high byte of a word of samples in eax. edx must hold 0xff
#define SSE_LOW(samples, word_index) \
    __asm { pextrw eax, samples, word_index } \
    __asm { and eax, edx }
#define SSE_HIGH(samples, word_index) \
    __asm { pextrw eax, samples, word_index } \
    __asm { shr eax, 0x8 }
// convert a 2x2 block. TAKE_CHROMA selects the shared chroma sample from
// chroma_word. luma_word selects two pixels each from upper and lower. write
// both rows at offset bytes from the start of the run
#define SSE_SQUARE(TAKE_CHROMA, chroma_word, upper, lower, luma_word, offset) \
    TAKE_CHROMA(mm4, chroma_word) \
    __asm { movq mm7, qword ptr [esi+eax*8+CFT_TABLE_CB] } \
    TAKE_CHROMA(mm5, chroma_word) \
    __asm { paddw mm7, qword ptr [esi+eax*8+CFT_TABLE_CR] } \
    __asm { movq mm6, mm7 } \
    SSE_LOW(upper, luma_word) \
    STORE_PIXEL(mm6, edi+ecx*8+offset) \
    __asm { movq mm6, mm7 } \
    SSE_HIGH(upper, luma_word) \
    STORE_PIXEL(mm6, edi+ecx*8+offset+0x4) \
    __asm { movq mm6, mm7 } \
    SSE_LOW(lower, luma_word) \
    STORE_PIXEL(mm6, ebx+ecx*8+offset) \
    SSE_HIGH(lower, luma_word) \
    STORE_PIXEL(mm7, ebx+ecx*8+offset+0x4)

// take a byte of samples into eax by MMX alone. edx must hold 0xff. bytes 4 to
// 7 pass through mm6
#define MMX_BYTE_0(samples) \
    __asm { movd eax, samples } \
    __asm { and eax, edx }
#define MMX_LOW_BYTE(samples, shift) \
    __asm { movd eax, samples } \
    __asm { shr eax, shift } \
    __asm { and eax, edx }
#define MMX_BYTE_1(samples) MMX_LOW_BYTE(samples, 0x8)
#define MMX_BYTE_2(samples) MMX_LOW_BYTE(samples, 0x10)
#define MMX_BYTE_3(samples) MMX_LOW_BYTE(samples, 0x18)
#define MMX_HIGH_BYTE(samples, shift) \
    __asm { movq mm6, samples } \
    __asm { psrlq mm6, shift } \
    __asm { movd eax, mm6 } \
    __asm { and eax, edx }
#define MMX_BYTE_4(samples) MMX_HIGH_BYTE(samples, 0x20)
#define MMX_BYTE_5(samples) MMX_HIGH_BYTE(samples, 0x28)
#define MMX_BYTE_6(samples) MMX_HIGH_BYTE(samples, 0x30)
#define MMX_BYTE_7(samples) \
    __asm { movq mm6, samples } \
    __asm { psrlq mm6, 0x38 } \
    __asm { movd eax, mm6 }
// MMX version of SSE_SQUARE. the TAKE macros select individual sample bytes
#define MMX_SQUARE(TAKE_CHROMA, upper, lower, TAKE_LEFT, TAKE_RIGHT, offset) \
    TAKE_CHROMA(mm4) \
    __asm { movq mm7, qword ptr [esi+eax*8+CFT_TABLE_CB] } \
    TAKE_CHROMA(mm5) \
    __asm { paddw mm7, qword ptr [esi+eax*8+CFT_TABLE_CR] } \
    TAKE_LEFT(upper) \
    __asm { movq mm6, mm7 } \
    STORE_PIXEL(mm6, edi+ecx*8+offset) \
    TAKE_RIGHT(upper) \
    __asm { movq mm6, mm7 } \
    STORE_PIXEL(mm6, edi+ecx*8+offset+0x4) \
    TAKE_LEFT(lower) \
    __asm { movq mm6, mm7 } \
    STORE_PIXEL(mm6, ebx+ecx*8+offset) \
    TAKE_RIGHT(lower) \
    STORE_PIXEL(mm7, ebx+ecx*8+offset+0x4)

// step a pointer by the bytes in step, both on the stack
#define STEP(pointer, step) \
    __asm { mov eax, pointer } \
    __asm { add eax, step } \
    __asm { mov pointer, eax }
// step to the next pair of lines, and go on to pairs while one is left
// @asm operand: the assembly steps the pointers and line_pairs on the stack
#define NEXT_PAIR(pairs) \
    STEP(y0, y_step) \
    STEP(y1, y_step) \
    STEP(v, v_pitch) \
    STEP(u, u_pitch) \
    STEP(out0, out_step) \
    STEP(out1, out_step) \
    __asm { mov eax, line_pairs } \
    __asm { dec eax } \
    __asm { mov line_pairs, eax } \
    __asm { jne pairs }
// clang-format on

// convert planar YCbCr to ARGB with user_table in the format from cft.h. luma
// lines 2k and 2k + 1 share chroma line k. in the output, pair_pitch steps
// between line pairs and odd_offset steps from the first line to the second
// within a pair. both offsets are in bytes. each run reads RUN_SAMPLES chroma
// samples, including the last run. to->width and to->height must be at least 2
void cft_sse_Ycc420plnToArgb8888UserTable(CftYcc420 *from, CftArgb *to,
                                          unsigned char *user_table,
                                          int odd_offset, int pair_pitch)
{
    unsigned char *y0;
    unsigned char *y1;
    unsigned char *u;
    unsigned char *v;
    unsigned char *out0;
    unsigned char *out1;
    unsigned char *table;
    int half_width;
    int line_pairs;
    int y_step;
    int u_pitch;
    int v_pitch;
    int out_step;
    cft_set_own_name(SSE_OWN_NAME_TEXT);
    // @hack spelling: the assembly could read user_table directly
    table = user_table;
    y0 = from->planes[0];
    y1 = from->planes[0] + from->pitches[0];
    u = from->planes[1];
    v = from->planes[2];
    out0 = to->data;
    out1 = to->data + odd_offset;
    half_width = to->width / 2;
    line_pairs = to->height / 2;
    y_step = from->pitches[0] * 2;
    // @hack spelling: v_pitch gets its value before u_pitch. the two
    // assignments could swap
    v_pitch = from->pitches[2];
    u_pitch = from->pitches[1];
    // @hack spelling: pair_pitch copied into out_step, where the assembly could
    // name pair_pitch
    out_step = pair_pitch;
    // @bug arithmetic: with cft_default_table, 123 luma and Cb pairs give a
    // blue sum above 32767. all have luma >= 236 and Cb >= 244. the 16-bit sum
    // wraps negative and blue clamps to 0 instead of 255
    // @asm operand: load table and half_width from the stack and compare ecx
    // with half_width in memory
    // clang-format off
    __asm {
        mov edx, 0xff
        mov esi, table
        mov ebx, half_width
    pairs:
        mov ecx, 0x0
    runs:
    }
    LOAD_RUN();
    SSE_SQUARE(SSE_LOW, 0, mm0, mm2, 0, 0x00);
    SSE_SQUARE(SSE_HIGH, 0, mm0, mm2, 1, 0x08);
    SSE_SQUARE(SSE_LOW, 1, mm0, mm2, 2, 0x10);
    SSE_SQUARE(SSE_HIGH, 1, mm0, mm2, 3, 0x18);
    SSE_SQUARE(SSE_LOW, 2, mm1, mm3, 0, 0x20);
    SSE_SQUARE(SSE_HIGH, 2, mm1, mm3, 1, 0x28);
    SSE_SQUARE(SSE_LOW, 3, mm1, mm3, 2, 0x30);
    SSE_SQUARE(SSE_HIGH, 3, mm1, mm3, 3, 0x38);
    __asm {
        mov edi, y0
        prefetcht0 byte ptr [edi+ecx*2+0x10]
        add ecx, RUN_SAMPLES
        cmp ecx, half_width
        jl runs
    }
    NEXT_PAIR(pairs);
    __asm { emms }
    // clang-format on
}

// cft_sse_Ycc420plnToArgb8888UserTable by MMX alone
void cft_mmx_Ycc420plnToArgb8888UserTable(CftYcc420 *from, CftArgb *to,
                                          unsigned char *user_table,
                                          int odd_offset, int pair_pitch)
{
    unsigned char *y0;
    unsigned char *y1;
    unsigned char *u;
    unsigned char *v;
    unsigned char *out0;
    unsigned char *out1;
    unsigned char *table;
    int half_width;
    int line_pairs;
    int y_step;
    int u_pitch;
    int v_pitch;
    int out_step;
    cft_set_own_name(MMX_OWN_NAME_TEXT);
    // @hack spelling: the assembly could read user_table directly
    table = user_table;
    y0 = from->planes[0];
    y1 = from->planes[0] + from->pitches[0];
    u = from->planes[1];
    v = from->planes[2];
    out0 = to->data;
    out1 = to->data + odd_offset;
    half_width = to->width / 2;
    line_pairs = to->height / 2;
    y_step = from->pitches[0] * 2;
    // @hack spelling: v_pitch gets its value before u_pitch. the two
    // assignments could swap
    v_pitch = from->pitches[2];
    u_pitch = from->pitches[1];
    // @hack spelling: pair_pitch copied into out_step, where the assembly could
    // name pair_pitch
    out_step = pair_pitch;
    // @bug logic: the squares of chroma samples 3, 5 and 7 of each run take the
    // sample before. nothing in the game runs this converter, as cft_has_sse
    // returns 1
    // @bug arithmetic: sums wrap as in cft_sse_Ycc420plnToArgb8888UserTable
    // @asm operand: the assembly loads table and half_width from the stack, and
    // compares ecx with half_width there
    // clang-format off
    __asm {
        mov edx, 0xff
        mov esi, table
        mov ebx, half_width
    pairs:
        mov ecx, 0x0
    runs:
    }
    LOAD_RUN();
    MMX_SQUARE(MMX_BYTE_0, mm0, mm2, MMX_BYTE_0, MMX_BYTE_1, 0x00);
    MMX_SQUARE(MMX_BYTE_1, mm0, mm2, MMX_BYTE_2, MMX_BYTE_3, 0x08);
    MMX_SQUARE(MMX_BYTE_2, mm0, mm2, MMX_BYTE_4, MMX_BYTE_5, 0x10);
    MMX_SQUARE(MMX_BYTE_2, mm0, mm2, MMX_BYTE_6, MMX_BYTE_7, 0x18);
    MMX_SQUARE(MMX_BYTE_4, mm1, mm3, MMX_BYTE_0, MMX_BYTE_1, 0x20);
    MMX_SQUARE(MMX_BYTE_4, mm1, mm3, MMX_BYTE_2, MMX_BYTE_3, 0x28);
    MMX_SQUARE(MMX_BYTE_6, mm1, mm3, MMX_BYTE_4, MMX_BYTE_5, 0x30);
    MMX_SQUARE(MMX_BYTE_6, mm1, mm3, MMX_BYTE_6, MMX_BYTE_7, 0x38);
    __asm {
        add ecx, RUN_SAMPLES
        cmp ecx, half_width
        jl runs
    }
    NEXT_PAIR(pairs);
    __asm { emms }
    // clang-format on
}

void sfx_cnv_argb8888(SfxBuffer *from, SfxBuffer *to, SfxConvertParam *prm)
{
    CftArgb dst;
    CftYcc420 src;
    unsigned char *table;
    int has_sse;
    sfx_buffers_to_cft(from, to, &src, &dst);
    table = prm->table;
    has_sse = cft_has_sse();
    if (table == NULL) {
        if (has_sse) {
            cft_sse_Ycc420plnToArgb8888UserTable(&src, &dst, cft_default_table,
                                                 dst.pitch, dst.pitch * 2);
        } else if (cft_has_mmx()) {
            cft_mmx_Ycc420plnToArgb8888UserTable(&src, &dst, cft_default_table,
                                                 dst.pitch, dst.pitch * 2);
        }
    } else {
        if (has_sse) {
            cft_sse_Ycc420plnToArgb8888UserTable(&src, &dst, table, dst.pitch,
                                                 dst.pitch * 2);
        } else if (cft_has_mmx()) {
            cft_mmx_Ycc420plnToArgb8888UserTable(&src, &dst, table, dst.pitch,
                                                 dst.pitch * 2);
        }
    }
}

void sfx_cnv_argb8888_fields(SfxBuffer *from, SfxBuffer *to,
                             SfxConvertParam *prm)
{
    CftArgb dst;
    CftYcc420 src;
    unsigned char *table;
    int has_sse;
    sfx_buffers_to_cft(from, to, &src, &dst);
    table = prm->table;
    has_sse = cft_has_sse();
    if (table == NULL) {
        if (has_sse) {
            cft_sse_Ycc420plnToArgb8888UserTable(&src, &dst, cft_default_table,
                                                 dst.height / 2 * dst.pitch,
                                                 dst.pitch);
        } else if (cft_has_mmx()) {
            cft_mmx_Ycc420plnToArgb8888UserTable(&src, &dst, cft_default_table,
                                                 dst.height / 2 * dst.pitch,
                                                 dst.pitch);
        }
    } else {
        if (has_sse) {
            cft_sse_Ycc420plnToArgb8888UserTable(
                &src, &dst, table, dst.height / 2 * dst.pitch, dst.pitch);
        } else if (cft_has_mmx()) {
            cft_mmx_Ycc420plnToArgb8888UserTable(
                &src, &dst, table, dst.height / 2 * dst.pitch, dst.pitch);
        }
    }
}
