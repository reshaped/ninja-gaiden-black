// 8x8 inverse DCT using the Arai, Agui and Nakajima algorithm. the block
// decoder applies the scale factors during inverse quantization

#include <string.h>
#include "sofdec/dct.h"
#include "sofdec/mpv/macroblock.h"

#define SSE_ALIGNMENT 16 // movaps requires 16-byte alignment

static float *mpv_idct_constants; // aligned copy of mpv_idct_aan_constants
static const char *mpv_dct_version;

// each constant fills all four lanes of an SSE register
const float mpv_idct_aan_constants[5 * 4] = {
#include "sofdec/mpv/idct/mpv_idct_aan_constants.inc"
};

unsigned char mpv_idct_constants_buffer[sizeof(mpv_idct_aan_constants) +
                                        SSE_ALIGNMENT] = {0};

// scale factors in row-major order
double mpv_idct_scale[MPV_COEFFICIENTS] = {0};

// each row is the output for a single nonzero coefficient in SSE order
float mpv_idct_reference_matrix[MPV_COEFFICIENTS][MPV_COEFFICIENTS] = {0};

#define HALF_ROWS 4

// convert a row-major index to the layout used by movaps. each half of the
// block holds eight columns of four coefficients, top half first
static __inline int mpv_idct_place(int i)
{
    int place = i / 8 % HALF_ROWS + (i % 8 + i / 8 / HALF_ROWS * 8) * HALF_ROWS;
    // @hack redundant: valid input indices map to 0 through 63
    if (place < 0 || place >= 256) {
        for (;;)
            ;
    }
    return place;
}

static void mpv_idct_scale_init(void)
{
    // cos(k * pi / 16) / 2 for k > 0 and 1 / sqrt(8) for DC
    static const double factors[8] = {
#include "sofdec/mpv/idct/factors.inc"
    };
    int i;
    int j;
    for (i = 0; i < 8; i++) {
        for (j = 0; j < 8; j++) {
            mpv_idct_scale[i * 8 + j] = factors[i] * factors[j];
        }
    }
}

void mpv_idct_work_clear(MpvIdctWork *work)
{
    memset(work, 0, sizeof(*work));
}

void mpv_idct_permute(const signed char *from, signed char *to)
{
    int i;
    for (i = 0; i < MPV_COEFFICIENTS; i++) {
        to[i] = mpv_idct_place(from[i]);
    }
}

// byte offsets into the constant table, with Ck = cos(k * pi / 16). the
// transform skips the vector at 0x20
#define TWICE_C4 0x00
#define TWICE_C2_PLUS_C6 0x10
#define TWICE_C2_LESS_C6 0x30
#define TWICE_C6 0x40

