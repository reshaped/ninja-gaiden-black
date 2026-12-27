// locating texture levels and creating surface headers for them

#include <d3d8types.h>
#include "d3d8/format.h"
#include "d3d8/resource.h"
#include "d3d8/section.h"

// sum the mip levels of one cube face. width and height halve at each level
// down to one pixel, subject to the minimum storage block size
// @hack redundant: the loop decrements log_depth even though cube faces are
// always one slice deep
static __forceinline unsigned int
face_bytes(unsigned int log_depth, unsigned int log_height,
           unsigned int log_width, unsigned int levels, unsigned int pixel_bits,
           unsigned int least_log)
{
    unsigned int bytes = 0;
    while (levels--) {
        bytes += (1 << (larger(log_width, least_log) +
                        larger(log_height, least_log))) *
                 pixel_bits / 8;
        if (log_width > 0) {
            log_width--;
        }
        if (log_height > 0) {
            log_height--;
        }
        if (log_depth > 0) {
            log_depth--;
        }
    }
    return bytes;
}

void __stdcall texture_level_layout(D3DTexture *texture, unsigned int face,
                                    unsigned int level, unsigned int *data_out,
                                    unsigned int *pitch_out,
                                    unsigned int *slice_out,
                                    unsigned int *format_out,
                                    unsigned int *size_out)
{
    unsigned int data = texture->Data | PHYSICAL_MAP;
    // @hack spelling: pixel_bits calculated before the size test rather than in
    // the first arm, which alone reads it
    unsigned int pixel_bits =
        format_info[(texture->Format & D3DFORMAT_FORMAT_MASK) >>
                    D3DFORMAT_FORMAT_SHIFT] &
        FORMAT_PIXEL_BITS;
    unsigned int pitch, slice;
    unsigned int size = texture->Size;
    if (size == 0) {
        int code =
            (texture->Format & D3DFORMAT_FORMAT_MASK) >> D3DFORMAT_FORMAT_SHIFT;
        unsigned int log_width =
            (texture->Format & D3DFORMAT_USIZE_MASK) >> D3DFORMAT_USIZE_SHIFT;
        unsigned int log_height =
            (texture->Format & D3DFORMAT_VSIZE_MASK) >> D3DFORMAT_VSIZE_SHIFT;
        unsigned int log_depth =
            (texture->Format & D3DFORMAT_PSIZE_MASK) >> D3DFORMAT_PSIZE_SHIFT;
        unsigned int least_log =
            format_is_compressed(code) ? COMPRESSED_BLOCK_SIDE_LOG : 0;
        if (face) {
            data += ((face_bytes(log_depth, log_height, log_width,
                                 (texture->Format & D3DFORMAT_MIPMAP_MASK) >>
                                     D3DFORMAT_MIPMAP_SHIFT,
                                 pixel_bits, least_log) +
                      D3DTEXTURE_CUBEFACE_ALIGNMENT - 1) &
                     ~(D3DTEXTURE_CUBEFACE_ALIGNMENT - 1)) *
                    face;
        }
        // step data and the logarithms past each level before level
        for (unsigned int levels_left = level; levels_left; levels_left--) {
            data += (1 << (larger(log_width, least_log) +
                           larger(log_height, least_log) + log_depth)) *
                    pixel_bits / 8;
            if (log_width > 0) {
                log_width--;
            }
            if (log_height > 0) {
                log_height--;
            }
            if (log_depth > 0) {
                log_depth--;
            }
        }
        unsigned int format =
            log_depth << D3DFORMAT_PSIZE_SHIFT |
            log_height << D3DFORMAT_VSIZE_SHIFT |
            log_width << D3DFORMAT_USIZE_SHIFT |
            (texture->Format & ~(D3DFORMAT_PSIZE_MASK | D3DFORMAT_VSIZE_MASK |
                                 D3DFORMAT_USIZE_MASK));
        log_width = larger(log_width, least_log);
        log_height = larger(log_height, least_log);
        switch ((int)((texture->Format & D3DFORMAT_FORMAT_MASK) >>
                      D3DFORMAT_FORMAT_SHIFT)) {
        case D3DFMT_DXT1:
            pitch = (1 << log_width) *
                    (DXT1_BLOCK_BYTES >> COMPRESSED_BLOCK_SIDE_LOG);
            break;
        case D3DFMT_DXT3:
        case D3DFMT_DXT5:
            pitch = (1 << log_width) *
                    (DXT3_DXT5_BLOCK_BYTES >> COMPRESSED_BLOCK_SIDE_LOG);
            break;
        default:
            pitch = (1 << log_width) * pixel_bits / 8;
            break;
        }
        slice = (1 << (log_width + log_height)) * pixel_bits / 8;
        *format_out = format;
        *size_out = texture->Size;
    } else {
        pitch = (((size & D3DSIZE_PITCH_MASK) >> D3DSIZE_PITCH_SHIFT) + 1) *
                D3DTEXTURE_PITCH_ALIGNMENT;
        unsigned int height =
            ((size & D3DSIZE_HEIGHT_MASK) >> D3DSIZE_HEIGHT_SHIFT) + 1;
        slice = height * pitch;
        *format_out = texture->Format;
        *size_out = texture->Size;
    }
    *data_out = data;
    *pitch_out = pitch;
    *slice_out = slice;
}
