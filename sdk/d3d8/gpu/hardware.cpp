// GPU initialization and PGRAPH and PFIFO channel switching

#include <xboxkrnl.h>
#include "d3d8/gpu/gpu.h"
#include "d3d8/gpu/registers.h"
#include "d3d8/section.h"

#define PFIFO_DELAY_0 0x2040
#define PFIFO_TIMESLICE 0x204c
#define PFIFO_RUNOUT_PUT 0x2410
#define PFIFO_RUNOUT_GET 0x2420
#define PFIFO_MODE 0x2504 // the channels that read by DMA, a bit each
#define PFIFO_SIZE 0x250c
#define PFIFO_CACHE0_HASH 0x3058
// current channel, with PFIFO_CACHE1_PUSH1_DMA set for DMA reads
#define PFIFO_CACHE1_PUSH1 0x3204
#define PFIFO_CACHE1_PUSH1_DMA 0x100
#define PFIFO_CACHE1_DMA_FETCH 0x3224
#define PFIFO_CACHE1_DMA_INSTANCE 0x322c // the DMA object read through
#define PFIFO_CACHE1_DMA_CTL 0x3230
#define PFIFO_CACHE1_REF 0x3248
#define PFIFO_CACHE1_DMA_SUBROUTINE 0x324c
#define PFIFO_CACHE1_PULL1 0x3254
#define PFIFO_CACHE1_ACQUIRE_TIMEOUT 0x3260
#define PFIFO_CACHE1_ACQUIRE_TIMESTAMP 0x3264
#define PFIFO_CACHE1_ACQUIRE_VALUE 0x3268
#define PFIFO_CACHE1_SEMAPHORE 0x326c
#define PFIFO_CACHE1_ENGINE 0x3280
#define CHANNEL_MASK 0x1f // a channel's number in a register
// PFIFO_CACHE1_DMA_FETCH's fields: the trigger in 8-byte units less 1, the
// size in 32-byte units less 1, and the requests
#define FETCH_TRIGGER_SHIFT 3
#define FETCH_SIZE_SHIFT 13
#define FETCH_REQUESTS_SHIFT 16

#define PGRAPH_DEBUG_0 0x400080
#define PGRAPH_DEBUG_1 0x400084
#define PGRAPH_DEBUG_2 0x400880
#define PGRAPH_DEBUG_3 0x40008c
#define PGRAPH_DEBUG_4 0x400090
#define PGRAPH_DEBUG_7 0x400b84
#define PGRAPH_DEBUG_8 0x400098
#define PGRAPH_DEBUG_9 0x40009c
#define PGRAPH_DEBUG_10 0x400b88
#define PGRAPH_CTX_CONTROL 0x400144
#define PGRAPH_CTX_CONTROL_TIME 0x100
#define PGRAPH_CTX_CONTROL_CHID 0x10000 // PGRAPH holds a channel's context
#define PGRAPH_CTX_CONTROL_DEVICE 0x10000000
#define PGRAPH_CTX_USER 0x400148
#define PGRAPH_CTX_USER_CHID_SHIFT 24
#define PGRAPH_CTX_SWITCH2 0x400150
#define PGRAPH_CTX_SWITCH3 0x400154
#define PGRAPH_CTX_SWITCH4 0x400158
#define PGRAPH_FFINTFC_ST2 0x400764
#define PGRAPH_CHANNEL_CTX_TABLE 0x400780 // the instance of its table
// the context at the instance in PGRAPH_CHANNEL_CTX_POINTER is loaded or saved
// as PGRAPH_CHANNEL_CTX_TRIGGER is written
#define PGRAPH_CHANNEL_CTX_POINTER 0x400784
#define PGRAPH_CHANNEL_CTX_TRIGGER 0x400788
#define PGRAPH_CHANNEL_CTX_TRIGGER_READ_IN 1
#define PGRAPH_CHANNEL_CTX_TRIGGER_WRITE_OUT 2
#define PGRAPH_FBCFG0 0x4009a4
#define PGRAPH_FBCFG1 0x4009a8

// memory, display and core clocks
#define PRAMDAC_MPLL_COEFF 0x680504
#define PRAMDAC_VPLL_COEFF 0x680508
#define PRAMDAC_NVPLL_COEFF 0x680500

