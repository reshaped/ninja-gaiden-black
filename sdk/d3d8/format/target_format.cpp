// GPU format word for the render target and depth buffer

#include <d3d8types.h>
#include "d3d8/format.h"
#include "d3d8/section.h"

// the target's colour format, bits 0 to 3, named for each one's D3DFORMAT
#define SURFACE_FORMAT_COLOR_X1R5G5B5 0x1
#define SURFACE_FORMAT_COLOR_R5G6B5 0x3
#define SURFACE_FORMAT_COLOR_X8R8G8B8 0x4
#define SURFACE_FORMAT_COLOR_A8R8G8B8 0x8
#define SURFACE_FORMAT_COLOR_L8 0x9
#define SURFACE_FORMAT_COLOR_G8B8 0xa
// the depth buffer's format, bits 4 to 7: 16 bits of depth, or 24
#define SURFACE_FORMAT_DEPTH_16 0x10
#define SURFACE_FORMAT_DEPTH_24 0x20
// where a swizzled target's word holds the logarithms of its sides
#define SURFACE_FORMAT_WIDTH_SHIFT 16
#define SURFACE_FORMAT_HEIGHT_SHIFT 24

unsigned int surface_format_word(D3DSurface *target, D3DSurface *depth)
{
    unsigned int format =
        (target->Format & D3DFORMAT_FORMAT_MASK) >> D3DFORMAT_FORMAT_SHIFT;
    unsigned int word;
    bool swizzled;
    switch (format) {
    case D3DFMT_A8R8G8B8:
        word = SURFACE_FORMAT_COLOR_A8R8G8B8;
        swizzled = true;
        break;
    case D3DFMT_LIN_A8R8G8B8:
        word = SURFACE_FORMAT_COLOR_A8R8G8B8;
        swizzled = false;
        break;
    case D3DFMT_X8R8G8B8:
        word = SURFACE_FORMAT_COLOR_X8R8G8B8;
        swizzled = true;
        break;
    case D3DFMT_LIN_X8R8G8B8:
        word = SURFACE_FORMAT_COLOR_X8R8G8B8;
        swizzled = false;
        break;
    case D3DFMT_R5G6B5:
        word = SURFACE_FORMAT_COLOR_R5G6B5;
        swizzled = true;
        break;
    case D3DFMT_LIN_R5G6B5:
        word = SURFACE_FORMAT_COLOR_R5G6B5;
        swizzled = false;
        break;
    case D3DFMT_X1R5G5B5:
        word = SURFACE_FORMAT_COLOR_X1R5G5B5;
        swizzled = true;
        break;
    case D3DFMT_LIN_X1R5G5B5:
        word = SURFACE_FORMAT_COLOR_X1R5G5B5;
        swizzled = false;
        break;
    case D3DFMT_LIN_L8:
        word = SURFACE_FORMAT_COLOR_L8;
        swizzled = false;
        break;
    case D3DFMT_LIN_G8B8:
        word = SURFACE_FORMAT_COLOR_G8B8;
        swizzled = false;
        break;
    default:
        __assume(0);
    }
    if (swizzled) {
        word |=
            SURFACE_FORMAT_SWIZZLE |
            (((target->Format & D3DFORMAT_USIZE_MASK) >> D3DFORMAT_USIZE_SHIFT)
             << SURFACE_FORMAT_WIDTH_SHIFT) |
            (((target->Format & D3DFORMAT_VSIZE_MASK) >> D3DFORMAT_VSIZE_SHIFT)
             << SURFACE_FORMAT_HEIGHT_SHIFT);
    } else {
        word |= SURFACE_FORMAT_PITCH;
    }
    if (depth) {
        switch ((depth->Format & D3DFORMAT_FORMAT_MASK) >>
                D3DFORMAT_FORMAT_SHIFT) {
        case D3DFMT_D16:
        case D3DFMT_F16:
        case D3DFMT_LIN_D16:
        case D3DFMT_LIN_F16:
            word |= SURFACE_FORMAT_DEPTH_16;
            break;
        case D3DFMT_D24S8:
        case D3DFMT_F24S8:
        case D3DFMT_LIN_D24S8:
        case D3DFMT_LIN_F24S8:
            word |= SURFACE_FORMAT_DEPTH_24;
            break;
        }
    } else if ((format_info[format] & FORMAT_PIXEL_BITS) == 32) {
        word |= SURFACE_FORMAT_DEPTH_24;
    } else {
        word |= SURFACE_FORMAT_DEPTH_16;
    }
    return word;
}
