// NV2A initialization helpers for gpu_create

#include "d3d8/gpu/gpu.h"
#include "d3d8/gpu/registers.h"
#include "d3d8/section.h"

// the chip's PCI configuration space, as its registers mirror it
#define PCI_ID 0x1800 // the vendor's id, and the device's in bits 16 to 31
#define PCI_COMMAND 0x1804
#define PCI_COMMAND_BUS_MASTER 4
#define PCI_REVISION 0x1808 // the revision in bits 0 to 7
// the cache line size, with the latency timer in bits 8 to 15
#define PCI_CACHE_LINE_SIZE 0x180c
#define PCI_ROM_ADDRESS 0x1830
#define PCI_AGP_COMMAND 0x184c
#define PCI_AGP_COMMAND_ENABLE 0x100
#define PCI_AGP_COMMAND_SIDEBAND 0x200

#define PFB_CSTATUS 0x10020c
#define PCRTC_INTR_EN_0 0x600140
#define PGRAPH_INTR_EN 0x400140
// the scale from the chip's clock to PTIMER's nanoseconds
#define PTIMER_NUMERATOR 0x9200
#define PTIMER_DENOMINATOR 0x9210

#define CRYSTAL_FREQUENCY 16666666 // hertz

void gpu_gamma_ramp_reset(Gpu *gpu, unsigned int index);
// @hack redundant: a helper rereads gpu->registers, instead of leaving the two
// writes in gpu_start_engines
static inline void gpu_vblank_interrupt_acknowledge_enable(Gpu *gpu)
{
    unsigned char *registers = gpu->registers;
    register_write(registers, PCRTC_INTR_0, PCRTC_INTR_0_VBLANK);
    register_write(registers, PCRTC_INTR_EN_0, PCRTC_INTR_0_VBLANK);
}

int gpu_map_registers(Gpu *gpu)
{
    gpu->registers = GPU_REGISTERS;
    register_write(GPU_REGISTERS, PCI_COMMAND,
                   register_read(GPU_REGISTERS, PCI_COMMAND) |
                       PCI_COMMAND_BUS_MASTER);
    register_write(GPU_REGISTERS, PCRTC_INTR_EN_0, 0);
    register_write(GPU_REGISTERS, PTIMER_INTR_EN_0, 0);
    return 1;
}

int gpu_read_identity(Gpu *gpu)
{
    unsigned char *registers = gpu->registers;
    gpu->device_id = (register_read(registers, PCI_ID) >> 16) & 0xfffc;
    gpu->revision = register_read(registers, PCI_REVISION) & 0xff;
    gpu->pfb_cstatus = register_read(registers, PFB_CSTATUS);
    gpu->crystal = CRYSTAL_FREQUENCY;
    return 1;
}

int gpu_start_units(Gpu *gpu)
{
    unsigned char *registers = gpu->registers;
    register_write(registers, PCI_ROM_ADDRESS, 0);
    register_write(registers, PCI_CACHE_LINE_SIZE, 0xf800);
    gpu_pmc_init(gpu);
    gpu->interrupt_enable = 1;
    register_write(registers, PTIMER_NUMERATOR, 0xde86);
    register_write(registers, PTIMER_DENOMINATOR, 0x1dcd);
    register_write(registers, PTIMER_ALARM_0, 0xffffffff);
    gpu_instance_memory_init(gpu);
    gpu_crtc_init(gpu);
    gpu_gamma_ramp_reset(gpu, 0);
    gpu_overlays_reset(gpu);
    gpu->graphics_channel = GPU_NO_CHANNEL;
    gpu_context_table_init(gpu);
    gpu_fifo_reset(gpu);
    return 1;
}

int gpu_start_engines(Gpu *gpu)
{
    unsigned char *registers = gpu->registers;
    // disable AGP temporarily, then restore the original kernel setting
    unsigned int agp = register_read(registers, PCI_AGP_COMMAND);
    register_write(registers, PCI_AGP_COMMAND,
                   agp & ~(PCI_AGP_COMMAND_ENABLE | PCI_AGP_COMMAND_SIDEBAND));
    register_write(registers, PCI_AGP_COMMAND, agp);
    register_write(registers, PMC_ENABLE, 0xffffffff);
    register_write(registers, PMC_INTR_EN_0, gpu->interrupt_enable);
    gpu_vblank_interrupt_acknowledge_enable(gpu);
    register_write(registers, PTIMER_TIME_0, 0);
    register_write(registers, PTIMER_TIME_1, 0);
    register_write(registers, PGRAPH_FIFO, 0);
    gpu_graphics_init(gpu);
    register_write(registers, PGRAPH_INTR, 0xffffffff);
    register_write(registers, PGRAPH_INTR_EN, 0xffffffff);
    gpu_fifo_start(gpu);
    register_write(registers, PFIFO_INTR_0, 0xffffffff);
    register_write(registers, PFIFO_INTR_EN_0, gpu->fifo_interrupt_enable);
    gpu->frame_period = 0;
    gpu->alarm = GPU_NO_ALARM;
    gpu->relative_alarm = GPU_NO_ALARM;
    return 1;
}

// initialize ramps[index] to the identity mapping
void gpu_gamma_ramp_reset(Gpu *gpu, unsigned int index)
{
    D3DGAMMARAMP *ramp = &gpu->ramps[index];
    for (unsigned int level = 0; level < sizeof(ramp->red); level++) {
        ramp->red[level] = (unsigned char)level;
        ramp->green[level] = (unsigned char)level;
        ramp->blue[level] = (unsigned char)level;
    }
}
