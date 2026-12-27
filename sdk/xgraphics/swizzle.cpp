// swizzler initialization and whole-texture conversion

#include <xgraphics.h>
#ifndef NGB_ARM64
#include "xgraphics/section.h"
#endif
#include "xgraphics/swizzle.h"

Swizzler::Swizzler()
    : m_Width(0), m_Height(0), m_Depth(0), m_MaskU(0), m_MaskV(0), m_MaskW(0),
      m_u(0), m_v(0), m_w(0)
{
}

#ifndef NGB_ARM64
// @asm opcode: bsf
unsigned int __fastcall xg_lowest_set_bit(unsigned int value)
{
    // clang-format off
    __asm {
        bsf eax, value
    }
    // clang-format on
}

#endif

// interleave bits of u and v in the pixel index, starting with u
#define TURN_BITS_U 0x55555555
#define TURN_BITS_V 0xaaaaaaaa

// both dimensions must be powers of two. the longer axis takes the remaining
// high bits once the shorter axis runs out
void __stdcall swizzle_masks(unsigned int width, unsigned int height,
                             unsigned int *mask_u, unsigned int *mask_v)
{
    unsigned int log_width = xg_lowest_set_bit(width);
    unsigned int log_height = xg_lowest_set_bit(height);
    unsigned int log_smaller = log_width < log_height ? log_width : log_height;
    unsigned int turns = (1 << (log_smaller * 2)) - 1;
    unsigned int above = ~turns;
    unsigned int u, v;
    if (log_width > log_height) {
        u = above | TURN_BITS_U;
    } else {
        u = turns & TURN_BITS_U;
    }
    if (log_width < log_height) {
        v = above | TURN_BITS_V;
    } else {
        v = turns & TURN_BITS_V;
    }
    unsigned int index_bits = (1 << (log_width + log_height)) - 1;
    *mask_u = index_bits & u;
    *mask_v = index_bits & v;
}

#ifndef NGB_ARM64
void __stdcall texture_swizzle_8bpp(const void *source, void *dest,
                                    unsigned int width, unsigned int height)
{
    unsigned int mask_u, mask_v;
    swizzle_masks(width, height, &mask_u, &mask_v);
    unsigned int step_u = mask_u & BLOCK_STEP_U_BITS;
    unsigned int step_v = mask_v & BLOCK_STEP_V_BITS;
    // copy eight rows of 8 bytes to dest + (u | v). u in ebx advances one block
    // per pass. when u wraps to zero, v in ecx advances. the loop ends when v
    // wraps to zero
    // @asm opcode: BLOCK_LOOP_NOPS emits 28 nops
    // clang-format off
    __asm {
        mov esi, source
        mov edi, dest
        mov edx, width
        xor ebx, ebx
        xor ecx, ecx
        align 16
    next:
        movq mm0, [esi]
        movq mm1, [esi + edx]
        add esi, edx
        mov eax, ebx
        movq mm4, [esi + edx]
        movq mm5, [esi + edx * 2]
        or eax, ecx
        movq mm6, mm4
        movq mm2, mm0
        punpckhwd mm6, mm5
        lea esi, [esi + edx * 4]
        punpckhwd mm2, mm1
        punpcklwd mm4, mm5
        movq mm3, [esi]
        movq mm5, [esi + edx]
        movq mm7, [esi + edx * 2]
        sub esi, edx
        punpcklwd mm0, mm1
        movq mm1, [esi]
        movq [edi + eax], mm0
        movq [edi + eax + 0x8], mm4
        movq [edi + eax + 0x10], mm2
        movq [edi + eax + 0x18], mm6
        movq mm0, mm1
        movq mm4, mm5
        punpcklwd mm0, mm3
        punpcklwd mm4, mm7
        punpckhwd mm1, mm3
        punpckhwd mm5, mm7
        movq [edi + eax + 0x20], mm0
        movq [edi + eax + 0x28], mm4
        movq [edi + eax + 0x30], mm1
        movq [edi + eax + 0x38], mm5
        sub esi, edx
        sub esi, edx
        sub esi, edx
        sub esi, edx
        sub ebx, step_u
        BLOCK_LOOP_NOPS
        add esi, 8
        and ebx, mask_u
        jnz next
        sub ecx, step_v
        lea esi, [esi + edx * 8]
        sub esi, edx
        and ecx, mask_v
        jnz next
        emms
    }
    // clang-format on
}

