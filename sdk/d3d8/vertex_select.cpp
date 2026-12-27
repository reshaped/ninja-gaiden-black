// select the active vertex program

#include <d3d8.h>
#include "d3d8/device.h"
#include "d3d8/push_buffer.h"
#include "d3d8/render_target.h"
#include "d3d8/section.h"
#include "d3d8/state.h"
#include "d3d8/vertex_shader.h"

void D3DDevice_SelectVertexShader(VertexShaderHandle handle,
                                  unsigned int address)
{
    D3DDevice *device = D3D__pDevice;
    if (handle) {
        unsigned int old_flags = device->vertex_shader->flags;
        VertexShader *shader = (VertexShader *)(handle - 1);
        D3D__DirtyFlags |= DIRTY_STREAMS;
        device->vertex_shader = shader;
        device->vertex_shader_handle = handle;
        // the viewport's commands and the execution mode follow these flags
        if ((shader->flags ^ old_flags) &
            (VERTEX_SHADER_EXECUTION_MODE | VERTEX_SHADER_PRETRANSFORMED |
             VERTEX_SHADER_PROGRAM)) {
            D3D__DirtyFlags |= DIRTY_LIGHTING;
            PushWord *put = push_begin(device);
            put = viewport_write(put, device);
            device->put = command_write_two(
                put, PUSH_COMMAND(NV097_SET_TRANSFORM_EXECUTION_MODE, 2),
                EXECUTION_MODE_PROGRAM,
                shader->flags & VERTEX_SHADER_EXECUTION_MODE);
        }
    }
    PushWord *put = push_begin(device);
    device->put = command_write(
        put, PUSH_COMMAND(NV097_SET_TRANSFORM_PROGRAM_START, 1), address);
    device->vertex_shader_address = address;
}
