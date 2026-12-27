// SSE conversion for interlaced frames. each output line blends two chroma
// lines from the same field

#include <mmintrin.h>
#include "sofdec/cft/cft.h"
#include "sofdec/cft/int2smp_sse/text.inc"

// the boundary, in bytes, that the converter's buffers in work start on
#define WORK_ALIGNMENT 32

// clang-format off
// multiply each 16-bit lane of low and high by the corresponding lane of factor
#define CFT_WEIGHT(low, high, factor) \
    __asm { pmullw low, qword ptr factor } \
    __asm { pmullw high, qword ptr factor }
// widen the 8 samples at first_line to shorts in mm0 and mm1, and the 8 at
// second_line in mm2 and mm3. mm7 must hold 0
#define CFT_UNPACK_LINES(first_line, second_line) \
    __asm { movq mm0, qword ptr [first_line] } \
    __asm { movq mm2, qword ptr [second_line] } \
    __asm { movq mm1, mm0 } \
    __asm { movq mm3, mm2 } \
    __asm { punpcklbw mm0, mm7 } \
    __asm { punpckhbw mm1, mm7 } \
    __asm { punpcklbw mm2, mm7 } \
    __asm { punpckhbw mm3, mm7 }
// store at dest (mm0 + mm2) / 8 and (mm1 + mm3) / 8, rounded, as 8 bytes
#define CFT_STORE_BLEND(dest) \
    __asm { paddusw mm0, mm2 } \
    __asm { paddusw mm1, mm3 } \
    __asm { paddusw mm0, qword ptr cft_round_eighths } \
    __asm { paddusw mm1, qword ptr cft_round_eighths } \
    __asm { psrlw mm0, 3 } \
    __asm { psrlw mm1, 3 } \
    __asm { packuswb mm0, mm1 } \
    __asm { movq qword ptr [dest], mm0 }
// blend chroma lines 2k (eax) and 2k + 2 (ebx). the first output line uses
// weights 5/8 and 3/8, the third uses 1/8 and 7/8. esi counts runs of 8 samples
#define CFT_BLEND_EVEN(first_dest, third_dest, runs) \
    __asm { runs: } \
    CFT_UNPACK_LINES(eax, ebx) \
    CFT_WEIGHT(mm0, mm1, cft_weight_5) \
    CFT_WEIGHT(mm2, mm3, cft_weight_3) \
    CFT_STORE_BLEND(first_dest) \
    CFT_UNPACK_LINES(eax, ebx) \
    CFT_WEIGHT(mm2, mm3, cft_weight_7) \
    CFT_STORE_BLEND(third_dest) \
    __asm { add eax, 8 } \
    __asm { add ebx, 8 } \
    __asm { add edi, 8 } \
    __asm { dec esi } \
    __asm { jne runs }
// blend chroma lines 2k + 1 (ecx) and 2k + 3 (edx). the second output line uses
// weights 7/8 and 1/8, the fourth uses 3/8 and 5/8
#define CFT_BLEND_ODD(second_dest, fourth_dest, runs) \
    __asm { runs: } \
    CFT_UNPACK_LINES(ecx, edx) \
    CFT_WEIGHT(mm0, mm1, cft_weight_7) \
    CFT_STORE_BLEND(second_dest) \
    CFT_UNPACK_LINES(ecx, edx) \
    CFT_WEIGHT(mm0, mm1, cft_weight_3) \
    CFT_WEIGHT(mm2, mm3, cft_weight_5) \
    CFT_STORE_BLEND(fourth_dest) \
    __asm { add ecx, 8 } \
    __asm { add edx, 8 } \
    __asm { add edi, 8 } \
    __asm { dec esi } \
    __asm { jne runs }
