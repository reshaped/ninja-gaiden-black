// pack texture dimensions and pixel layout into the Format and Size words

#include "d3d8/format.h"
#include "d3d8/section.h"

#define CUBE_FACES 6

#define LARGER(a, b) ((a) > (b) ? (a) : (b))

unsigned int __stdcall texture_header_encode(
    unsigned int width, unsigned int height, unsigned int depth,
    unsigned int levels, unsigned int format, unsigned int pitch, int cube,
    int volume, unsigned int *format_out, unsigned int *size_out)
{
    unsigned int pixel_bits = format_info[format] & FORMAT_PIXEL_BITS;
    unsigned int bytes = 0;
    unsigned int log_width, log_height, log_depth;
    unsigned int size_width, size_height;
    if (!(format_info[format] & FORMAT_SWIZZLED) &&
        !format_is_compressed(format)) {
        log_depth = 0;
        log_height = 0;
        log_width = 0;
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
        log_width = lowest_set_bit(width);
        log_height = lowest_set_bit(height);
        log_depth = lowest_set_bit(depth);
        size_width = 0;
        size_height = 0;
        unsigned int least_log =
            format_is_compressed(format) ? COMPRESSED_BLOCK_SIDE_LOG : 0;
        if (levels == 0) {
            levels = LARGER(log_width, LARGER(log_height, log_depth)) + 1;
        }
        // each level's sides are half the last level's, down to 1 pixel
        unsigned int level_log_width = log_width;
        unsigned int level_log_height = log_height;
        unsigned int level_log_depth = log_depth;
        for (unsigned int levels_left = levels; levels_left; levels_left--) {
            bytes +=
                (1 << (larger(level_log_width, least_log) +
                       larger(level_log_height, least_log) + level_log_depth)) *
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
