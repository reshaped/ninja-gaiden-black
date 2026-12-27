// display gamma ramp updates

#include <d3d8.h>
#include <d3d8types.h>
#include <string.h>
#include "d3d8/device.h"
#include "d3d8/gpu/gpu.h"
#include "d3d8/section.h"

void __stdcall D3DDevice_SetGammaRamp(unsigned int flags,
                                      const D3DGAMMARAMP *ramp)
{
    // @hack spelling: reads the swap count and the ramp in use through device
    // before setting gpu, instead of reading them through gpu
    D3DDevice *device = D3D__pDevice;
    unsigned int next = device->gpu.channel_memory.swap_count & 1;
    unsigned int now = device->gpu.ramp;
    Gpu *gpu = &device->gpu;
    if (memcmp(&gpu->ramps[now], ramp, sizeof(D3DGAMMARAMP)) == 0) {
        return;
    }
    memcpy(&gpu->ramps[next], ramp, sizeof(D3DGAMMARAMP));
    gpu->ramp = next;
    if (flags & D3DSGR_IMMEDIATE) {
        gpu_gamma_ramp_load(gpu, &gpu->ramps[next]);
    } else {
        gpu->ramp_pending[next] = 1;
    }
}