// clang-format off
// each SSE lane transforms one row or column. esi points to the first four
// inputs and stride is in bytes. eax points to the constants and ebx to 16
// bytes of scratch space. STORE receives four results and their output index
#define TRANSFORM_FOUR(stride, STORE) \
    __asm { movaps xmm0, [esi] } \
    __asm { movaps xmm2, [esi + 2 * stride] } \
    __asm { movaps xmm4, [esi + 4 * stride] } \
    __asm { movaps xmm6, [esi + 6 * stride] } \
    __asm { movaps xmm1, xmm2 } \
    __asm { subps xmm2, xmm6 } \
    __asm { addps xmm6, xmm1 } \
    __asm { mulps xmm2, [eax + TWICE_C4] } \
    __asm { movaps xmm1, xmm0 } \
    __asm { subps xmm0, xmm4 } \
    __asm { addps xmm4, xmm1 } \
    __asm { subps xmm2, xmm6 } \
    __asm { movaps xmm1, xmm4 } \
    __asm { subps xmm4, xmm6 } \
    __asm { addps xmm6, xmm1 } \
    __asm { movaps xmm1, xmm0 } \
    __asm { subps xmm0, xmm2 } \
    __asm { addps xmm2, xmm1 } \
    __asm { movaps xmm1, [esi + stride] } \
    __asm { movaps xmm3, [esi + 3 * stride] } \
    __asm { movaps xmm5, [esi + 5 * stride] } \
    __asm { movaps xmm7, [esi + 7 * stride] } \
    __asm { movaps [ebx], xmm0 } \
    __asm { movaps xmm0, xmm5 } \
    __asm { subps xmm5, xmm3 } \
    __asm { addps xmm3, xmm0 } \
    __asm { movaps xmm0, xmm1 } \
    __asm { subps xmm1, xmm7 } \
    __asm { addps xmm7, xmm0 } \
    __asm { movaps xmm0, xmm7 } \
    __asm { subps xmm7, xmm3 } \
    __asm { addps xmm3, xmm0 } \
    __asm { movaps xmm0, xmm5 } \
    __asm { subps xmm0, xmm1 } \
    __asm { mulps xmm0, [eax + TWICE_C6] } \
    __asm { mulps xmm7, [eax + TWICE_C4] } \
    __asm { mulps xmm1, [eax + TWICE_C2_LESS_C6] } \
    __asm { subps xmm1, xmm0 } \
    __asm { subps xmm1, xmm3 } \
    __asm { subps xmm7, xmm1 } \
    __asm { mulps xmm5, [eax + TWICE_C2_PLUS_C6] } \
    __asm { subps xmm5, xmm0 } \
    __asm { subps xmm5, xmm7 } \
    __asm { movaps xmm0, xmm6 } \
    __asm { subps xmm6, xmm3 } \
    __asm { addps xmm3, xmm0 } \
    __asm { movaps xmm0, xmm2 } \
    __asm { subps xmm2, xmm1 } \
    __asm { addps xmm1, xmm0 } \
    __asm { movaps xmm0, xmm4 } \
    __asm { subps xmm4, xmm5 } \
    __asm { addps xmm5, xmm0 } \
    STORE(xmm3, 0) \
    __asm { movaps xmm0, [ebx] } \
    __asm { movaps xmm3, xmm0 } \
    __asm { subps xmm0, xmm7 } \
    __asm { addps xmm7, xmm3 } \
    STORE(xmm1, 1) \
    STORE(xmm7, 2) \
    STORE(xmm5, 3) \
    STORE(xmm4, 4) \
    STORE(xmm0, 5) \
    STORE(xmm2, 6) \
    STORE(xmm6, 7)
// scatter one column across four consecutive rows of the work buffer
#define STORE_ACROSS_ROWS(four_rows, column) \
    __asm { movss [edi + column * 4], four_rows } \
    __asm { shufps four_rows, four_rows, 0xe5 } \
    __asm { movss [edi + column * 4 + 0x20], four_rows } \
    __asm { shufps four_rows, four_rows, 0xe6 } \
    __asm { movss [edi + column * 4 + 0x40], four_rows } \
    __asm { shufps four_rows, four_rows, 0xe7 } \
    __asm { movss [edi + column * 4 + 0x60], four_rows }
// round according to MXCSR and saturate each sample to a signed short
#define STORE_SAMPLES(four_columns, row) \
    __asm { cvtps2pi mm0, four_columns } \
    __asm { shufps four_columns, four_columns, 0xee } \
    __asm { cvtps2pi mm1, four_columns } \
    __asm { packssdw mm0, mm1 } \
    __asm { movq [edi + row * 0x10], mm0 }
// clang-format on

// block and work each need 64 floats aligned to 16 bytes. the row pass writes
// its results to work in row-major order so the column pass can load four
// columns at once
void mpv_idct_block_sse(const float *block, short *to, float *work)
{
    // @hack redundant: 32 bytes suffice for one 16-byte vector and its
    // alignment padding. space reserves 48
    float space[12];
    float *temp = (float *)(((unsigned int)space + SSE_ALIGNMENT - 1) &
                            ~(SSE_ALIGNMENT - 1));
    const float *constants = mpv_idct_constants;

    // @asm operand: the assembly loads its five pointers from the stack
    // clang-format off
    __asm {
        mov eax, constants
        mov ebx, temp
        mov esi, block
        mov edi, work
        mov ecx, 2
    rows:
    }
    TRANSFORM_FOUR(0x10, STORE_ACROSS_ROWS);
    __asm {
        dec ecx
        jle columns_start
        add esi, 0x80
        add edi, 0x80
        jmp rows
    columns_start:
        mov ecx, 2
        mov esi, work
        mov edi, to
    columns:
    }
    TRANSFORM_FOUR(0x20, STORE_SAMPLES);
    __asm {
        dec ecx
        jle done
        add esi, 0x10
        add edi, 8
        jmp columns
    done:
        emms
    }
    // clang-format on
}

