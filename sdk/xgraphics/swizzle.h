// whole-texture swizzling and block layout
#ifndef XGRAPHICS_SWIZZLE_H
#define XGRAPHICS_SWIZZLE_H

// return the index of the least significant set bit. value must be nonzero
unsigned int __fastcall xg_lowest_set_bit(unsigned int value);

// minimum dimensions for block copies
#define SWIZZLE_LEAST_WIDTH 16
#define SWIZZLE_LEAST_WIDTH_32BPP 8
#define SWIZZLE_LEAST_HEIGHT 8

// swizzle tightly packed rows from source to dest. both dimensions must be
// powers of two. minimum dimensions are 16 by 8, or 8 by 8 at 32 bpp. the 16
// and 32 bpp variants require a 16-byte aligned destination
void __stdcall texture_swizzle_8bpp(const void *source, void *dest,
                                    unsigned int width, unsigned int height);
void __stdcall texture_swizzle_16bpp(const void *source, void *dest,
                                     unsigned int width, unsigned int height);
void __stdcall texture_swizzle_32bpp(const void *source, void *dest,
                                     unsigned int width, unsigned int height);

// a block's pixels lie together in a swizzled texture. their indices differ
// only in the low 6 bits, or the low 5 at 32 bits a pixel
#define BLOCK_WIDTH 8
#define BLOCK_HEIGHT 8
#define BLOCK_HEIGHT_32BPP 4
// (u - (mask & BLOCK_STEP_U_BITS)) & mask steps u past a block, as
// Swizzler::IncU steps it past a pixel. v steps the same way with
// BLOCK_STEP_V_BITS, or at 32 bits a pixel with BLOCK_STEP_V_BITS_32BPP. both
// need a texture of at least the smallest sides above
#define BLOCK_STEP_U_BITS 0xffffffc0
#define BLOCK_STEP_V_BITS 0xffffff80
#define BLOCK_STEP_V_BITS_32BPP 0xffffffe0

// clang-format off
#define BLOCK_LOOP_NOPS \
    __asm nop __asm nop __asm nop __asm nop __asm nop __asm nop __asm nop \
    __asm nop __asm nop __asm nop __asm nop __asm nop __asm nop __asm nop \
    __asm nop __asm nop __asm nop __asm nop __asm nop __asm nop __asm nop \
    __asm nop __asm nop __asm nop __asm nop __asm nop __asm nop __asm nop
// clang-format on

#endif
