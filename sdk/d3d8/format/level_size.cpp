// depth ranges, texture dimensions, row pitch and slice size

#include <d3d8types.h>
#include "d3d8/format.h"
#include "d3d8/section.h"

void depth_format_max(const D3DSurface *surface, float *max)
{
    switch ((surface->Format & D3DFORMAT_FORMAT_MASK) >>
            D3DFORMAT_FORMAT_SHIFT) {
    case D3DFMT_D16:
    case D3DFMT_LIN_D16:
        *max = DEPTH_D16_MAX;
        break;
    case D3DFMT_D24S8:
    case D3DFMT_LIN_D24S8:
        *max = DEPTH_D24_MAX;
        break;
    case D3DFMT_F16:
    case D3DFMT_LIN_F16:
        *max = DEPTH_F16_MAX;
        break;
    case D3DFMT_F24S8:
    case D3DFMT_LIN_F24S8:
        *max = DEPTH_F24_MAX;
        break;
    default:
        __assume(0);
    }
}

void __stdcall texture_level_size(D3DTexture *texture, unsigned int level,
                                  unsigned int *width_out,
                                  unsigned int *height_out,
                                  unsigned int *depth_out,
                                  unsigned int *pitch_out,
                                  unsigned int *slice_out)
{
    unsigned int size = texture->Size;
    if (size == 0) {
        // a negative log2 dimension means this mip level would be smaller than
        // one pixel along that axis
        int log_width = ((texture->Format & D3DFORMAT_USIZE_MASK) >>
                         D3DFORMAT_USIZE_SHIFT) -
                        level;
        int log_height = ((texture->Format & D3DFORMAT_VSIZE_MASK) >>
                          D3DFORMAT_VSIZE_SHIFT) -
                         level;
        int log_depth = ((texture->Format & D3DFORMAT_PSIZE_MASK) >>
                         D3DFORMAT_PSIZE_SHIFT) -
                        level;
        unsigned int pixel_bits =
            format_info[(texture->Format & D3DFORMAT_FORMAT_MASK) >>
                        D3DFORMAT_FORMAT_SHIFT] &
            FORMAT_PIXEL_BITS;
        *height_out = 1 << (log_height > 0 ? log_height : 0);
        *depth_out = 1 << (log_depth > 0 ? log_depth : 0);
        *width_out = 1 << (log_width > 0 ? log_width : 0);
        int code =
            (texture->Format & D3DFORMAT_FORMAT_MASK) >> D3DFORMAT_FORMAT_SHIFT;
        int least_log =
            format_is_compressed(code) ? COMPRESSED_BLOCK_SIDE_LOG : 0;
        unsigned int columns =
            1 << (least_log > log_width ? least_log : log_width);
        unsigned int rows =
            1 << (least_log > log_height ? least_log : log_height);
        // @hack spelling: each case stores *pitch_out instead of storing a
        // pitch once after the switch
        switch (code) {
        case D3DFMT_DXT1:
            *pitch_out =
                columns * (DXT1_BLOCK_BYTES >> COMPRESSED_BLOCK_SIDE_LOG);
            break;
        case D3DFMT_DXT3:
        case D3DFMT_DXT5:
            *pitch_out =
                columns * (DXT3_DXT5_BLOCK_BYTES >> COMPRESSED_BLOCK_SIDE_LOG);
            break;
        default:
            *pitch_out = columns * pixel_bits / 8;
            break;
        }
        *slice_out = rows * columns * pixel_bits / 8;
    } else {
        *width_out = (size & D3DSIZE_WIDTH_MASK) + 1;
        *height_out =
            ((size & D3DSIZE_HEIGHT_MASK) >> D3DSIZE_HEIGHT_SHIFT) + 1;
        *depth_out = 1;
        *pitch_out =
            (((size & D3DSIZE_PITCH_MASK) >> D3DSIZE_PITCH_SHIFT) + 1) *
            D3DTEXTURE_PITCH_ALIGNMENT;
        *slice_out = *height_out * *pitch_out;
    }
}
