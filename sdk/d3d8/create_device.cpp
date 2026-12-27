// Direct3D uses one global device. failed initialization clears both the device
// and the caller's pointer

#include <d3d8.h>
#include <d3d8types.h>
#include <string.h>
#include "d3d8/device.h"
#include "d3d8/push_buffer.h"
#include "d3d8/section.h"

// fallback buffer size and submission threshold in bytes
#define PUSH_BUFFER_SIZE_DEFAULT 0x80000
#define PUSH_BUFFER_KICK_OFF_SIZE_DEFAULT 0x8000

long __stdcall Direct3D_CreateDevice(unsigned int flags,
                                     D3DPRESENT_PARAMETERS *parameters,
                                     D3DDevice **device_out)
{
    if (!push_buffer_size) {
        push_buffer_size = PUSH_BUFFER_SIZE_DEFAULT;
    }
    if (!push_buffer_kick_off_size) {
        push_buffer_kick_off_size = PUSH_BUFFER_KICK_OFF_SIZE_DEFAULT;
    }
    D3D__pDevice = &d3d_device;
    d3d_device.references = 1;
    d3d_device.flags |= (flags & D3DCREATE_PUREDEVICE) ? DEVICE_PURE : 0;
    long result = device_hardware_init(&d3d_device, parameters);
    if (result < 0) {
        device_destroy(&d3d_device);
        if (device_out) {
            *device_out = 0;
        }
        D3D__pDevice = 0;
        memset(&d3d_device, 0, sizeof(d3d_device));
        return result;
    }
    if (device_out) {
        *device_out = &d3d_device;
    }
    return 0;
}
