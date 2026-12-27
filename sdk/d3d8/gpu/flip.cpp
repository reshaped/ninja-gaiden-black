// present queued flips when their scheduled vertical blank arrives

#include "d3d8/gpu/gpu.h"
#include "d3d8/gpu/registers.h"
#include "d3d8/section.h"

#define PGRAPH_INCREMENT 0x40071c
// advancing the read index releases the previous display buffer and lets
// NV097_FLIP_STALL proceed
#define PGRAPH_INCREMENT_READ_3D 2

int gpu_flips_show(Gpu *gpu)
{
    unsigned char *registers = gpu->registers;
    int count = 0;
    unsigned int i;
    while (gpu->flips[i = gpu->flip_count & 1].pending) {
        // @hack type: vblank_count read through a volatile cast, rather than
        // the two members compared directly
        unsigned int vblank = gpu->flips[i].vblank;
        if (*(volatile unsigned int *)&gpu->vblank_count != vblank) {
            break;
        }
        gpu->flips[i].pending = 0;
        display_start = gpu->flips[i].address;
        gpu_display_start_set(gpu, gpu->flips[i].address);
        // @hack redundant: uses a second local, ramp, in place of i
        unsigned int ramp = gpu->flip_count & 1;
        if (gpu->ramp_pending[ramp] == 1) {
            gpu_gamma_ramp_load(gpu, &gpu->ramps[ramp]);
            gpu->ramp_pending[ramp] = 0;
        }
        register_write(registers, PGRAPH_INCREMENT,
                       register_read(registers, PGRAPH_INCREMENT) |
                           PGRAPH_INCREMENT_READ_3D);
        gpu->flip_count++;
        count++;
    }
    return count;
}
