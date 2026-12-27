// scissor rectangles can include or exclude regions of the render target

#include <d3d8.h>
#include <d3d8types.h>
#include <string.h>
#include "d3d8/device.h"
#include "d3d8/math.h"
#include "d3d8/push_buffer.h"
#include "d3d8/section.h"

// a surface clip word packs the origin into the low half and width or height
// into the high half. window clipping supports up to eight rectangles. each
// window clip word holds the near edge in the low half and the far edge minus
// one in the high half, except for the whole target
#define NV097_SET_SURFACE_CLIP_HORIZONTAL 0x200
#define NV097_SET_WINDOW_CLIP_TYPE 0x2b4
#define NV097_SET_WINDOW_CLIP_HORIZONTAL 0x2c0
#define NV097_SET_WINDOW_CLIP_VERTICAL 0x2e0
// D3DDevice_SetScissors passes exclusive as the clip type. zero keeps drawing
// inside the rectangles
#define WINDOW_CLIP_INCLUSIVE 0

// use the surface clip for the viewport or a single inclusive rectangle and
// leave the window clip at full size. for all other cases, use the full surface
// and set the window clip to the supplied rectangles
void __stdcall D3DDevice_SetScissors(unsigned int count, unsigned int exclusive,
                                     const D3DRECT *rects)
{
    D3DDevice *device = D3D__pDevice;
    float scale_x = device->scale_x;
    float scale_y = device->scale_y;
    PushWord *put = push_begin(device);
    // @hack spelling: write through end and jump past the single-rectangle case
    // instead of advancing put in each branch. keep both the pointer and index
    // into rects. round each scaled far edge before the near edge and pack both
    // halves into the variable for the near edge before storing
    PushWord *end;
    int x, y, width, height;
    if (count == 0) {
        x = float_truncate(device->viewport.X * scale_x + 0.5F);
        y = float_truncate(device->viewport.Y * scale_y + 0.5F);
        width = float_truncate(device->viewport.Width * scale_x + 0.5F);
        height = float_truncate(device->viewport.Height * scale_y + 0.5F);
    } else if (count == 1 && !exclusive) {
        x = float_truncate(rects->x1 * scale_x + 0.5F);
        y = float_truncate(rects->y1 * scale_y + 0.5F);
        width = float_truncate(rects->x2 * scale_x + 0.5F) - x;
        height = float_truncate(rects->y2 * scale_y + 0.5F) - y;
    } else {
        command_write(command_write_two(
                          put,
                          PUSH_COMMAND(NV097_SET_SURFACE_CLIP_HORIZONTAL, 2),
                          device->clip_width << 16, device->clip_height << 16),
                      PUSH_COMMAND(NV097_SET_WINDOW_CLIP_TYPE, 1), exclusive);
        end = put + 5;
        const D3DRECT *rect = rects;
        for (unsigned int i = 0; i < count; i++) {
            float left = rect->x1 * scale_x;
            float right = rect->x2 * scale_x;
            unsigned int x2 = float_truncate(right + 0.5F);
            unsigned int x1 = float_truncate(left + 0.5F);
            x1 |= (x2 - 1) << 16;
            end[0] = PUSH_COMMAND(NV097_SET_WINDOW_CLIP_HORIZONTAL, 1) + i * 4;
            end[1] = x1;
            float top = rect->y1 * scale_y;
            float bottom = rect->y2 * scale_y;
            unsigned int y2 = float_truncate(bottom + 0.5F);
            unsigned int y1 = float_truncate(top + 0.5F);
            y1 |= (y2 - 1) << 16;
            end[2] = PUSH_COMMAND(NV097_SET_WINDOW_CLIP_VERTICAL, 1) + i * 4;
            end[3] = y1;
            end += 4;
            rect++;
        }
        goto done;
    }
    put[0] = PUSH_COMMAND(NV097_SET_SURFACE_CLIP_HORIZONTAL, 2);
    put[1] = width << 16 | x;
    put[2] = height << 16 | y;
    put[3] = PUSH_COMMAND(NV097_SET_WINDOW_CLIP_TYPE, 1);
    put[4] = WINDOW_CLIP_INCLUSIVE;
    // the whole target. nothing is taken off its far edges
    end = command_write(put + 5,
                        PUSH_COMMAND(NV097_SET_WINDOW_CLIP_HORIZONTAL, 1),
                        device->clip_width << 16);
    end = command_write(end, PUSH_COMMAND(NV097_SET_WINDOW_CLIP_VERTICAL, 1),
                        device->clip_height << 16);
done:
    device->put = end;
    memcpy(device->scissors, rects, count * sizeof(D3DRECT));
    device->scissor_count = count;
    device->scissors_exclusive = exclusive;
}