void __stdcall texture_swizzle_16bpp(const void *source, void *dest,
                                     unsigned int width, unsigned int height)
{
    unsigned int mask_u, mask_v;
    swizzle_masks(width, height, &mask_u, &mask_v);
    unsigned int step_u = mask_u & BLOCK_STEP_U_BITS;
    unsigned int step_v = mask_v & BLOCK_STEP_V_BITS;
    // copy eight rows of 16 bytes to dest + (u | v) * 2 in the same block order
    // as texture_swizzle_8bpp
    // @asm opcode: BLOCK_LOOP_NOPS emits 28 nops
    // clang-format off
    __asm {
        mov esi, source
        mov edi, dest
        mov edx, width
        xor ebx, ebx
        xor ecx, ecx
        add edx, edx
        align 16
    next:
        movups xmm0, [esi]
        movups xmm1, [esi + edx]
        add esi, edx
        mov eax, ebx
        movups xmm4, [esi + edx]
        movups xmm5, [esi + edx * 2]
        or eax, ecx
        movaps xmm6, xmm4
        movaps xmm2, xmm0
        unpckhps xmm6, xmm5
        lea esi, [esi + edx * 4]
        unpckhps xmm2, xmm1
        unpcklps xmm4, xmm5
        movups xmm3, [esi]
        movups xmm5, [esi + edx]
        movups xmm7, [esi + edx * 2]
        sub esi, edx
        unpcklps xmm0, xmm1
        movups xmm1, [esi]
        movntps [edi + eax * 2], xmm0
        movntps [edi + eax * 2 + 0x10], xmm4
        movntps [edi + eax * 2 + 0x20], xmm2
        movntps [edi + eax * 2 + 0x30], xmm6
        movaps xmm0, xmm1
        movaps xmm4, xmm5
        unpcklps xmm0, xmm3
        unpcklps xmm4, xmm7
        unpckhps xmm1, xmm3
        unpckhps xmm5, xmm7
        movntps [edi + eax * 2 + 0x40], xmm0
        movntps [edi + eax * 2 + 0x50], xmm4
        movntps [edi + eax * 2 + 0x60], xmm1
        movntps [edi + eax * 2 + 0x70], xmm5
        sub esi, edx
        sub esi, edx
        sub esi, edx
        sub esi, edx
        sub ebx, step_u
        BLOCK_LOOP_NOPS
        add esi, 0x10
        and ebx, mask_u
        jnz next
        sub ecx, step_v
        lea esi, [esi + edx * 8]
        sub esi, edx
        and ecx, mask_v
        jnz next
    }
    // clang-format on
}

void __stdcall texture_swizzle_32bpp(const void *source, void *dest,
                                     unsigned int width, unsigned int height)
{
    unsigned int mask_u, mask_v;
    swizzle_masks(width, height, &mask_u, &mask_v);
    unsigned int step_u = mask_u & BLOCK_STEP_U_BITS;
    unsigned int step_v = mask_v & BLOCK_STEP_V_BITS_32BPP;
    // copy four rows of 32 bytes to dest + (u | v) * 4 in the same block order
    // as texture_swizzle_8bpp
    // @asm opcode: BLOCK_LOOP_NOPS emits 28 nops
    // clang-format off
    __asm {
        mov esi, source
        mov edi, dest
        mov edx, width
        xor ebx, ebx
        xor ecx, ecx
        shl edx, 2
        align 16
    next:
        mov eax, ebx
        movups xmm0, [esi]
        movups xmm4, [esi + 0x10]
        movups xmm2, [esi + edx]
        movups xmm6, [esi + edx + 0x10]
        movaps xmm1, xmm0
        movaps xmm5, xmm4
        lea esi, [esi + edx * 2]
        or eax, ecx
        movlhps xmm0, xmm2
        movhlps xmm2, xmm1
        movlhps xmm4, xmm6
        movhlps xmm6, xmm5
        movups xmm1, [esi]
        movups xmm5, [esi + 0x10]
        movups xmm3, [esi + edx]
        movups xmm7, [esi + edx + 0x10]
        movntps [edi + eax * 4], xmm0
        movntps [edi + eax * 4 + 0x10], xmm2
        movntps [edi + eax * 4 + 0x40], xmm4
        movntps [edi + eax * 4 + 0x50], xmm6
        movaps xmm0, xmm1
        movaps xmm4, xmm5
        movlhps xmm1, xmm3
        movhlps xmm3, xmm0
        movlhps xmm5, xmm7
        movhlps xmm7, xmm4
        movntps [edi + eax * 4 + 0x20], xmm1
        movntps [edi + eax * 4 + 0x30], xmm3
        movntps [edi + eax * 4 + 0x60], xmm5
        movntps [edi + eax * 4 + 0x70], xmm7
        sub esi, edx
        sub esi, edx
        BLOCK_LOOP_NOPS
        sub ebx, step_u
        add esi, 0x20
        and ebx, mask_u
        jnz next
        sub ecx, step_v
        lea esi, [esi + edx * 4]
        sub esi, edx
        and ecx, mask_v
        jnz next
    }
    // clang-format on
}
#endif