// expand each line of field_chroma into expanded. pixel 2k takes sample k, and
// pixel 2k + 1 the mean of samples k and k + 1, rounded up. a line's last pixel
// takes its last sample alone
// @asm operand: the assembly loads field_chroma, expanded and width from the
// stack at each use
#define CFT_EXPAND_CHROMA(lines, runs) \
    __asm { mov edi, 0 } \
    __asm { mov ecx, 2 * CFT_STEP_LINES } \
    __asm { lines: } \
    __asm { mov eax, field_chroma } \
    __asm { mov ebx, expanded } \
    __asm { mov edx, edi } \
    __asm { imul edx, width } \
    __asm { add ebx, edx } \
    __asm { shr edx, 1 } \
    __asm { add eax, edx } \
    __asm { mov esi, width } \
    __asm { shr esi, 3 } \
    __asm { dec esi } \
    __asm { runs: } \
    __asm { movq mm0, qword ptr [eax] } \
    __asm { movq mm1, mm0 } \
    __asm { movq mm2, mm0 } \
    __asm { psllq mm2, 8 } \
    __asm { pavgb mm1, mm2 } \
    __asm { psrlq mm1, 8 } \
    __asm { punpcklbw mm0, mm1 } \
    __asm { movq qword ptr [ebx], mm0 } \
    __asm { add eax, 4 } \
    __asm { add ebx, 8 } \
    __asm { dec esi } \
    __asm { jne runs } \
    __asm { movq mm0, qword ptr [eax] } \
    __asm { movq mm1, mm0 } \
    __asm { movq mm2, mm0 } \
    __asm { punpcklbw mm1, dword ptr cft_zero } \
    __asm { psrlq mm2, 8 } \
    __asm { punpcklbw mm2, dword ptr cft_zero } \
    __asm { psllq mm2, 16 } \
    __asm { psrlq mm2, 16 } \
    __asm { movq mm3, mm2 } \
    __asm { psrlq mm3, 32 } \
    __asm { psllq mm3, 48 } \
    __asm { por mm2, mm3 } \
    __asm { pavgw mm1, mm2 } \
    __asm { packuswb mm1, qword ptr cft_zero } \
    __asm { punpcklbw mm0, mm1 } \
    __asm { movq qword ptr [ebx], mm0 } \
    __asm { inc edi } \
    __asm { dec ecx } \
    __asm { jg lines } \
    __asm { emms }
// word_index selects two pixels from mm0 (luma), mm1 (Cb) and mm2 (Cr). store
// them at edi + ecx * 4 and advance edi by 8 bytes. the upper 24 bits of edx
// must be zero
// @bug arithmetic: with cft_int2smp_table, 127 luma and Cb pairs give a blue
// sum above 32767. all have luma >= 236 and Cb >= 244. the 16-bit sum wraps
// negative and blue clamps to 0 instead of 255
#define CFT_COLOR_PAIR(word_index) \
    __asm { pextrw eax, mm0, word_index } \
    __asm { mov dl, al } \
    __asm { movq mm7, qword ptr [esi+edx*8] } \
    __asm { shr eax, 8 } \
    __asm { movq mm6, qword ptr [esi+eax*8] } \
    __asm { pextrw eax, mm1, word_index } \
    __asm { mov dl, al } \
    __asm { paddw mm7, qword ptr [esi+edx*8+CFT_TABLE_CB] } \
    __asm { shr eax, 8 } \
    __asm { paddw mm6, qword ptr [esi+eax*8+CFT_TABLE_CB] } \
    __asm { pextrw eax, mm2, word_index } \
    __asm { mov dl, al } \
    __asm { paddw mm7, qword ptr [esi+edx*8+CFT_TABLE_CR] } \
    __asm { shr eax, 8 } \
    __asm { paddw mm6, qword ptr [esi+eax*8+CFT_TABLE_CR] } \
    __asm { paddw mm7, qword ptr cft_round_64ths } \
    __asm { paddw mm6, qword ptr cft_round_64ths } \
    __asm { psraw mm7, CFT_TABLE_FRACTION_BITS } \
    __asm { psraw mm6, CFT_TABLE_FRACTION_BITS } \
    __asm { packuswb mm7, mm6 } \
    __asm { movq qword ptr [edi+ecx*4], mm7 } \
    __asm { add edi, 8 }
