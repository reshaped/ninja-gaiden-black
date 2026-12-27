// rectangular texture uploads use block, pixel pair and single-column copies

#include <string.h>
#include <xgraphics.h>
#include "system/compiler.h"
#include "xgraphics/section.h"
#include "xgraphics/swizzle.h"

// one XGSwizzleRect call. coordinates and dimensions start in pixels
struct SwizzleRectState {
    const unsigned char *source; // rows, pitch bytes apart
    unsigned int pitch;
    // rectangle left to copy. the block loops advance source to its top left
    // and convert width and height to block counts
    unsigned int left;
    unsigned int top;
    unsigned int width;
    unsigned int height;
    unsigned char *dest;
    unsigned int dest_width;
    unsigned int dest_height;
    unsigned int dest_y; // destination of the remaining rectangle
    unsigned int dest_x;
    // offsets relative to the remaining rectangle for a column or pair copy
    unsigned int part_x;
    unsigned int part_y;
    int part_width;
    unsigned int part_height;
    unsigned int pixel_bytes; // 1, 2 or 4
    Swizzler swizzler; // for dest
    // pair copies halve the masks temporarily
    unsigned int kept_mask_u;
    unsigned int kept_mask_v;
};

void column_copy_32bpp(SwizzleRectState *rect);
void pairs_copy_16bpp(SwizzleRectState *rect);
void column_copy_16bpp(SwizzleRectState *rect);
void pairs_copy_8bpp(SwizzleRectState *rect);
void column_copy_8bpp(SwizzleRectState *rect);
void pairs_copy_32bpp(SwizzleRectState *rect);

// x and y are relative to the unprocessed rectangle
// @hack link: ordinary inline leaves a call to column_copy in XGSwizzleRect
static __forceinline void column_copy(SwizzleRectState *rect, unsigned int x,
                                      unsigned int y, unsigned int height)
{
    rect->part_x = x;
    rect->part_y = y;
    // @hack redundant: a width, which no column copy reads
    rect->part_width = 1;
    rect->part_height = height;
    if (rect->pixel_bytes == 4) {
        column_copy_32bpp(rect);
    } else if (rect->pixel_bytes == 2) {
        column_copy_16bpp(rect);
    } else {
        column_copy_8bpp(rect);
    }
}

// copy a part two pixels at a time, with x and y measured from the corner of
// the remaining area. width and the part's first column in dest must be even
// @hack link: __forceinline, not inline, which would leave XGSwizzleRect
// calling this out of line
static __forceinline void pairs_copy(SwizzleRectState *rect, unsigned int x,
                                     unsigned int y, int width,
                                     unsigned int height)
{
    rect->part_x = x;
    rect->part_y = y;
    rect->part_width = width;
    rect->part_height = height;
    if (rect->pixel_bytes == 4) {
        pairs_copy_32bpp(rect);
    } else if (rect->pixel_bytes == 2) {
        pairs_copy_16bpp(rect);
    } else {
        pairs_copy_8bpp(rect);
    }
}

// the sizes of a pixel, 1, 2 and 4 bytes, indexed by pixel_bytes >> 1
#define PIXEL_SIZES 3
// a texture at most this wide or this high is swizzled in its rows' order
#define ROW_ORDER_MAX_WIDTH 2
#define ROW_ORDER_MAX_HEIGHT 1

