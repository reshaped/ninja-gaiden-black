// pack texture and surface headers and compute the size of their pixel data

#include <xgraphics.h>
#ifndef NGB_ARM64
#include "xgraphics/section.h"
#endif
#include "xgraphics/swizzle.h"

#define XG_FORMAT_CODES (D3DFMT_LIN_R8G8B8A8 + 1)
#define XG_FORMAT_SWIZZLED 0x1
// mask for the bits per pixel field (4 through 32)
#define XG_FORMAT_PIXEL_BITS 0x3c
// each D3DFORMAT's XG_FORMAT_ bits, or 0 for a code that is no format. nothing
// reads an entry's other bits
unsigned char xg_format_info[XG_FORMAT_CODES] = {
#include "xgraphics/texture/xg_format_info.inc"
};

#define CUBE_FACES 6
#define COMPRESSED_BLOCK_SIDE_LOG 2 // a block is 4 by 4 pixels

#define LARGER(a, b) ((a) > (b) ? (a) : (b))

// @hack link: inline on xg_format_is_compressed. both calls stay calls, but the
// compiler counts every register as lost across a call to an inline function.
// without inline, xg_texture_header_encode and its callers keep their values in
// other registers
inline bool xg_format_is_compressed(unsigned int format)
{
    switch (format) {
    case D3DFMT_DXT1:
    case D3DFMT_DXT3:
    case D3DFMT_DXT5:
        return true;
    }
    return false;
}

unsigned int __stdcall
xg_texture_header_encode(unsigned int width, unsigned int height,
                         unsigned int depth, unsigned int levels,
                         unsigned int format, unsigned int pitch,
                         unsigned char volume, unsigned int *format_out,
                         unsigned int *size_out, unsigned char cube)
{
    unsigned int bytes = 0;
    unsigned int pixel_bits = xg_format_info[format] & XG_FORMAT_PIXEL_BITS;
    unsigned int log_width, log_height, log_depth;
    unsigned int size_width, size_height;
    if (!(xg_format_info[format] & XG_FORMAT_SWIZZLED) &&
        !xg_format_is_compressed(format)) {
        log_width = log_height = log_depth = 0;
        if (levels == 0) {
            levels = 1;
        }
        if (pitch == 0) {
            pitch = (pixel_bits * width / 8 + D3DTEXTURE_PITCH_ALIGNMENT - 1) &
                    ~(D3DTEXTURE_PITCH_ALIGNMENT - 1);
        }
        size_width = width;
        size_height = height;
        bytes = height * pitch;
    } else {
        log_width = xg_lowest_set_bit(width);
        log_height = xg_lowest_set_bit(height);
        log_depth = xg_lowest_set_bit(depth);
        size_width = 0;
        size_height = 0;
        unsigned int least_log =
            xg_format_is_compressed(format) ? COMPRESSED_BLOCK_SIDE_LOG : 0;
        if (levels == 0) {
            levels = LARGER(log_width, LARGER(log_height, log_depth)) + 1;
        }
        // each level's sides are half the last level's, down to 1 pixel. a
        // compressed level still takes a whole block
        unsigned int level_log_width = log_width;
        unsigned int level_log_height = log_height;
        unsigned int level_log_depth = log_depth;
        for (unsigned int levels_left = levels; levels_left; levels_left--) {
            bytes +=
                (1 << (LARGER(level_log_width, least_log) +
                       LARGER(level_log_height, least_log) + level_log_depth)) *
                pixel_bits / 8;
            if (level_log_width > 0) {
                level_log_width--;
            }
            if (level_log_height > 0) {
                level_log_height--;
            }
            if (level_log_depth > 0) {
                level_log_depth--;
            }
        }
        if (cube) {
            bytes = ((bytes + D3DTEXTURE_CUBEFACE_ALIGNMENT - 1) &
                     ~(D3DTEXTURE_CUBEFACE_ALIGNMENT - 1)) *
                    CUBE_FACES;
        }
    }
    *format_out = log_depth << D3DFORMAT_PSIZE_SHIFT |
                  log_height << D3DFORMAT_VSIZE_SHIFT |
                  log_width << D3DFORMAT_USIZE_SHIFT |
                  levels << D3DFORMAT_MIPMAP_SHIFT |
                  format << D3DFORMAT_FORMAT_SHIFT |
                  (volume ? 3 : 2) << D3DFORMAT_DIMENSION_SHIFT |
                  (cube ? D3DFORMAT_CUBEMAP : 0) |
                  D3DFORMAT_BORDERSOURCE_COLOR | D3DFORMAT_DMACHANNEL_A;
    // size_width is 0 for a swizzled or compressed format, whose Size is 0
    if (size_width) {
        *size_out =
            (pitch / D3DTEXTURE_PITCH_ALIGNMENT - 1) << D3DSIZE_PITCH_SHIFT |
            (size_height - 1) << D3DSIZE_HEIGHT_SHIFT | (size_width - 1);
    } else {
        *size_out = 0;
    }
    return bytes;
}