// read the PLL register at pll into clock and return the frequency in hertz
// @hack link: plain inline leaves a call to gpu_pll_read in gpu_pmc_init
static __forceinline unsigned int gpu_pll_read(Gpu *gpu, unsigned char *pll,
                                               GpuPll *clock)
{
    unsigned int divider = register_read(pll, 0) & 0xff;
    unsigned int multiplier = register_read_byte(pll, 1);
    unsigned int shift = (register_read(pll, 0) >> 16) & 7;
    clock->divider = divider;
    clock->multiplier = multiplier;
    clock->unk_8 = 1;
    clock->shift = shift;
    if (divider) {
        return gpu->crystal * multiplier / (1 << shift) / divider;
    }
    return 0;
}

void gpu_pmc_init(Gpu *gpu)
{
    unsigned char *registers = gpu->registers;
    gpu->saved_pmc_enable = register_read(registers, PMC_ENABLE);
    // @hack redundant: PMC_ENABLE written the 0 it held
    if (!gpu->saved_pmc_enable) {
        register_write(registers, PMC_ENABLE, gpu->saved_pmc_enable);
    }
    gpu->saved_pmc_interrupt_enable = register_read(registers, PMC_INTR_EN_0);
    register_write(registers, PMC_ENABLE, 0xffffffff);
    gpu->pll_frequencies[0] =
        gpu_pll_read(gpu, registers + PRAMDAC_MPLL_COEFF, &gpu->plls[0]);
    gpu->pll_frequencies[1] =
        gpu_pll_read(gpu, registers + PRAMDAC_VPLL_COEFF, &gpu->plls[1]);
    gpu->pll_frequencies[2] =
        gpu_pll_read(gpu, registers + PRAMDAC_NVPLL_COEFF, &gpu->plls[2]);
}

#define PBUS_FBIO_RAM 0x1218
#define PBUS_FBIO_RAM_TYPE_SDR 0x100
#define PFB_NVM 0x100214
// PFIFO register locations for RAMHT, RAMFC and the area at unk_12c in instance
// memory
#define PFIFO_RAMHT 0x2210
#define PFIFO_RAMHT_SEARCH_128 0x3000000
#define PFIFO_RAMFC 0x2214
// the instance memory claimed, in bytes. it holds RAMHT, RAMFC, UNK_12C_SIZE
// bytes at unk_12c, and then the instances next_instance gives out
#define INSTANCE_MEMORY_SIZE 0x5000
#define RAMHT_SIZE 0x1000
#define RAMFC_SIZE (GPU_CHANNELS * GPU_CHANNEL_STATE_SIZE)
#define UNK_12C_SIZE 0x20
#define CHANNEL_TABLE_INSTANCES 8

void gpu_instance_memory_init(Gpu *gpu)
{
    unsigned char *registers = gpu->registers;
    gpu->saved_pfb_cfg0 = register_read(registers, PFB_CFG0);
    gpu->saved_pfb_cfg1 = register_read(registers, PFB_CFG1);
    gpu->memory_type = ((register_read(registers, PBUS_FBIO_RAM) &
                         PBUS_FBIO_RAM_TYPE_SDR) != PBUS_FBIO_RAM_TYPE_SDR) +
                       2;
    unsigned long padding;
    gpu->instance_memory =
        (unsigned int)MmClaimGpuInstanceMemory(INSTANCE_MEMORY_SIZE, &padding) -
        INSTANCE_MEMORY_SIZE;
    unsigned int address = PRAMIN + padding;
    gpu->ramht = address;
    register_write(registers, PFIFO_RAMHT,
                   ((padding >> 8) & 0x1f0) | PFIFO_RAMHT_SEARCH_128);
    address += RAMHT_SIZE;
    gpu->ramfc = address;
    address += RAMFC_SIZE;
    gpu->unk_12c = address;
    register_write(registers, PFIFO_RAMFC,
                   (((address & 0x1fc00) | 0x200) << 7) |
                       ((gpu->ramfc >> 8) & 0x1fc));
    gpu->next_instance = (address - PRAMIN + UNK_12C_SIZE) / INSTANCE_SIZE;
    register_write(registers, PFB_NVM, register_read(registers, PFB_NVM) & ~1);
    for (unsigned int i = PRAMIN; i < PRAMIN + INSTANCE_MEMORY_SIZE; i += 4) {
        register_write(registers, padding + i, 0);
    }
    gpu->channel_table = gpu_instances_take(gpu, CHANNEL_TABLE_INSTANCES);
}