void __stdcall XGSwizzleRect(const void *source, unsigned int pitch,
                             const D3DRECT *area, void *dest,
                             unsigned int width, unsigned int height,
                             const POINT *point, unsigned int pixel_bytes)
{
    // by pixel size: the smallest sides of a texture that the block loops take,
    // and the bits of a coordinate that lie within a block
    unsigned int least_widths[PIXEL_SIZES] = {
        SWIZZLE_LEAST_WIDTH, SWIZZLE_LEAST_WIDTH, SWIZZLE_LEAST_WIDTH_32BPP};
    // @hack redundant: least_heights and block_x_masks each repeat one value
    // three times. SWIZZLE_LEAST_HEIGHT and BLOCK_WIDTH - 1 give those
    // values directly
    unsigned int least_heights[PIXEL_SIZES] = {
        SWIZZLE_LEAST_HEIGHT, SWIZZLE_LEAST_HEIGHT, SWIZZLE_LEAST_HEIGHT};
    unsigned int block_x_masks[PIXEL_SIZES] = {BLOCK_WIDTH - 1, BLOCK_WIDTH - 1,
                                               BLOCK_WIDTH - 1};
    unsigned int block_y_masks[PIXEL_SIZES] = {
        BLOCK_HEIGHT - 1, BLOCK_HEIGHT - 1, BLOCK_HEIGHT_32BPP - 1};
    // @bug logic: this path ignores area, point and pitch. it copies the entire
    // texture starting at source, which assumes tightly packed rows and reads
    // beyond smaller source buffers
    if (width <= ROW_ORDER_MAX_WIDTH || height <= ROW_ORDER_MAX_HEIGHT) {
        memcpy(dest, source, width * height * pixel_bytes);
        return;
    }
    if (!area && !point && !pitch) {
        if (pixel_bytes == 4) {
            if (width >= SWIZZLE_LEAST_WIDTH_32BPP &&
                height >= SWIZZLE_LEAST_HEIGHT) {
                texture_swizzle_32bpp(source, dest, width, height);
                return;
            }
        } else if (pixel_bytes == 2) {
            if (width >= SWIZZLE_LEAST_WIDTH &&
                height >= SWIZZLE_LEAST_HEIGHT) {
                texture_swizzle_16bpp(source, dest, width, height);
                return;
            }
        } else if (width >= SWIZZLE_LEAST_WIDTH &&
                   height >= SWIZZLE_LEAST_HEIGHT) {
            texture_swizzle_8bpp(source, dest, width, height);
            return;
        }
    }
    // @hack redundant: height_address is a reference to the address of height,
    // bound before a barrier and read after it. assigning rect.dest_height =
    // height skips the reference
    const unsigned int *const &height_address = &height;
    _ReadWriteBarrier();
    SwizzleRectState rect;
    // @hack spelling: initialize pixel_bytes first, height before width and
    // source last, even though the fields appear in a different order
    rect.pixel_bytes = pixel_bytes;
    rect.dest_height = *height_address;
    rect.dest_width = width;
    if (!point) {
        rect.dest_x = 0;
        rect.dest_y = 0;
    } else {
        rect.dest_x = point->x;
        rect.dest_y = point->y;
    }
    rect.dest = (unsigned char *)dest;
    rect.source = (const unsigned char *)source;
    // @hack spelling: both paths store dimensions before coordinates and height
    // before width, reversing the field order
    if (!area) {
        rect.height = height;
        rect.width = width;
        rect.left = 0;
        rect.top = 0;
    } else {
        rect.height = area->y2 - area->y1;
        rect.width = area->x2 - area->x1;
        rect.left = area->x1;
        rect.top = area->y1;
    }
    rect.pitch = pitch ? pitch : width * pixel_bytes;
    rect.swizzler.Init(width, height, 0);
    // @hack redundant: the pair copy saves these masks again before use
    rect.kept_mask_u = rect.swizzler.m_MaskU;
    rect.kept_mask_v = rect.swizzler.m_MaskV;
    if (rect.height == 0 || rect.width == 0) {
        return;
    }
    // @hack type: a cast and a byte offset read the tables.
    // block_x_masks[pixel_bytes >> 1] indexes the same entry
    unsigned int offset = (pixel_bytes >> 1) * sizeof(unsigned int);
    unsigned int block_x_mask =
        *(unsigned int *)((unsigned char *)&block_x_masks + offset);
    height = *(unsigned int *)((unsigned char *)&block_y_masks + offset);
    // pair copies require an even starting column and width. copy a single
    // column at either edge to align the rest
    if (rect.dest_x & 1) {
        column_copy(&rect, 0, 0, rect.height);
        rect.left++;
        rect.dest_x++;
        rect.width--;
        if (rect.width == 0) {
            return;
        }
    }
    if (rect.width & 1) {
        rect.width--;
        column_copy(&rect, rect.width, 0, rect.height);
        if (rect.width == 0) {
            return;
        }
    }
    // copy whole blocks when the destination meets the minimum dimensions. pair
    // copies handle the borders or the entire remaining rectangle if no block
    // fits
    if (((rect.dest_x + block_x_mask) & ~block_x_mask) <
            ((rect.dest_x + rect.width) & ~block_x_mask) &&
        ((rect.dest_y + height) & ~height) <
            ((rect.dest_y + rect.height) & ~height) &&
        rect.dest_width >=
            *(unsigned int *)((unsigned char *)&least_widths + offset) &&
        rect.dest_height >=
            *(unsigned int *)((unsigned char *)&least_heights + offset)) {
        // @hack redundant: a barrier before the test and one inside it
        _ReadWriteBarrier();
        if (rect.dest_y & height) {
            _ReadWriteBarrier();
            unsigned int rows_above = -rect.dest_y & height;
            pairs_copy(&rect, 0, 0, rect.width, rows_above);
            rect.top += rows_above;
            rect.dest_y += rows_above;
            rect.height -= rows_above;
        }
        // @hack redundant: a barrier separates the copy and mask operations. a
        // single height & rect.height computes the same value
        unsigned int rows_below = height;
        _ReadWriteBarrier();
        rows_below &= rect.height;
        if (rows_below) {
            rect.height -= rows_below;
            pairs_copy(&rect, 0, rect.height, rect.width, rows_below);
        }
        if (rect.dest_x & block_x_mask) {
            unsigned int columns_before = -rect.dest_x & block_x_mask;
            pairs_copy(&rect, 0, 0, columns_before, rect.height);
            rect.dest_x += columns_before;
            rect.left += columns_before;
            rect.width -= columns_before;
        }
        unsigned int columns_after = block_x_mask & rect.width;
        if (columns_after) {
            rect.width -= columns_after;
            pairs_copy(&rect, rect.width, 0, columns_after, rect.height);
        }
        // rect.width and rect.height now count blocks. each block row starts at
        // u in the destination and row_start in the source
        unsigned int step_u = rect.swizzler.m_MaskU & BLOCK_STEP_U_BITS;
        if (rect.pixel_bytes == 4) {
            height = rect.swizzler.m_MaskV & BLOCK_STEP_V_BITS_32BPP;
            unsigned int u = rect.swizzler.SwizzleU(rect.dest_x);
            unsigned int v = rect.swizzler.SwizzleV(rect.dest_y);
            rect.width /= BLOCK_WIDTH;
            rect.source += rect.top * rect.pitch + rect.left * 4;
            rect.height /= BLOCK_HEIGHT_32BPP;
            block_x_mask = rect.width;
            const unsigned char *row_start;
            // @asm opcode: BLOCK_LOOP_NOPS emits 28 nops
            // clang-format off
            __asm {
                mov esi, rect.source
                mov edi, rect.dest
                // @bug logic: the block loops advance source rows by
                // rect.dest_width pixels instead of rect.pitch bytes. when the
                // strides differ, only the first row in each block starts in
                // the right place. a smaller pitch can cause a read beyond
                // source
                mov edx, rect.dest_width
                shl edx, 2
                mov ebx, u
                mov ecx, v
                mov row_start, esi
                align 16
            next4:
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
                and ebx, rect.swizzler.m_MaskU
                dec rect.width
                jnz next4
                mov esi, block_x_mask
                mov ebx, u
                mov rect.width, esi
                mov esi, row_start
                mov eax, rect.pitch
                sub ecx, height
                lea esi, [esi + eax * 4]
                and ecx, rect.swizzler.m_MaskV
                mov row_start, esi
                dec rect.height
                jnz next4
            }
            // clang-format on
        } else {
            height = rect.swizzler.m_MaskV & BLOCK_STEP_V_BITS;
            unsigned int u = rect.swizzler.SwizzleU(rect.dest_x);
            unsigned int v = rect.swizzler.SwizzleV(rect.dest_y);
            if (rect.pixel_bytes == 2) {
                rect.width /= BLOCK_WIDTH;
                rect.source += rect.top * rect.pitch + rect.left * 2;
                rect.height /= BLOCK_HEIGHT;
                block_x_mask = rect.width;
                const unsigned char *row_start;
                // @asm opcode: BLOCK_LOOP_NOPS emits 28 nops
                // clang-format off
                __asm {
                    mov esi, rect.source
                    mov edi, rect.dest
                    mov edx, rect.dest_width
                    shl edx, 1
                    mov ebx, u
                    mov ecx, v
                    mov row_start, esi
                    align 16
                next2:
                    movups xmm0, [esi]
                    movups xmm1, [esi + edx]
                    add esi, edx
                    mov eax, ebx
                    movups xmm4, [esi + edx]
                    movups xmm5, [esi + edx * 2]
                    or eax, ecx
                    movaps xmm2, xmm0
                    movaps xmm6, xmm4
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
                    and ebx, rect.swizzler.m_MaskU
                    dec rect.width
                    jnz next2
                    mov esi, block_x_mask
                    mov ebx, u
                    mov rect.width, esi
                    mov esi, row_start
                    mov eax, rect.pitch
                    sub ecx, height
                    lea esi, [esi + eax * 8]
                    and ecx, rect.swizzler.m_MaskV
                    mov row_start, esi
                    dec rect.height
                    jnz next2
                }
                // clang-format on
            } else {
                rect.width /= BLOCK_WIDTH;
                // @hack redundant: rect.pixel_bytes is 1 here, so multiplying
                // rect.left by it leaves rect.left
                rect.source +=
                    rect.top * rect.pitch + rect.left * rect.pixel_bytes;
                rect.height /= BLOCK_HEIGHT;
                block_x_mask = rect.width;
                const unsigned char *row_start;
                // @asm opcode: BLOCK_LOOP_NOPS emits 28 nops
                // clang-format off
                __asm {
                    mov esi, rect.source
                    mov edi, rect.dest
                    mov edx, rect.dest_width
                    mov ebx, u
                    mov ecx, v
                    mov row_start, esi
                    align 16
                next1:
                    movq mm0, [esi]
                    movq mm1, [esi + edx]
                    add esi, edx
                    mov eax, ebx
                    movq mm4, [esi + edx]
                    movq mm5, [esi + edx * 2]
                    or eax, ecx
                    movq mm2, mm0
                    movq mm6, mm4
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
                    add esi, 0x8
                    and ebx, rect.swizzler.m_MaskU
                    dec rect.width
                    jnz next1
                    mov eax, block_x_mask
                    mov ebx, u
                    mov rect.width, eax
                    mov esi, row_start
                    mov eax, rect.pitch
                    sub ecx, height
                    lea esi, [esi + eax * 8]
                    and ecx, rect.swizzler.m_MaskV
                    mov row_start, esi
                    dec rect.height
                    jnz next1
                    emms
                }
                // clang-format on
            }
        }
    } else {
        // @hack spelling: pairs_copy written out, with the height stored before
        // the width, instead of the call pairs_copy(&rect, 0, 0, rect.width,
        // rect.height)
        rect.part_x = 0;
        rect.part_y = 0;
        rect.part_height = rect.height;
        rect.part_width = rect.width;
        if (rect.pixel_bytes == 4) {
            pairs_copy_32bpp(&rect);
        } else if (rect.pixel_bytes == 2) {
            pairs_copy_16bpp(&rect);
        } else {
            pairs_copy_8bpp(&rect);
        }
    }
}

