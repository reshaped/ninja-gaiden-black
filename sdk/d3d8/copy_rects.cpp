// hardware blits between surfaces

#include <d3d8.h>
#include <d3d8types.h>
#include "d3d8/device.h"
#include "d3d8/format.h"
#include "d3d8/push_buffer.h"
#include "d3d8/resource.h"
#include "d3d8/section.h"

#define NV062_SET_COLOR_FORMAT 0x300
#define NV062_SET_OFFSET_SOURCE 0x308
#define NV09F_SET_POINT_IN 0x300

// the colour formats of the copy, for pixels of one, two and four bytes
#define COPY_FORMAT_8 1
#define COPY_FORMAT_16 4
#define COPY_FORMAT_32 0xa

// a swizzled or compressed source is copied as one block of bytes: as one
// row up to COPY_ROW_MOST bytes, and in rows of COPY_ROW_BYTES past it
#define COPY_ROW_MOST 0x1fc0
#define COPY_ROW_BYTES 0x1000
// a block copied as one row takes its bytes rounded up to a multiple of
// COPY_PITCH_ALIGNMENT as its pitch
#define COPY_PITCH_ALIGNMENT 0x40

// callers must send the surface offsets, pitches and format first
// @hack link: use __forceinline because plain inline would make
// D3DDevice_CopyRects call this function out of line
static __forceinline void rects_copy(const D3DRECT *rects, const POINT *points,
                                     unsigned int count)
{
    D3DDevice *device = D3D__pDevice;
    // @hack spelling: end the loop with != and join the size halves with ^
    // rather than < and |. advance a points pointer beside the rectangle index
    // instead of using points[i]
    for (unsigned int i = 0; i != count; i++) {
        PushWord *put = push_begin(device);
        const D3DRECT *rect = &rects[i];
        unsigned int from = (unsigned int)rect->y1 << 16 | (rect->x1 & 0xffff);
        unsigned int to = (unsigned int)points->y << 16 | (points->x & 0xffff);
        unsigned int size = ((unsigned int)rect->y2 - rect->y1) << 16;
        size ^= ((unsigned int)rect->x2 - rect->x1) & 0xffff;
        device->put = command_write_three(
            put, PUSH_COMMAND(BLIT_SUBCHANNEL | NV09F_SET_POINT_IN, 3), from,
            to, size);
        points++;
    }
}

// copy_state.ColorFormat overrides the source pixel format unless zero
void __stdcall D3DDevice_CopyRects(D3DSurface *source, const D3DRECT *rects,
                                   unsigned int count, D3DSurface *dest,
                                   const POINT *points)
{
    int format =
        (source->Format & D3DFORMAT_FORMAT_MASK) >> D3DFORMAT_FORMAT_SHIFT;
    unsigned char info = format_info[format];
    unsigned int bytes = (info & FORMAT_PIXEL_BITS) / 8;
    unsigned int source_pitch = surface_pitch(source);
    unsigned int dest_pitch = surface_pitch(dest);
    // @hack type: declare as_block as int, not bool
    int as_block = (info & FORMAT_SWIZZLED) || format_is_compressed(format);
    D3DDevice *device = D3D__pDevice;
    unsigned int color_format = device->copy_state.ColorFormat;
    if (!count) {
        count = 1;
    }
    unsigned int width, rows;
    if (as_block) {
        unsigned int size = texture_slice_bytes((D3DTexture *)source);
        if (size <= COPY_ROW_MOST) {
            source_pitch =
                (size + COPY_PITCH_ALIGNMENT - 1) & ~(COPY_PITCH_ALIGNMENT - 1);
            dest_pitch = source_pitch;
            width = size;
            rows = 1;
        } else {
            source_pitch = COPY_ROW_BYTES;
            dest_pitch = COPY_ROW_BYTES;
            width = COPY_ROW_BYTES;
            rows = size / COPY_ROW_BYTES;
        }
        if (color_format == 0) {
            bytes = 1;
        } else {
            width /= bytes;
        }
    }
    if (color_format == 0) {
        switch (bytes) {
        case 1:
            color_format = COPY_FORMAT_8;
            break;
        case 2:
            color_format = COPY_FORMAT_16;
            break;
        default:
            color_format = COPY_FORMAT_32;
        }
    }
    PushWord *put = push_begin(device);
    put = command_write_two(
        put, PUSH_COMMAND(SURFACES_SUBCHANNEL | NV062_SET_OFFSET_SOURCE, 2),
        source->Data, dest->Data);
    device->put = command_write_two(
        put, PUSH_COMMAND(SURFACES_SUBCHANNEL | NV062_SET_COLOR_FORMAT, 2),
        color_format, dest_pitch << 16 | (source_pitch & 0xffff));
    D3DRECT whole_rects[1];
    POINT corners[1];
    do {
        unsigned int n = count > 1 ? 1 : count;
        count -= n;
        const D3DRECT *pass_rects;
        if (rects) {
            pass_rects = rects;
            rects += 1;
        } else {
            pass_rects = whole_rects;
            for (unsigned int i = 0; i < n; i++) {
                whole_rects[i].y1 = 0;
                whole_rects[i].y2 = surface_height(source);
                whole_rects[i].x1 = 0;
                whole_rects[i].x2 = surface_width(source);
            }
        }
        const POINT *pass_points;
        if (points) {
            pass_points = points;
            points += 1;
        } else {
            pass_points = corners;
            for (unsigned int i = 0; i < n; i++) {
                corners[i].x = pass_rects[i].x1;
                corners[i].y = pass_rects[i].y1;
            }
        }
        // @bug memory: swizzled and compressed sources overwrite the const
        // input rectangles with a rectangle covering the full block. the only
        // caller, D3DDevice_PersistDisplay, passes no rectangles
        if (as_block) {
            for (unsigned int i = 0; i < n; i++) {
                ((D3DRECT *)pass_rects)[i].x1 = 0;
                ((D3DRECT *)pass_rects)[i].y1 = 0;
                ((D3DRECT *)pass_rects)[i].x2 = width;
                ((D3DRECT *)pass_rects)[i].y2 = rows;
            }
        }
        rects_copy(pass_rects, pass_points, n);
    } while (count);
    surface_stamp(device, source);
    surface_stamp(device, dest);
}