// the CRTC's registers, by VGA_CRTC_INDEX
#define CRTC_FIFO_CONTROL 0x1b
#define CRTC_LOCK 0x1f // reads 0 while the CRTC is locked
#define CRTC_UNLOCK_VALUE 0x57
#define CRTC_LOCK_VALUE 0x99
#define CRTC_FIFO_LOW_WATER_MARK 0x20
#define CRTC_TVOUT_LATENCY 0x52
#define PCRTC_CONFIG 0x600804
// a new PCRTC_START shows from the next line
#define PCRTC_CONFIG_START_ADDRESS_HSYNC 2
#define PVIDEO_DEBUG_2 0x8088
#define PVIDEO_DEBUG_3 0x808c

void gpu_crtc_init(Gpu *gpu)
{
    unsigned char *registers = gpu->registers;
    register_write_byte(registers, VGA_CRTC_INDEX, CRTC_LOCK);
    unsigned char lock = register_read_byte(registers, VGA_CRTC_DATA);
    register_write_byte(registers, VGA_CRTC_INDEX, CRTC_LOCK);
    register_write_byte(registers, VGA_CRTC_DATA, CRTC_UNLOCK_VALUE);
    register_write_byte(registers, VGA_CRTC_INDEX, CRTC_TVOUT_LATENCY);
    unsigned char value = register_read_byte(registers, VGA_CRTC_DATA);
    value += 4;
    register_write_byte(registers, VGA_CRTC_INDEX, CRTC_TVOUT_LATENCY);
    register_write_byte(registers, VGA_CRTC_DATA, value);
    register_write(registers, PVIDEO_DEBUG_2,
                   (register_read(registers, PVIDEO_DEBUG_2) & 0xfffff43f) |
                       0x400);
    register_write(registers, PVIDEO_DEBUG_2,
                   (register_read(registers, PVIDEO_DEBUG_2) & 0xf43fffff) |
                       0x4000000);
    register_write(registers, PVIDEO_DEBUG_3,
                   (register_read(registers, PVIDEO_DEBUG_3) & 0xfffff40f) |
                       0x400);
    register_write(registers, PVIDEO_DEBUG_3,
                   (register_read(registers, PVIDEO_DEBUG_3) & 0xf40fffff) |
                       0x4000000);
    register_write_byte(registers, VGA_CRTC_INDEX, CRTC_FIFO_LOW_WATER_MARK);
    register_write_byte(registers, VGA_CRTC_DATA, 0x29);
    register_write_byte(registers, VGA_CRTC_INDEX, CRTC_FIFO_CONTROL);
    register_write_byte(registers, VGA_CRTC_DATA, 5);
    register_write(registers, PCRTC_CONFIG,
                   (register_read(registers, PCRTC_CONFIG) & ~5) |
                       PCRTC_CONFIG_START_ADDRESS_HSYNC);
    if (!lock) {
        register_write_byte(registers, VGA_CRTC_INDEX, CRTC_LOCK);
        register_write_byte(registers, VGA_CRTC_DATA, CRTC_LOCK_VALUE);
    }
}

// the video overlays, whose registers each hold a word an overlay
#define OVERLAYS 2
#define PVIDEO_LUMINANCE 0x8910
#define PVIDEO_CHROMINANCE 0x8918
#define PVIDEO_SIZE_IN 0x8928
#define PVIDEO_POINT_IN 0x8930
#define PVIDEO_DS_DX 0x8938
#define PVIDEO_DT_DY 0x8940
#define PVIDEO_DIN_DOUT_UNITY 0x100000 // a scale of 1

void gpu_overlays_reset(Gpu *gpu)
{
    unsigned char *registers = gpu->registers;
    for (unsigned int i = 0; i < OVERLAYS; i++) {
        register_write(registers, PVIDEO_LUMINANCE + i * 4, 0x1000);
        register_write(registers, PVIDEO_CHROMINANCE + i * 4, 0x1000);
        register_write(registers, PVIDEO_DS_DX + i * 4, PVIDEO_DIN_DOUT_UNITY);
        register_write(registers, PVIDEO_DT_DY + i * 4, PVIDEO_DIN_DOUT_UNITY);
        register_write(registers, PVIDEO_POINT_IN + i * 4, 0);
        register_write(registers, PVIDEO_SIZE_IN + i * 4, 0xffffffff);
    }
}

void gpu_context_table_init(Gpu *gpu)
{
    unsigned char *registers = gpu->registers;
    unsigned int table = gpu->channel_table;
    register_write(registers, PGRAPH_CHANNEL_CTX_TABLE, table & 0xffff);
    for (unsigned int i = 0; i < GPU_CHANNELS; i++) {
        instance_write(registers, table, i, 0);
    }
}

