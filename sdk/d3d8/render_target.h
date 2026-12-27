// render target changes affect viewport scale, antialiasing and depth state
#ifndef D3D8_RENDER_TARGET_H
#define D3D8_RENDER_TARGET_H
#include <d3d8types.h>

#include "d3d8/device.h"
#include "d3d8/push_buffer.h"
#include "d3d8/vertex_shader.h"

// work out device's scales for its render target and multisampling, and send
// what depends on them. it ends by setting viewport, or for null the last one
// again
void __stdcall render_target_scale_set(D3DDevice *device,
                                       const D3DVIEWPORT8 *viewport);
// work out the device's projection_viewport from its projection and viewport
void viewport_matrix_update();

// write the commands for device's viewport and depth range at put, which must
// have room for 13 words. it returns where the next command goes
PushWord *viewport_write(PushWord *put, D3DDevice *device);

// @hack link: callers get this inline body rather than a call to
// D3DDevice_SetScreenSpaceOffset. screen_offset.cpp builds apart so that no
// caller inlines that function. the game has this body in
// device_default_states_set, at the start of texture_taps_draw and in
// screen_filter_target_end
inline void D3DDevice_SetScreenSpaceOffset_inline(float x, float y)
{
    D3DDevice *device = D3D__pDevice;
    device->offset_x = x + SCREEN_OFFSET_BIAS;
    device->offset_y = y + SCREEN_OFFSET_BIAS;
    passthrough_program_load(device);
    PushWord *put = push_begin(device);
    device->put = viewport_write(put, device);
}
// write NV097_SET_CONTROL0 at put, which must have room for 2 words, and return
// where the next command goes. D3DRS_YUVENABLE, D3DRS_ZENABLE and the depth
// buffer's format decide its word
PushWord *__stdcall control0_write(PushWord *put, D3DDevice *device);

// send the antialiasing's mask and switches, after a change of their render
// states or of DEVICE_TARGET_MULTISAMPLED
void antialiasing_control_send(D3DDevice *device);
// send D3DRS_ROPZCMPALWAYSREAD, D3DRS_ROPZREAD and D3DRS_DONOTCULLUNCOMPRESSED.
// the chip's interrupt writes them to PGRAPH's registers
void rop_z_registers_send();

#endif
