// back faces use a separate fill mode only with D3DRS_TWOSIDEDLIGHTING

#include "d3d8/device.h"
#include "d3d8/push_buffer.h"
#include "d3d8/section.h"
#include "d3d8/state.h"

#define NV097_SET_FRONT_POLYGON_MODE 0x38c

void __stdcall D3DDevice_SetRenderState_FillMode(unsigned int value)
{
    D3DDevice *device = D3D__pDevice;
    PushWord *put = push_begin(device);
    unsigned int back = D3D__RenderState[D3DRS_TWOSIDEDLIGHTING]
                            ? D3D__RenderState[D3DRS_BACKFILLMODE]
                            : value;
    device->put = command_write_two(
        put, PUSH_COMMAND(NV097_SET_FRONT_POLYGON_MODE, 2), value, back);
    D3D__RenderState[D3DRS_FILLMODE] = value;
}