void gpu_fifo_reset(Gpu *gpu)
{
    unsigned char *registers = gpu->registers;
    gpu->fifo_delay = 0xff;
    gpu->unk_124 = 0x800000;
    gpu->fifo_interrupt_enable = 0x1111111;
    register_write(registers, PFIFO_CACHE1_PUT, 0);
    register_write(registers, PFIFO_CACHE1_GET, 0);
    register_write(registers, PFIFO_CACHE1_DMA_PUT, 0);
    register_write(registers, PFIFO_CACHE1_DMA_GET, 0);
    register_write(registers, PFIFO_CACHE0_HASH, 0);
    register_write(registers, PFIFO_CACHE1_HASH, 0);
    register_write(registers, PFIFO_MODE, gpu->dma_channels);
    register_write(registers, PFIFO_DMA, 0);
    register_write(registers, PFIFO_SIZE, 0);
    register_write(registers, PFIFO_CACHE1_DMA_STATE, 0);
    register_write(registers, PFIFO_RUNOUT_PUT, 0);
    register_write(registers, PFIFO_RUNOUT_GET, 0);
}

#define PMC_ENABLE_PGRAPH 0x1000

void gpu_graphics_init(Gpu *gpu)
{
    unsigned char *registers = gpu->registers;
    register_write(registers, PMC_ENABLE,
                   register_read(registers, PMC_ENABLE) & ~PMC_ENABLE_PGRAPH);
    register_write(registers, PMC_ENABLE,
                   register_read(registers, PMC_ENABLE) | PMC_ENABLE_PGRAPH);
    gpu->pgraph_debug[0] = 0;
    gpu->pgraph_debug[1] = 0x118700;
    gpu->pgraph_debug[2] = 0x28c3ff;
    gpu->pgraph_debug[3] = 0xf3de0479;
    gpu->pgraph_debug[4] = 0;
    gpu->pgraph_debug[5] = 4;
    gpu->pgraph_debug[6] = 0x45ead10e;
    gpu->pgraph_debug[7] = 0;
    gpu->pgraph_debug[8] = 0x78;
    gpu->pgraph_debug[9] = 0x40;
    gpu->pgraph_debug[10] = 0;
    register_write(registers, PGRAPH_DEBUG_0, gpu->pgraph_debug[0]);
    register_write(registers, PGRAPH_DEBUG_1, gpu->pgraph_debug[1]);
    register_write(registers, PGRAPH_DEBUG_2, gpu->pgraph_debug[2]);
    register_write(registers, PGRAPH_DEBUG_3, gpu->pgraph_debug[3]);
    register_write(registers, PGRAPH_DEBUG_4, gpu->pgraph_debug[4]);
    register_write(registers, PGRAPH_DEBUG_5, gpu->pgraph_debug[5]);
    register_write(registers, PGRAPH_DEBUG_6, gpu->pgraph_debug[6]);
    register_write(registers, PGRAPH_DEBUG_7, gpu->pgraph_debug[7]);
    register_write(registers, PGRAPH_DEBUG_8, gpu->pgraph_debug[8]);
    register_write(registers, PGRAPH_DEBUG_9, gpu->pgraph_debug[9]);
    register_write(registers, PGRAPH_DEBUG_10, gpu->pgraph_debug[10]);
    register_write(registers, PGRAPH_CHANNEL_CTX_TABLE,
                   gpu->channel_table & 0xffff);
    gpu->ServiceGraphics();
    unsigned int value;
    for (int i = 0; i < TILES; i++) {
        value = register_read(registers, PFB_TLIMIT + i * TILE_STRIDE);
        register_write(registers, PGRAPH_TLIMIT + i * TILE_STRIDE, value);
        rdi_write(registers, RDI_TILES, RDI_TLIMIT + i * 4, value);
        value = register_read(registers, PFB_TPITCH + i * TILE_STRIDE);
        register_write(registers, PGRAPH_TPITCH + i * TILE_STRIDE, value);
        rdi_write(registers, RDI_TILES, RDI_TPITCH + i * 4, value);
        value = register_read(registers, PFB_TILE + i * TILE_STRIDE);
        register_write(registers, PGRAPH_TILE + i * TILE_STRIDE, value);
        rdi_write(registers, RDI_TILES, RDI_TILE + i * 4, value);
    }
    for (int i = 0; i < TILES; i++) {
        value = register_read(registers, PFB_ZCOMP + i * 4);
        register_write(registers, PGRAPH_ZCOMP + i * 4, value);
        rdi_write(registers, RDI_TILES, RDI_ZCOMP + i * 4, value);
    }
    value = register_read(registers, PFB_ZCOMP_OFFSET);
    register_write(registers, PGRAPH_ZCOMP_OFFSET, value);
    rdi_write(registers, RDI_TILES, RDI_ZCOMP_OFFSET, value);
    value = register_read(registers, PFB_CFG0);
    register_write(registers, PGRAPH_FBCFG0, value);
    rdi_write(registers, RDI_TILES, RDI_CFG0, value);
    value = register_read(registers, PFB_CFG1);
    register_write(registers, PGRAPH_FBCFG1, value);
    rdi_write(registers, RDI_TILES, RDI_CFG1, value);
    register_write(registers, PGRAPH_CTX_SWITCH1, 0);
    register_write(registers, PGRAPH_CTX_SWITCH2, 0);
    register_write(registers, PGRAPH_CTX_SWITCH3, 0);
    register_write(registers, PGRAPH_CTX_SWITCH4, 0);
    register_write(registers, PGRAPH_CTX_CONTROL, PGRAPH_CTX_CONTROL_DEVICE);
    register_write(registers, PGRAPH_FFINTFC_ST2, 0x8000000);
    gpu->SetGraphicsChannel(gpu->graphics_channel);
}

