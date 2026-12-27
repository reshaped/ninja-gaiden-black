// NV097_SET_CONTROL0 combines two render states with the depth buffer format

#include <d3d8types.h>
#include "d3d8/device.h"
#include "d3d8/push_buffer.h"
#include "d3d8/render_target.h"
#include "d3d8/section.h"
#include "d3d8/state.h"

// the word's bits: those always set, and those for D3DRS_YUVENABLE, for
// depth from w and for a floating-point depth format
#define CONTROL0_ALWAYS 0x100001
#define CONTROL0_YUV 0x10000000
#define CONTROL0_DEPTH_FROM_W 0x10000
#define CONTROL0_FLOAT_DEPTH 0x1000

PushWord *__stdcall control0_write(PushWord *put, D3DDevice *device)
{
    unsigned int control = CONTROL0_ALWAYS;
    if (D3D__RenderState[D3DRS_YUVENABLE]) {
        control |= CONTROL0_YUV;
    }
    if (D3D__RenderState[D3DRS_ZENABLE] == D3DZB_USEW) {
        control |= CONTROL0_DEPTH_FROM_W;
    }
    D3DSurface *depth = device->depth_buffer;
    if (depth) {
        unsigned int format =
            (depth->Format & D3DFORMAT_FORMAT_MASK) >> D3DFORMAT_FORMAT_SHIFT;
        if (format == D3DFMT_F16 || format == D3DFMT_F24S8 ||
            format == D3DFMT_LIN_F16 || format == D3DFMT_LIN_F24S8) {
            control |= CONTROL0_FLOAT_DEPTH;
        }
    }
    return command_write(put, PUSH_COMMAND(NV097_SET_CONTROL0, 1), control);
}