// copy a single column one pixel at a time
// @hack link: ordinary inline makes each column copy jump here
template <class Pixel>
static __forceinline void column_copy_as(SwizzleRectState *rect)
{
    unsigned int u = rect->swizzler.SwizzleU(rect->dest_x + rect->part_x);
    unsigned int v = rect->swizzler.SwizzleV(rect->dest_y + rect->part_y);
    // @hack redundant: SetU(0), which nothing reads
    rect->swizzler.SetU(0);
    rect->swizzler.SetV(v);
    const Pixel *from =
        (const Pixel *)(rect->source +
                        (rect->top + rect->part_y) * rect->pitch +
                        (rect->left + rect->part_x) * sizeof(Pixel));
    Pixel *to = (Pixel *)rect->dest + u;
    for (unsigned int rows_left = rect->part_height; rows_left; rows_left--) {
        to[rect->swizzler.m_v] = *from;
        rect->swizzler.IncV();
        from = (const Pixel *)((const unsigned char *)from + rect->pitch);
    }
}

// treat each pair as one double-width pixel. divide both masks and coordinates
// by two because each pair index is half the first pixel index
// @hack link: ordinary inline makes each pair copy jump here
template <class Pair>
static __forceinline void pairs_copy_as(SwizzleRectState *rect)
{
    const unsigned int pixel_bytes = sizeof(Pair) / 2;
    rect->kept_mask_u = rect->swizzler.m_MaskU;
    rect->kept_mask_v = rect->swizzler.m_MaskV;
    unsigned int u = rect->swizzler.SwizzleU(rect->dest_x + rect->part_x);
    unsigned int v = rect->swizzler.SwizzleV(rect->dest_y + rect->part_y);
    rect->swizzler.m_MaskU >>= 1;
    rect->swizzler.m_MaskV >>= 1;
    // @hack spelling: halve u and v after the masks instead of shifting when
    // each coordinate is assigned
    u >>= 1;
    v >>= 1;
    unsigned int skip = rect->pitch - rect->part_width * pixel_bytes;
    const Pair *from =
        (const Pair *)(rect->source + (rect->top + rect->part_y) * rect->pitch +
                       (rect->left + rect->part_x) * pixel_bytes);
    Pair *to = (Pair *)rect->dest;
    rect->swizzler.SetV(v);
    for (unsigned int rows_left = rect->part_height; rows_left; rows_left--) {
        rect->swizzler.SetU(u);
        for (int pairs_left = rect->part_width >> 1; pairs_left; pairs_left--) {
            to[rect->swizzler.Get2D()] = *from++;
            rect->swizzler.IncU();
        }
        rect->swizzler.IncV();
        from = (const Pair *)((const unsigned char *)from + skip);
    }
    rect->swizzler.m_MaskU = rect->kept_mask_u;
    rect->swizzler.m_MaskV = rect->kept_mask_v;
}

void column_copy_32bpp(SwizzleRectState *rect)
{
    column_copy_as<unsigned int>(rect);
}

void pairs_copy_16bpp(SwizzleRectState *rect)
{
    pairs_copy_as<unsigned int>(rect);
}

void column_copy_16bpp(SwizzleRectState *rect)
{
    column_copy_as<unsigned short>(rect);
}

void pairs_copy_8bpp(SwizzleRectState *rect)
{
    pairs_copy_as<unsigned short>(rect);
}

void column_copy_8bpp(SwizzleRectState *rect)
{
    column_copy_as<unsigned char>(rect);
}

void pairs_copy_32bpp(SwizzleRectState *rect)
{
    pairs_copy_as<unsigned __int64>(rect);
}