// convert the line at y into the line at argb, 8 pixels a run. chroma points at
// its Cb, and its Cr is CFT_STEP_LINES lines below
// @asm operand: the assembly loads table, y, chroma, width and argb from the
// stack, and compares ecx with width there
#define CFT_COLOR_LINE(runs) \
    __asm { xor edx, edx } \
    __asm { mov esi, table } \
    __asm { mov ecx, 0 } \
    __asm { runs: } \
    __asm { mov edi, y } \
    __asm { movq mm0, qword ptr [edi+ecx] } \
    __asm { mov edi, chroma } \
    __asm { movq mm1, qword ptr [edi+ecx] } \
    __asm { mov eax, width } \
    __asm { lea edi, [edi+eax*CFT_STEP_LINES] } \
    __asm { movq mm2, qword ptr [edi+ecx] } \
    __asm { mov edi, argb } \
    CFT_COLOR_PAIR(0) \
    CFT_COLOR_PAIR(1) \
    CFT_COLOR_PAIR(2) \
    CFT_COLOR_PAIR(3) \
    __asm { add ecx, 8 } \
    __asm { cmp ecx, width } \
    __asm { jl runs } \
    __asm { emms }
// clang-format on

static __inline unsigned int cft_half_width(__m64 unused, unsigned int width)
{
    return width >> 1;
}

// the assembly's constants, each a short given four times to fill a register
const unsigned short cft_zero[4] = {
#include "sofdec/cft/int2smp_sse/cft_zero.inc"
};
const unsigned short cft_weight_3[4] = {
#include "sofdec/cft/int2smp_sse/cft_weight_3.inc"
};
const unsigned short cft_weight_5[4] = {
#include "sofdec/cft/int2smp_sse/cft_weight_5.inc"
};
const unsigned short cft_weight_7[4] = {
#include "sofdec/cft/int2smp_sse/cft_weight_7.inc"
};
const unsigned short cft_round_eighths[4] = {
#include "sofdec/cft/int2smp_sse/cft_round_eighths.inc"
};
const unsigned short cft_round_64ths[4] = {
#include "sofdec/cft/int2smp_sse/cft_round_64ths.inc"
};