void Gpu::ServiceGraphics()
{
    unsigned char *registers = this->registers;
    while (register_read(registers, PGRAPH_STATUS)) {
        unsigned int pending = register_read(registers, PMC_INTR_0);
        if (pending & PMC_INTR_0_PGRAPH) {
            GraphicsInterrupt();
        }
        // @bug logic: while PTIMER paces frames, gpu_dpc only acknowledges
        // display blanks. counting them here as well as timer ticks advances
        // vblank_count too fast and shows flips early
        if (pending & PMC_INTR_0_PCRTC) {
            gpu_vblank(this);
        }
    }
}

void Gpu::SetGraphicsChannel(unsigned int channel)
{
    unsigned char *registers = this->registers;
    if (register_read(registers, PGRAPH_INTR)) {
        GraphicsInterrupt();
    }
    unsigned int fifo = register_read(registers, PGRAPH_FIFO);
    register_write(registers, PGRAPH_FIFO, 0);
    ServiceGraphics();
    if (graphics_channel != channel) {
        SaveGraphicsChannel(graphics_channel);
    }
    graphics_channel = channel;
    if (channel == GPU_NO_CHANNEL) {
        register_write(registers, PGRAPH_CTX_CONTROL,
                       PGRAPH_CTX_CONTROL_DEVICE | PGRAPH_CTX_CONTROL_TIME);
        register_write(registers, PGRAPH_FFINTFC_ST2, 0x8000000);
        register_write(registers, PGRAPH_FIFO, fifo | 1);
        return;
    }
    if (graphics_reset[channel]) {
        // @hack spelling: these reads go through a cast, not register_read
        register_write(registers, PGRAPH_DEBUG_0, 0x70000);
        *(volatile unsigned int *)(registers + PGRAPH_DEBUG_0);
        register_write(registers, PGRAPH_DEBUG_0, 0);
        *(volatile unsigned int *)(registers + PGRAPH_DEBUG_0);
        register_write(registers, PGRAPH_RDI_INDEX,
                       0x3d << PGRAPH_RDI_INDEX_SELECT_SHIFT);
        for (int i = 0; i < 15; i++) {
            register_write(registers, PGRAPH_RDI_DATA, 0);
        }
    }
    register_write(registers, PGRAPH_DEBUG_1,
                   register_read(registers, PGRAPH_DEBUG_1) | 0x1000000);
    unsigned int user = (channel & CHANNEL_MASK) << PGRAPH_CTX_USER_CHID_SHIFT;
    register_write(registers, PGRAPH_CTX_USER, user);
    register_write(registers, PGRAPH_CHANNEL_CTX_POINTER,
                   channel_instances[channel] & 0xffff);
    register_write(registers, PGRAPH_CHANNEL_CTX_TRIGGER,
                   PGRAPH_CHANNEL_CTX_TRIGGER_READ_IN);
    ServiceGraphics();
    register_write(registers, PGRAPH_CTX_USER,
                   (register_read(registers, PGRAPH_CTX_USER) &
                    ~(CHANNEL_MASK << PGRAPH_CTX_USER_CHID_SHIFT)) |
                       user);
    register_write(registers, PGRAPH_CTX_CONTROL,
                   PGRAPH_CTX_CONTROL_DEVICE | PGRAPH_CTX_CONTROL_CHID |
                       PGRAPH_CTX_CONTROL_TIME);
    register_write(registers, PGRAPH_FFINTFC_ST2,
                   register_read(registers, PGRAPH_FFINTFC_ST2) & 0xcfffffff);
}

