// line width scales with the render target. the GPU receives the rounded,
// clamped width while Direct3D keeps the requested value

#include <d3d8types.h>
#include "d3d8/device.h"
#include "d3d8/format.h"
#include "d3d8/math.h"
#include "d3d8/push_buffer.h"
#include "d3d8/section.h"
#include "d3d8/state.h"
#include "math/float.h"

void __stdcall D3DDevice_SetRenderState_LineWidth(unsigned int value)
{
    D3DDevice *device = D3D__pDevice;
    unsigned int width = float_truncate(
        bits_float(value) * device->line_scale * LINE_WIDTH_SCALE + 0.5F);
    if (width > LINE_WIDTH_MAX) {
        width = LINE_WIDTH_MAX;
    }
    PushWord *put = push_begin(device);
    device->put =
        command_write(put, PUSH_COMMAND(NV097_SET_LINE_WIDTH, 1), width);
    D3D__RenderState[D3DRS_LINEWIDTH] = value;
}

// DXT1 noise requires a 32-bit render target
void __stdcall D3DDevice_SetRenderState_Dxt1NoiseEnable(unsigned int value)
{
    D3DDevice *device = D3D__pDevice;
    unsigned int enable = 0;
    if ((format_info[(device->render_target->Format & D3DFORMAT_FORMAT_MASK) >>
                     D3DFORMAT_FORMAT_SHIFT] &
         FORMAT_PIXEL_BITS) == 32) {
        enable = value;
    }
    if (enable != (device->flags & DEVICE_DXT1_NOISE)) {
        device->flags ^= DEVICE_DXT1_NOISE;
        PushWord *put = push_begin(device);
        put = command_write(put, PUSH_COMMAND(NV097_WAIT_FOR_IDLE, 1), 0);
        put = command_write(put, PUSH_COMMAND(NV097_NO_OPERATION, 1),
                            (enable << SOFTWARE_ARGUMENT_SHIFT) |
                                SOFTWARE_METHOD_DXT1_NOISE);
        device->put = put;
    }
    D3D__RenderState[D3DRS_DXT1NOISEENABLE] = value;
}
