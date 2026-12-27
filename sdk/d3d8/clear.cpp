// rectangular clears of the render target and depth buffer

#include <d3d8.h>
#include <d3d8types.h>
#include "d3d8/device.h"
#include "d3d8/format.h"
#include "d3d8/math.h"
#include "d3d8/push_buffer.h"
#include "d3d8/section.h"

// the first and last column a clear covers, the last in the high half. the
// method after it takes the rows alike
#define NV097_SET_CLEAR_RECT_HORIZONTAL 0x1d98

// the stencil's bits in a D3DFMT_D24S8 or D3DFMT_F24S8 word, below the depth
#define STENCIL_BITS 8

// bias that each float format case subtracts to turn the double exponent into
// the format exponent. F24 subtracts its bias from the high word of the double,
// and F16 from that word shifted right by 8
#define DEPTH_F16_BIAS 0x8000
#define DEPTH_F24_BIAS 0x8000000

void __stdcall D3DDevice_Clear(unsigned int count, const D3DRECT *rects,
                               unsigned int flags, unsigned int color, float z,
                               unsigned int stencil)
{
    unsigned int depth_word = 0;
    unsigned int format_word = 0;
    D3DDevice *device = D3D__pDevice;
    D3DSurface *depth = device->depth_buffer;
    D3DSurface *target = device->render_target;
    // a swizzled target is cleared as one stored in rows, and its own format
    // word is sent back after the last rectangle
    if (format_info[(target->Format & D3DFORMAT_FORMAT_MASK) >>
                    D3DFORMAT_FORMAT_SHIFT] &
        FORMAT_SWIZZLED) {
        format_word = surface_format_word(target, depth);
        unsigned int in_rows =
            (format_word & ~SURFACE_FORMAT_SWIZZLE) | SURFACE_FORMAT_PITCH;
        device->put =
            command_write(push_begin(device),
                          PUSH_COMMAND(NV097_SET_SURFACE_FORMAT, 1), in_rows);
    }
    // an R5G6B5 or X1R5G5B5 target takes the colour as its own 16-bit pixel:
    // each channel's top bits
    if (flags & D3DCLEAR_TARGET) {
        switch ((target->Format & D3DFORMAT_FORMAT_MASK) >>
                D3DFORMAT_FORMAT_SHIFT) {
        case D3DFMT_R5G6B5:
        case D3DFMT_LIN_R5G6B5:
            color = ((color & 0xf80000) >> 8) | ((color & 0xfc00) >> 5) |
                    ((color & 0xf8) >> 3);
            break;
        case D3DFMT_X1R5G5B5:
        case D3DFMT_LIN_X1R5G5B5:
            color = ((color & 0xf80000) >> 9) | ((color & 0xf800) >> 6) |
                    ((color & 0xf8) >> 3);
            break;
        }
    }
    if (!depth) {
        flags &= ~(D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL);
        if (!flags) {
            // @bug logic: this early return leaves a swizzled target in linear
            // mode. subsequent draws use rows until the GPU receives the format
            // again
            return;
        }
    }
    // encode z in the depth buffer format. D3DFMT_D24S8 and D3DFMT_F24S8 store
    // depth above the stencil bits. for floating-point depth, scale z by the
    // maximum, adjust the exponent bias and keep the high mantissa bits from
    // the double
    if (flags & D3DCLEAR_ZBUFFER) {
        switch ((depth->Format & D3DFORMAT_FORMAT_MASK) >>
                D3DFORMAT_FORMAT_SHIFT) {
        case D3DFMT_D16:
        case D3DFMT_LIN_D16: {
            int value = float_truncate(z * DEPTH_D16_MAX);
            if (value > DEPTH_D16_MAX) {
                value = DEPTH_D16_MAX;
            }
            depth_word = value < 0 ? 0 : value;
            break;
        }
        case D3DFMT_D24S8:
        case D3DFMT_LIN_D24S8: {
            int value = float_truncate(z * DEPTH_D24_MAX);
            if (value > DEPTH_D24_MAX) {
                value = DEPTH_D24_MAX;
            }
            depth_word = (value < 0 ? 0 : value) << STENCIL_BITS;
            break;
        }
        case D3DFMT_F16:
        case D3DFMT_LIN_F16:
            if (z == 0.0F) {
                depth_word = 0;
            } else {
                double scaled = z * DEPTH_F16_MAX;
                depth_word =
                    ((((unsigned int *)&scaled)[1] >> 8) - DEPTH_F16_BIAS) &
                    0xffff;
            }
            break;
        case D3DFMT_F24S8:
        case D3DFMT_LIN_F24S8:
            if (z == 0.0F) {
                depth_word = 0;
            } else {
                double scaled = z * DEPTH_F24_MAX;
                depth_word = ((((unsigned int *)&scaled)[1] - DEPTH_F24_BIAS) &
                              0xfffffff0)
                             << 4;
            }
            break;
        default:
            __assume(0);
        }
    }
    int left = device->viewport.X;
    int top = device->viewport.Y;
    int right = left + device->viewport.Width;
    int bottom = device->viewport.Y + device->viewport.Height;
    D3DRECT whole;
    if (!count) {
        whole.x1 = left;
        whole.y1 = top;
        whole.x2 = right;
        whole.y2 = bottom;
        rects = &whole;
        count = 1;
    }
    // each rectangle is cut to the viewport, and scaled to the chip's pixels
    do {
        int x1 = rects->x1 > left ? rects->x1 : left;
        int y1 = rects->y1 > top ? rects->y1 : top;
        int x2 = rects->x2 < right ? rects->x2 : right;
        int y2 = rects->y2 < bottom ? rects->y2 : bottom;
        if (x1 < x2 && y1 < y2) {
            x1 = float_truncate(x1 * device->scale_x + 0.5F);
            x2 = float_truncate(x2 * device->scale_x + 0.5F);
            y1 = float_truncate(y1 * device->scale_y + 0.5F);
            y2 = float_truncate(y2 * device->scale_y + 0.5F);
            PushWord *put = push_begin(device);
            put[0] = PUSH_COMMAND(NV097_SET_CLEAR_RECT_HORIZONTAL, 2);
            put[1] = ((x2 - 1) << 16) | x1;
            put[2] = ((y2 - 1) << 16) | y1;
            // one command sends the depth and stencil, the colour and the
            // flags: its values go to NV097_SET_ZSTENCIL_CLEAR_VALUE and the
            // two methods after it. the chip takes flags' D3DCLEAR_ bits as
            // they are
            put[3] = PUSH_COMMAND(NV097_SET_ZSTENCIL_CLEAR_VALUE, 3);
            put[4] = depth_word | stencil;
            put[5] = color;
            put[6] = flags;
            device->put = put + 7;
        }
        rects++;
    } while (--count);
    if (format_word) {
        device->put = command_write(push_begin(device),
                                    PUSH_COMMAND(NV097_SET_SURFACE_FORMAT, 1),
                                    format_word);
    }
}