void cft_sse_Ycc420plnToArgb8888Int2smp(CftYcc420 *from, CftArgb *to,
                                        unsigned char *table,
                                        unsigned char *work)
{
    unsigned char *y;
    unsigned char *u0;
    unsigned char *u1;
    unsigned char *u2;
    unsigned char *u3;
    unsigned char *v0;
    unsigned char *v1;
    unsigned char *v2;
    unsigned char *v3;
    unsigned char *field_chroma;
    unsigned char *expanded;
    unsigned char *chroma;
    unsigned int *argb;
    CftYcc420 *from_copy;
    unsigned int n;
    unsigned int width;
    unsigned int half;
    unsigned int i;
    unsigned int row;
    unsigned int line;
    unsigned int step_start_limit;
    cft_set_own_name(OWN_NAME_TEXT);
    // @hack spelling: from_copy is a bytewise copy of the pointer. the plane
    // accesses could use from directly
    {
        const unsigned char *bytes_from = (const unsigned char *)&from;
        unsigned char *bytes_to = (unsigned char *)&from_copy;
        for (n = 0; n < sizeof(from_copy); n++) {
            bytes_to[n] = bytes_from[n];
        }
    }
    y = from_copy->planes[0];
    v0 = from_copy->planes[2];
    width = (to->width + CFT_SSE_RUN - 1) & ~(CFT_SSE_RUN - 1);
    u0 = from_copy->planes[1];
    argb = (unsigned int *)to->data;
    step_start_limit = to->height - CFT_STEP_LINES;
    half = cft_half_width(_mm_setzero_si64(), width);
    // a step's chroma, a line of Cb for each of its luma lines and then a line
    // of Cr for each. field_chroma has a sample for every two pixels, and
    // expanded one for each
    field_chroma = (unsigned char *)(((unsigned int)work + WORK_ALIGNMENT - 1) &
                                     ~(WORK_ALIGNMENT - 1));
    expanded =
        (unsigned char *)(((unsigned int)field_chroma +
                           half * (2 * CFT_STEP_LINES) + WORK_ALIGNMENT - 1) &
                          ~(WORK_ALIGNMENT - 1));
    // the first two luma lines take the first two chroma lines unblended
    for (row = 0; row < CFT_EDGE_LINES; ++row) {
        chroma = field_chroma + row * width / 2;
        for (i = 0; i < half; ++i) {
            *chroma = *u0++;
            chroma[CFT_STEP_LINES * half] = *v0++;
            ++chroma;
        }
        u0 += from->pitches[1] - half;
        v0 += from->pitches[2] - half;
    }
    CFT_EXPAND_CHROMA(top_chroma_lines, top_chroma_runs);
    chroma = expanded;
    for (row = 0; row < CFT_EDGE_LINES; ++row) {
        CFT_COLOR_LINE(top_runs);
        y += from->pitches[0];
        argb += to->pitch >> 2;
        chroma += width;
    }
    // a step from luma line 4k + 2 reads chroma lines 2k to 2k + 3
    u0 = from->planes[1];
    u1 = u0 + from->pitches[1];
    u2 = u0 + from->pitches[1] * 2;
    u3 = u0 + from->pitches[1] * 3;
    v0 = from->planes[2];
    v1 = v0 + from->pitches[2];
    v2 = v0 + from->pitches[2] * 2;
    v3 = v0 + from->pitches[2] * 3;
    for (line = CFT_EDGE_LINES; line < step_start_limit;
         line += CFT_STEP_LINES) {
        // @asm operand: the assembly from here to its emms loads the chroma
        // lines, field_chroma and width from the stack
        // clang-format off
        __asm {
            pxor mm7, mm7
            mov eax, u0
            mov ebx, u2
            mov edi, field_chroma
            mov esi, width
            shr esi, 4
            mov edx, width
        }
        CFT_BLEND_EVEN(edi, edi + edx, cb_even_runs);
        __asm {
            mov ecx, u1
            mov edx, u3
            mov edi, field_chroma
            mov esi, width
            shr esi, 4
            mov eax, width
            mov ebx, eax
            shr eax, 1
            add ebx, eax
        }
        CFT_BLEND_ODD(edi + eax, edi + ebx, cb_odd_runs);
        __asm {
            mov eax, v0
            mov ebx, v2
            mov edi, field_chroma
            mov esi, width
            shr esi, 4
            mov ecx, width
            mov edx, ecx
            shr ecx, 1
            add edx, ecx
            shl ecx, 2
            shl edx, 1
        }
        CFT_BLEND_EVEN(edi + ecx, edi + edx, cr_even_runs);
        __asm {
            mov eax, width
            mov ebx, eax
            mov ecx, eax
            shr ecx, 1
            shl eax, 1
            add eax, ecx
            add ebx, ecx
            shl ebx, 1
            add ebx, ecx
            mov ecx, v1
            mov edx, v3
            mov edi, field_chroma
            mov esi, width
            shr esi, 4
        }
        CFT_BLEND_ODD(edi + eax, edi + ebx, cr_odd_runs);
        __asm { emms }
        // clang-format on
        u0 += (CFT_STEP_LINES / 2) * from->pitches[1];
        u1 += (CFT_STEP_LINES / 2) * from->pitches[1];
        u2 += (CFT_STEP_LINES / 2) * from->pitches[1];
        u3 += (CFT_STEP_LINES / 2) * from->pitches[1];
        v0 += (CFT_STEP_LINES / 2) * from->pitches[2];
        v1 += (CFT_STEP_LINES / 2) * from->pitches[2];
        v2 += (CFT_STEP_LINES / 2) * from->pitches[2];
        v3 += (CFT_STEP_LINES / 2) * from->pitches[2];
        CFT_EXPAND_CHROMA(middle_chroma_lines, middle_chroma_runs);
        chroma = expanded;
        for (row = 0; row < CFT_STEP_LINES; ++row) {
            CFT_COLOR_LINE(middle_runs);
            y += from->pitches[0];
            argb += to->pitch >> 2;
            chroma += width;
        }
    }
    // the last two luma lines take the last two chroma lines unblended
    for (row = 0; row < CFT_EDGE_LINES; ++row) {
        chroma = field_chroma + row * width / 2;
        for (i = 0; i < half; ++i) {
            *chroma = *u0++;
            chroma[CFT_STEP_LINES * half] = *v0++;
            ++chroma;
        }
        u0 += from->pitches[1] - half;
        v0 += from->pitches[2] - half;
    }
    CFT_EXPAND_CHROMA(bottom_chroma_lines, bottom_chroma_runs);
    chroma = expanded;
    for (row = 0; row < CFT_EDGE_LINES; ++row) {
        CFT_COLOR_LINE(bottom_runs);
        y += from->pitches[0];
        argb += to->pitch >> 2;
        chroma += width;
    }
}