void Gpu::SaveGraphicsChannel(unsigned int channel)
{
    unsigned char *registers = this->registers;
    if (channel == GPU_NO_CHANNEL) {
        return;
    }
    register_write(registers, PGRAPH_CHANNEL_CTX_POINTER,
                   channel_instances[channel] & 0xffff);
    register_write(registers, PGRAPH_CHANNEL_CTX_TRIGGER,
                   PGRAPH_CHANNEL_CTX_TRIGGER_WRITE_OUT);
    ServiceGraphics();
    register_write(registers, PGRAPH_CTX_CONTROL, PGRAPH_CTX_CONTROL_DEVICE);
}

void gpu_fifo_start(Gpu *gpu)
{
    unsigned char *registers = gpu->registers;
    // 15 requests, a 128-byte trigger and a 32-byte size
    register_write(registers, PFIFO_CACHE1_DMA_FETCH,
                   (15 << FETCH_REQUESTS_SHIFT) | (15 << FETCH_TRIGGER_SHIFT));
    register_write(registers, PFIFO_DMA_TIMESLICE, 0x101ffff);
    register_write(registers, PFIFO_DELAY_0, gpu->fifo_delay & 0x3ff);
    register_write(registers, PFIFO_CACHES, 0);
    register_write(registers, PFIFO_CACHE0_PUSH0, 0);
    register_write(registers, PFIFO_CACHE0_PULL0, 0);
    register_write(registers, PFIFO_CACHE1_PUSH0, 0);
    register_write(registers, PFIFO_CACHE1_PULL0, 0);
    register_write(registers, PFIFO_CACHE1_DMA_PUSH, 0);
    gpu_fifo_channel_switch(gpu, GPU_IDLE_CHANNEL);
    register_write(registers, PFIFO_CACHE1_PUT, 0);
    register_write(registers, PFIFO_CACHE1_GET, 0);
    register_write(registers, PFIFO_CACHE1_PULL0, 1);
    register_write(registers, PFIFO_CACHE1_PUSH0, 1);
    register_write(registers, PFIFO_CACHES, 1);
    register_write(registers, PFIFO_CACHES, 0);
}