// bit 31 selects the first block in stream order
static void mpv_idct_macroblock(MpvIdctWork *work, int pattern)
{
    float *scratch = work->scratch;
    float *coefficients = work->coefficients;
    short **blocks = work->blocks;
    unsigned char *coded = work->coded;
    int n;
    for (n = MPV_BLOCKS; n != 0; n--) {
        if (pattern < 0) {
            if (*coded == 0) {
                // a DC-only block has 64 identical samples. round once and
                // write two samples at a time
                short *block = *blocks;
                float dc_value = *coefficients;
                int dc =
                    (short)(dc_value < 0.0 ? dc_value - 0.5F : dc_value + 0.5F);
                int pair = (dc << 16) | (unsigned short)dc;
                int *p = (int *)block + 31;
                *p-- = pair;
                *p-- = pair;
                *p-- = pair;
                *p-- = pair;
                *p-- = pair;
                *p-- = pair;
                *p-- = pair;
                *p-- = pair;
                *p-- = pair;
                *p-- = pair;
                *p-- = pair;
                *p-- = pair;
                *p-- = pair;
                *p-- = pair;
                *p-- = pair;
                *p-- = pair;
                *p-- = pair;
                *p-- = pair;
                *p-- = pair;
                *p-- = pair;
                *p-- = pair;
                *p-- = pair;
                *p-- = pair;
                *p-- = pair;
                *p-- = pair;
                *p-- = pair;
                *p-- = pair;
                *p-- = pair;
                *p-- = pair;
                *p-- = pair;
                *p-- = pair;
                *p-- = pair;
            } else {
                mpv_idct_block_sse(coefficients, *blocks, scratch);
            }
        }
        pattern <<= 1;
        coefficients += MPV_COEFFICIENTS;
        blocks++;
        coded++;
    }
}

void mpv_idct_scale_set(float *to)
{
    int i;
    for (i = 0; i < MPV_COEFFICIENTS; i++) {
        to[mpv_idct_place(i)] = (float)mpv_idct_scale[i];
    }
}

static void mpv_idct_matrix_init(void)
{
    double in[MPV_COEFFICIENTS];
    double out[MPV_COEFFICIENTS];
    int i;
    int j;
    memset(mpv_idct_reference_matrix, 0, sizeof(mpv_idct_reference_matrix));
    dct_init();
    for (i = 0; i < MPV_COEFFICIENTS; i++) {
        for (j = 0; j < MPV_COEFFICIENTS; j++) {
            if (j == i) {
                in[j] = 1.0 / mpv_idct_scale[j];
            } else {
                in[j] = 0.0;
            }
        }
        dct_inverse(in, out);
        for (j = 0; j < MPV_COEFFICIENTS; j++) {
            mpv_idct_reference_matrix[mpv_idct_place(i)][j] = (float)out[j];
        }
    }
}

void mpv_idct_macroblock_all(MpvIdctWork *work)
{
    mpv_idct_macroblock(work, -1);
}

void mpv_idct_macroblock_coded(MpvIdctWork *work)
{
    mpv_idct_macroblock(work, work->pattern);
}

void mpv_idct_init(void)
{
    mpv_dct_version = dct_get_version();
    mpv_idct_constants = (float *)(((unsigned int)mpv_idct_constants_buffer +
                                    SSE_ALIGNMENT - 1) &
                                   ~(SSE_ALIGNMENT - 1));
    memcpy(mpv_idct_constants, mpv_idct_aan_constants,
           sizeof(mpv_idct_aan_constants));
    mpv_idct_scale_init();
    mpv_idct_matrix_init();
}
