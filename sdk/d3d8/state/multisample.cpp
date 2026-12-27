// multisample modes, enable flags, sample mask and D3DRS_SAMPLEALPHA

#include "d3d8/device.h"
#include "d3d8/push_buffer.h"
#include "d3d8/render_target.h"
#include "d3d8/section.h"
#include "d3d8/state.h"
#include "d3d8/vertex_shader.h"

// D3DRS_MULTISAMPLEMODE is the back buffer's mode, and
// D3DRS_MULTISAMPLERENDERTARGETMODE any other render target's
void __stdcall D3DDevice_SetRenderState_MultiSampleMode(unsigned int value)
{
    D3DDevice *device = D3D__pDevice;
    D3D__RenderState[D3DRS_MULTISAMPLEMODE] = value;
    if (device->render_target == device->buffers[0]) {
        render_target_scale_set(device, 0);
    }
}

void __stdcall
D3DDevice_SetRenderState_MultiSampleRenderTargetMode(unsigned int value)
{
    D3DDevice *device = D3D__pDevice;
    D3D__RenderState[D3DRS_MULTISAMPLERENDERTARGETMODE] = value;
    if (device->render_target != device->buffers[0]) {
        render_target_scale_set(device, 0);
    }
}

// all it sends depends on half_pixel_is_on, which reads the state
void __stdcall D3DDevice_SetRenderState_MultiSampleAntiAlias(unsigned int value)
{
    D3DDevice *device = D3D__pDevice;
    D3D__RenderState[D3DRS_MULTISAMPLEANTIALIAS] = value;
    passthrough_program_load(device);
    antialiasing_control_send(device);
    PushWord *put = push_begin(device);
    device->put = viewport_write(put, device);
}

void __stdcall D3DDevice_SetRenderState_MultiSampleMask(unsigned int value)
{
    D3DDevice *device = D3D__pDevice;
    D3D__RenderState[D3DRS_MULTISAMPLEMASK] = value;
    antialiasing_control_send(device);
}

void __stdcall D3DDevice_SetRenderState_SampleAlpha(unsigned int value)
{
    D3DDevice *device = D3D__pDevice;
    D3D__RenderState[D3DRS_SAMPLEALPHA] = value;
    antialiasing_control_send(device);
}