void __stdcall gpu_fifo_channel_switch(Gpu *gpu, unsigned int channel)
{
    unsigned char *registers = gpu->registers;
    unsigned int caches = register_read(registers, PFIFO_CACHES);
    unsigned int push = register_read(registers, PFIFO_CACHE1_PUSH0);
    unsigned int pull = register_read(registers, PFIFO_CACHE1_PULL0);
    unsigned int states = gpu->ramfc;
    register_write(registers, PFIFO_CACHES, 0);
    register_write(registers, PFIFO_CACHE1_PUSH0, 0);
    register_write(registers, PFIFO_CACHE1_PULL0, 0);
    unsigned int old =
        register_read(registers, PFIFO_CACHE1_PUSH1) & CHANNEL_MASK;
    unsigned int state = states + old * GPU_CHANNEL_STATE_SIZE;
    register_write(registers, state + RAMFC_DMA_PUT,
                   register_read(registers, PFIFO_CACHE1_DMA_PUT));
    register_write(registers, state + RAMFC_DMA_GET,
                   register_read(registers, PFIFO_CACHE1_DMA_GET));
    register_write(registers, state + RAMFC_REF,
                   register_read(registers, PFIFO_CACHE1_REF));
    register_write(registers, state + RAMFC_DMA_INSTANCE,
                   register_read(registers, PFIFO_CACHE1_DMA_INSTANCE));
    register_write(registers, state + RAMFC_DMA_STATE,
                   register_read(registers, PFIFO_CACHE1_DMA_STATE));
    register_write(registers, state + RAMFC_DMA_FETCH,
                   register_read(registers, PFIFO_CACHE1_DMA_FETCH));
    register_write(registers, state + RAMFC_ENGINE,
                   register_read(registers, PFIFO_CACHE1_ENGINE));
    register_write(registers, state + RAMFC_PULL1,
                   register_read(registers, PFIFO_CACHE1_PULL1));
    register_write(registers, state + RAMFC_ACQUIRE_VALUE,
                   register_read(registers, PFIFO_CACHE1_ACQUIRE_VALUE));
    register_write(registers, state + RAMFC_ACQUIRE_TIMESTAMP,
                   register_read(registers, PFIFO_CACHE1_ACQUIRE_TIMESTAMP));
    register_write(registers, state + RAMFC_ACQUIRE_TIMEOUT,
                   register_read(registers, PFIFO_CACHE1_ACQUIRE_TIMEOUT));
    register_write(registers, state + RAMFC_SEMAPHORE,
                   register_read(registers, PFIFO_CACHE1_SEMAPHORE));
    register_write(registers, state + RAMFC_DMA_SUBROUTINE,
                   register_read(registers, PFIFO_CACHE1_DMA_SUBROUTINE));
    if (register_read(registers, PFIFO_CACHE1_PUSH1) & PFIFO_CACHE1_PUSH1_DMA) {
        unsigned int pending =
            register_read(registers, PFIFO_DMA) & ~(1 << old);
        if (register_read(registers, PFIFO_CACHE1_DMA_PUT) !=
            register_read(registers, PFIFO_CACHE1_DMA_GET)) {
            pending |= 1 << old;
        }
        register_write(registers, PFIFO_DMA, pending);
    }
    register_write(registers, PFIFO_CACHE1_PUSH1, channel & CHANNEL_MASK);
    // @hack spelling: repeats this test before PFIFO_CACHE1_DMA_PUSH instead of
    // saving its result in a local
    if ((gpu->dma_channels & (1 << channel)) && channel != GPU_IDLE_CHANNEL) {
        register_write(registers, PFIFO_CACHE1_PUSH1,
                       register_read(registers, PFIFO_CACHE1_PUSH1) |
                           PFIFO_CACHE1_PUSH1_DMA);
    }
    state = states + channel * GPU_CHANNEL_STATE_SIZE;
    register_write(registers, PFIFO_CACHE1_DMA_PUT,
                   register_read(registers, state + RAMFC_DMA_PUT));
    register_write(registers, PFIFO_CACHE1_DMA_GET,
                   register_read(registers, state + RAMFC_DMA_GET));
    register_write(registers, PFIFO_CACHE1_REF,
                   register_read(registers, state + RAMFC_REF));
    register_write(registers, PFIFO_CACHE1_DMA_INSTANCE,
                   register_read(registers, state + RAMFC_DMA_INSTANCE));
    register_write(registers, PFIFO_CACHE1_DMA_STATE,
                   register_read(registers, state + RAMFC_DMA_STATE));
    register_write(registers, PFIFO_CACHE1_DMA_FETCH,
                   register_read(registers, state + RAMFC_DMA_FETCH));
    register_write(registers, PFIFO_CACHE1_ENGINE,
                   register_read(registers, state + RAMFC_ENGINE));
    register_write(registers, PFIFO_CACHE1_PULL1,
                   register_read(registers, state + RAMFC_PULL1));
    register_write(registers, PFIFO_CACHE1_ACQUIRE_VALUE,
                   register_read(registers, state + RAMFC_ACQUIRE_VALUE));
    register_write(registers, PFIFO_CACHE1_ACQUIRE_TIMESTAMP,
                   register_read(registers, state + RAMFC_ACQUIRE_TIMESTAMP));
    register_write(registers, PFIFO_CACHE1_ACQUIRE_TIMEOUT,
                   register_read(registers, state + RAMFC_ACQUIRE_TIMEOUT));
    register_write(registers, PFIFO_CACHE1_SEMAPHORE,
                   register_read(registers, state + RAMFC_SEMAPHORE));
    register_write(registers, PFIFO_CACHE1_DMA_SUBROUTINE,
                   register_read(registers, state + RAMFC_DMA_SUBROUTINE));
    if ((gpu->dma_channels & (1 << channel)) && channel != GPU_IDLE_CHANNEL) {
        register_write(registers, PFIFO_CACHE1_DMA_PUSH, PFIFO_DMA_PUSH_ENABLE);
    }
    register_write(registers, PFIFO_TIMESLICE, 0x1fffff);
    register_write(registers, PFIFO_CACHE1_PULL0, pull);
    register_write(registers, PFIFO_CACHE1_PUSH0, push);
    register_write(registers, PFIFO_CACHES, caches);
}

