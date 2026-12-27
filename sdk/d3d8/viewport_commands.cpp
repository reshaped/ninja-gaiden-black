// map clip coordinates to the render target and set the GPU depth range

#include <d3d8types.h>
#include "d3d8/device.h"
#include "d3d8/push_buffer.h"
#include "d3d8/render_target.h"
#include "d3d8/section.h"
#include "d3d8/state.h"
#include "d3d8/vertex_shader.h"

// the offsets and scales that take clip space to the render target. x and y
// from -1 to 1 go to the viewport's pixels. z of 0 goes to MinZ and 1 to MaxZ,
// each times scale_z. the y scale is negative, since clip space's y runs up and
// the target's rows run down
void viewport_offset_and_scale(float *offset, float *scale)
{
    D3DDevice *device = D3D__pDevice;
    float x = device->viewport.X * device->scale_x + device->offset_x;
    float y = device->viewport.Y * device->scale_y + device->offset_y;
    if (half_pixel_is_on(device)) {
        x -= 0.5F;
        y -= 0.5F;
    }
    float scale_x = device->viewport.Width * device->scale_x * 0.5F;
    float scale_y = device->viewport.Height * device->scale_y * -0.5F;
    float scale_z =
        (device->viewport.MaxZ - device->viewport.MinZ) * device->scale_z;
    // @hack spelling: offset_z and half_height get their own locals. offset[1]
    // could take y - scale_y directly, and the offset[2] store could hold the z
    // offset expression
    float offset_z = device->viewport.MinZ * device->scale_z;
    float half_height = -scale_y;
    offset[0] = x + scale_x;
    offset[1] = half_height + y;
    offset[2] = offset_z;
    offset[3] = 0.0F;
    scale[0] = scale_x;
    scale[1] = scale_y;
    scale[2] = scale_z;
    scale[3] = 0.0F;
}

#define NV097_SET_VIEWPORT_OFFSET 0xa20
#define NV097_SET_VIEWPORT_SCALE 0xaf0

// with depth from w, the nearest depth to clip to is the projection's
// w_near over its w_far, times scale_z
PushWord *viewport_write(PushWord *put, D3DDevice *device)
{
    float clip_min, clip_max;
    if (device->vertex_shader->flags &
        (VERTEX_SHADER_PRETRANSFORMED | VERTEX_SHADER_PROGRAM)) {
        float offset[4];
        float scale[4];
        viewport_offset_and_scale(offset, scale);
        if (!(device->flags & DEVICE_VIEWPORT_HELD)) {
            put = command_write_four_floats(
                put, PUSH_COMMAND(NV097_SET_VIEWPORT_OFFSET, 4), offset[0],
                offset[1], offset[2], offset[3]);
            put = command_write_four_floats(
                put, PUSH_COMMAND(NV097_SET_VIEWPORT_SCALE, 4), scale[0],
                scale[1], scale[2], scale[3]);
        }
        if (!(device->clips_held & PROGRAM_CLIP_HELD)) {
            // @hack spelling: both branches assign program_clip_max
            if (D3D__RenderState[D3DRS_ZENABLE] == D3DZB_USEW) {
                device->program_clip_min =
                    device->scale_w * device->w_near * device->scale_z;
                device->program_clip_max = device->scale_z;
            } else {
                device->program_clip_min = 0.0F;
                device->program_clip_max = device->scale_z;
            }
        }
        clip_max = device->program_clip_max;
        clip_min = device->program_clip_min;
    } else {
        float x = device->viewport.X * device->scale_x + device->offset_x;
        float y = device->viewport.Y * device->scale_y + device->offset_y;
        if (half_pixel_is_on(device)) {
            x -= 0.5F;
            y -= 0.5F;
        }
        put = command_write_four_floats(
            put, PUSH_COMMAND(NV097_SET_VIEWPORT_OFFSET, 4), x, y, 0.0F, 0.0F);
        if (!(device->clips_held & CLIP_HELD)) {
            if (D3D__RenderState[D3DRS_ZENABLE] == D3DZB_USEW) {
                device->clip_min =
                    device->scale_w * device->w_near * device->scale_z;
                device->clip_max = device->scale_z;
            } else {
                device->clip_min = device->viewport.MinZ * device->scale_z;
                device->clip_max = device->viewport.MaxZ * device->scale_z;
            }
        }
        clip_max = device->clip_max;
        clip_min = device->clip_min;
    }
    // @hack spelling: each branch reads max before min, and the floats are
    // stored through range, a pointer to float: the first before the command
    // store and the second after it. each branch could read min first, and put
    // could write the command and then both values
    float *range = (float *)(put + 1);
    range[0] = clip_min;
    put[0] = PUSH_COMMAND(NV097_SET_CLIP_MIN, 2);
    range[1] = clip_max;
    return put + 3;
}
