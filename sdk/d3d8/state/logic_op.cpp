// D3DLOGICOP_NONE only disables the unit. other values enable it and select the
// operation in one command

#include "d3d8/device.h"
#include "d3d8/push_buffer.h"
#include "d3d8/section.h"
#include "d3d8/state.h"

#define NV097_SET_LOGIC_OP_ENABLE 0x17bc

void __stdcall D3DDevice_SetRenderState_LogicOp(unsigned int value)
{
    D3DDevice *device = D3D__pDevice;
    PushWord *put = push_begin(device);
    if (value == D3DLOGICOP_NONE) {
        put = command_write(put, PUSH_COMMAND(NV097_SET_LOGIC_OP_ENABLE, 1), 0);
    } else {
        put = command_write_two(put, PUSH_COMMAND(NV097_SET_LOGIC_OP_ENABLE, 2),
                                1, value);
    }
    device->put = put;
    D3D__RenderState[D3DRS_LOGICOP] = value;
}