// the fetch's bounds, in bytes and in requests
#define FETCH_TRIGGER_MIN 8
#define FETCH_TRIGGER_MAX 0x100
#define FETCH_SIZE_MIN 0x20
#define FETCH_SIZE_MAX 0x100
#define FETCH_REQUESTS_MAX 0xf

void __stdcall gpu_fifo_channel_start(Gpu *gpu, unsigned int requests,
                                      unsigned int trigger, unsigned int size,
                                      GpuDmaObject *object)
{
    unsigned int channel = gpu->channel;
    unsigned char *registers = gpu->registers;
    // @hack spelling: a cast reads PFIFO_CACHES in place of register_read
    *(volatile unsigned int *)(registers + PFIFO_CACHES);
    register_write(registers, PFIFO_CACHES, 0);
    for (unsigned int i = 0;
         i < GPU_CONTEXT_INSTANCES * INSTANCE_SIZE / sizeof(unsigned int);
         i++) {
        instance_write(registers, gpu->channel_instance, i, 0);
    }
    instance_write(registers, gpu->channel_table, channel,
                   gpu->channel_instance);
    gpu->channel_instances[channel] = gpu->channel_instance;
    unsigned int state = gpu->ramfc + channel * GPU_CHANNEL_STATE_SIZE;
    for (unsigned int i = 0; i < GPU_CHANNEL_STATE_SIZE / sizeof(unsigned int);
         i++) {
        register_write(registers, state + i * 4, 0);
    }
    register_write(registers, state + RAMFC_DMA_INSTANCE, object->instance);
    if (trigger < FETCH_TRIGGER_MIN) {
        trigger = FETCH_TRIGGER_MIN;
    }
    if (trigger > FETCH_TRIGGER_MAX) {
        trigger = FETCH_TRIGGER_MAX;
    }
    trigger = (trigger >> 3) - 1;
    if (size < FETCH_SIZE_MIN) {
        size = FETCH_SIZE_MIN;
    }
    if (size > FETCH_SIZE_MAX) {
        size = FETCH_SIZE_MAX;
    }
    size = (size >> 5) - 1;
    if (requests > FETCH_REQUESTS_MAX) {
        requests = FETCH_REQUESTS_MAX;
    }
    unsigned int fetch = ((requests & 0x1f) << FETCH_REQUESTS_SHIFT) |
                         ((size & 7) << FETCH_SIZE_SHIFT) |
                         ((trigger & 0x1f) << FETCH_TRIGGER_SHIFT);
    register_write(registers, state + RAMFC_DMA_FETCH, fetch);
    gpu->dma_channels |= 1 << channel;
    register_write(registers, PFIFO_MODE, gpu->dma_channels);
    register_write(registers, PFIFO_CACHE1_PUSH0, 0);
    register_write(registers, PFIFO_CACHE1_PULL0, 0);
    register_write(registers, PFIFO_CACHE1_PUSH1, channel & CHANNEL_MASK);
    // @hack redundant: dma_channels tested twice for the bit set above
    if (gpu->dma_channels & (1 << channel)) {
        register_write(registers, PFIFO_CACHE1_PUSH1,
                       register_read(registers, PFIFO_CACHE1_PUSH1) |
                           PFIFO_CACHE1_PUSH1_DMA);
    }
    register_write(registers, PFIFO_CACHE1_DMA_PUT, 0);
    register_write(registers, PFIFO_CACHE1_DMA_GET, 0);
    register_write(registers, PFIFO_CACHE1_DMA_INSTANCE, object->instance);
    register_write(registers, PFIFO_CACHE1_DMA_CTL, 0);
    register_write(registers, PFIFO_CACHE1_DMA_STATE, 0);
    register_write(registers, PFIFO_CACHE1_ENGINE, 0);
    register_write(registers, PFIFO_CACHE1_DMA_FETCH, fetch);
    if (gpu->dma_channels & (1 << channel)) {
        register_write(registers, PFIFO_CACHE1_DMA_PUSH, PFIFO_DMA_PUSH_ENABLE);
    }
    register_write(registers, PFIFO_CACHE1_PULL0, 1);
    register_write(registers, PFIFO_CACHE1_PUSH0, 1);
    register_write(registers, PFIFO_CACHES, 1);
    gpu->channels_started |= 1 << channel;
}
