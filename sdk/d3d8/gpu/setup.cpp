// GPU shutdown, tile mapping, alarms, RAMDAC mode and push buffer channel

#include <windef.h>
#include <xboxkrnl.h>
#include "d3d8/gpu/gpu.h"
#include "d3d8/gpu/registers.h"
#include "d3d8/section.h"
#include "xboxkrnl/console.h"

// where each channel's ChannelControl lies in the register window
#define CHANNEL_CONTROLS 0x800000
#define CHANNEL_CONTROL_SIZE 0x10000 // bytes a channel

void __stdcall gpu_fifo_pause(Gpu *gpu, unsigned int *saved);

// serve interrupts from PFIFO, PGRAPH and the vertical blank until PFIFO has
// read every command
// @hack link: plain inline would make gpu_shut_down and gpu_fifo_pause call
// this out of line, so it uses __forceinline
// @hack redundant: takes a registers parameter instead of using gpu->registers
static __forceinline void gpu_fifo_wait_empty(Gpu *gpu,
                                              unsigned char *registers)
{
    while (!(register_read(registers, PFIFO_CACHE1_STATUS) & PFIFO_EMPTY) ||
           !(register_read(registers, PFIFO_RUNOUT_STATUS) & PFIFO_EMPTY) ||
           (register_read(registers, PFIFO_CACHE1_DMA_PUSH) &
            PFIFO_DMA_PUSH_BUSY)) {
        gpu_fifo_interrupt(gpu);
        if (register_read(registers, PGRAPH_INTR)) {
            gpu->GraphicsInterrupt();
        }
        // @bug logic: while PTIMER paces frames, gpu_dpc only acknowledges
        // display blanks. counting them here as well as timer ticks advances
        // vblank_count too fast and shows flips early
        if (register_read(registers, PMC_INTR_0) & PMC_INTR_0_PCRTC) {
            gpu_vblank(gpu);
        }
    }
}

#define PUSH_BUFFER_FETCH_REQUESTS 8
#define PUSH_BUFFER_FETCH_TRIGGER 0x80 // bytes
#define PUSH_BUFFER_FETCH_SIZE 0x80 // bytes

int __stdcall gpu_channel_create(Gpu *gpu, GpuDmaObject *object,
                                 ChannelControl **channel)
{
    gpu->channel = 0;
    gpu->dma_channels = 0;
    gpu->unk_110 = 0;
    gpu->unk_118 = 0;
    gpu->channel_instance = gpu_instances_take(gpu, GPU_CONTEXT_INSTANCES);
    gpu_fifo_channel_start(gpu, PUSH_BUFFER_FETCH_REQUESTS,
                           PUSH_BUFFER_FETCH_TRIGGER, PUSH_BUFFER_FETCH_SIZE,
                           object);
    *channel = (ChannelControl *)(gpu->registers + CHANNEL_CONTROLS +
                                  gpu->channel * CHANNEL_CONTROL_SIZE);
    return 1;
}

void gpu_shut_down(Gpu *gpu)
{
    unsigned char *registers = gpu->registers;
    if (gpu->alarm_enabled) {
        register_write(registers, PTIMER_INTR_EN_0, 0);
        gpu->alarm_enabled = 0;
    }
    if (!AvGetSavedDataAddress()) {
        AvSendTVEncoderOption(registers, AV_OPTION_BLANK_SCREEN, 1, 0);
    }
    for (int i = 0; i < TILES; i++) {
        gpu_tile_clear(gpu, i, 1);
    }
    register_write(registers, PFIFO_DMA_TIMESLICE, 0);
    gpu_fifo_wait_empty(gpu, registers);
    register_write(registers, PFIFO_CACHE1_DMA_PUSH, 0);
    while (register_read(registers, PFIFO_CACHE1_DMA_PUSH) &
           PFIFO_DMA_PUSH_BUSY)
        ;
    register_write(registers, PFIFO_CACHES, 0);
    register_write(registers, PFIFO_CACHE0_PUSH0, 0);
    register_write(registers, PFIFO_CACHE0_PULL0, 0);
    register_write(registers, PFIFO_CACHE1_PUSH0, 0);
    register_write(registers, PFIFO_CACHE1_PULL0, 0);
    // the switch puts the current channel's state in RAMFC, where the loop
    // below finds its put
    gpu_fifo_channel_switch(gpu, GPU_IDLE_CHANNEL);
    register_write(registers, PFIFO_CACHE1_PUT, 0);
    register_write(registers, PFIFO_CACHE1_GET, 0);
    unsigned int caches = register_read(registers, PFIFO_CACHES);
    unsigned int push = register_read(registers, PFIFO_CACHE1_PUSH0);
    unsigned int pull = register_read(registers, PFIFO_CACHE1_PULL0);
    register_write(registers, PFIFO_CACHES, 0);
    register_write(registers, PFIFO_CACHE1_PUSH0, 0);
    register_write(registers, PFIFO_CACHE1_PULL0, 0);
    // if a channel has started, every channel is left with nothing to read
    for (unsigned int channel = 0; channel < GPU_CHANNELS; channel++) {
        unsigned int state = channel * GPU_CHANNEL_STATE_SIZE;
        if (gpu->channels_started) {
            register_write(
                registers, gpu->ramfc + state + RAMFC_DMA_GET,
                register_read(registers, gpu->ramfc + state + RAMFC_DMA_PUT));
            register_write(registers, gpu->ramfc + state + RAMFC_DMA_STATE, 0);
        }
    }
    register_write(registers, PFIFO_CACHE1_PULL0, pull);
    register_write(registers, PFIFO_CACHE1_PUSH0, push);
    register_write(registers, PFIFO_CACHES, caches);
    register_write(registers, PFIFO_DMA, 0);
    register_write(registers, PFIFO_INTR_EN_0, 0);
    gpu->SetGraphicsChannel(GPU_NO_CHANNEL);
    register_write(registers, PFB_CFG0, gpu->saved_pfb_cfg0);
    register_write(registers, PFB_CFG1, gpu->saved_pfb_cfg1);
    register_write(registers, PMC_ENABLE, gpu->saved_pmc_enable);
    register_write(registers, PMC_INTR_EN_0, gpu->saved_pmc_interrupt_enable);
    HalRegisterShutdownNotification(&gpu->shutdown, FALSE);
    KeDisconnectInterrupt(&gpu->interrupt);
}

int __stdcall gpu_tile_set(Gpu *gpu, unsigned int index, unsigned int memory,
                           unsigned int size, unsigned int pitch,
                           unsigned int flags, unsigned int tag,
                           unsigned int z_offset)
{
    unsigned char *registers = gpu->registers;
    unsigned int saved;
    gpu_fifo_pause(gpu, &saved);
    // repeat the tile writes until PFB and PGRAPH agree. compare only bits 14
    // through 31 of the limits
    do {
        gpu->ServiceGraphics();
        register_write(registers, PFB_TLIMIT + index * TILE_STRIDE,
                       memory + size - 1);
        register_write(registers, PFB_TPITCH + index * TILE_STRIDE, pitch);
        register_write(registers, PGRAPH_TLIMIT + index * TILE_STRIDE,
                       memory + size - 1);
        register_write(registers, PGRAPH_TPITCH + index * TILE_STRIDE, pitch);
        if (flags & D3DTILE_FLAGS_ZBUFFER) {
            register_write(registers, PGRAPH_TILE + index * TILE_STRIDE,
                           memory | TILE_IN_USE | TILE_DEPTH_BUFFER);
            register_write(registers, PFB_TILE + index * TILE_STRIDE,
                           memory | TILE_IN_USE | TILE_DEPTH_BUFFER);
            rdi_write(registers, RDI_TILES, RDI_TILE + index * 4,
                      memory | TILE_IN_USE | TILE_DEPTH_BUFFER);
        } else {
            register_write(registers, PGRAPH_TILE + index * TILE_STRIDE,
                           memory | TILE_IN_USE);
            register_write(registers, PFB_TILE + index * TILE_STRIDE,
                           memory | TILE_IN_USE);
            rdi_write(registers, RDI_TILES, RDI_TILE + index * 4,
                      memory | TILE_IN_USE);
        }
        rdi_write(registers, RDI_TILES, RDI_TLIMIT + index * 4,
                  memory + size - 1);
        rdi_write(registers, RDI_TILES, RDI_TPITCH + index * 4, pitch);
    } while (
        register_read(registers, PFB_TILE + index * TILE_STRIDE) !=
            register_read(registers, PGRAPH_TILE + index * TILE_STRIDE) ||
        register_read(registers, PFB_TPITCH + index * TILE_STRIDE) !=
            register_read(registers, PGRAPH_TPITCH + index * TILE_STRIDE) ||
        ((register_read(registers, PFB_TLIMIT + index * TILE_STRIDE) ^
          register_read(registers, PGRAPH_TLIMIT + index * TILE_STRIDE)) &
         0xffffc000));
    if (flags & D3DTILE_FLAGS_ZCOMPRESS) {
        // PFB_ZCOMP takes these two flags in D3DTILE's own bits
        unsigned int compression = (tag >> 2) | D3DTILE_FLAGS_ZCOMPRESS;
        if (flags & D3DTILE_FLAGS_Z32BITS) {
            compression |= D3DTILE_FLAGS_Z32BITS;
        }
        do {
            gpu->ServiceGraphics();
            register_write(registers, PFB_ZCOMP + index * 4, compression);
            register_write(registers, PGRAPH_ZCOMP + index * 4, compression);
            rdi_write(registers, RDI_TILES, RDI_ZCOMP + index * 4, compression);
        } while (register_read(registers, PFB_ZCOMP + index * 4) !=
                 register_read(registers, PGRAPH_ZCOMP + index * 4));
        if (z_offset) {
            unsigned int offset = index | z_offset | 0x80000000;
            do {
                gpu->ServiceGraphics();
                register_write(registers, PFB_ZCOMP_OFFSET, offset);
                register_write(registers, PGRAPH_ZCOMP_OFFSET, offset);
            } while (register_read(registers, PFB_ZCOMP_OFFSET) !=
                     register_read(registers, PGRAPH_ZCOMP_OFFSET));
        }
    }
    register_write(registers, PFIFO_CACHE1_DMA_PUSH, saved);
    return 1;
}

int __stdcall gpu_tile_clear(Gpu *gpu, unsigned int index,
                             unsigned int z_offset)
{
    unsigned char *registers = gpu->registers;
    unsigned int saved;
    gpu_fifo_pause(gpu, &saved);
    do {
        gpu->ServiceGraphics();
        register_write(registers, PFB_TILE + index * TILE_STRIDE, 0);
        register_write(registers, PGRAPH_TILE + index * TILE_STRIDE, 0);
        rdi_write(registers, RDI_TILES, RDI_TILE + index * 4, 0);
    } while (register_read(registers, PFB_TILE + index * TILE_STRIDE) !=
             register_read(registers, PGRAPH_TILE + index * TILE_STRIDE));
    register_write(registers, PFB_ZCOMP + index * 4, 0);
    register_write(registers, PGRAPH_ZCOMP + index * 4, 0);
    rdi_write(registers, RDI_TILES, RDI_ZCOMP + index * 4, 0);
    if (z_offset) {
        register_write(registers, PFB_ZCOMP_OFFSET, 0);
        register_write(registers, PGRAPH_ZCOMP_OFFSET, 0);
    }
    register_write(registers, PFIFO_CACHE1_DMA_PUSH, saved);
    return 1;
}

// wait until PFIFO has read every command, and stop it. *saved gets
// PFIFO_CACHE1_DMA_PUSH, for the caller to put back
void __stdcall gpu_fifo_pause(Gpu *gpu, unsigned int *saved)
{
    unsigned char *registers = gpu->registers;
    gpu_fifo_wait_empty(gpu, registers);
    *saved = register_read(registers, PFIFO_CACHE1_DMA_PUSH);
    register_write(registers, PFIFO_CACHE1_DMA_PUSH, 0);
    while (register_read(registers, PFIFO_CACHE1_DMA_PUSH) &
           PFIFO_DMA_PUSH_BUSY)
        ;
}

void __stdcall gpu_alarm_set(Gpu *gpu, unsigned __int64 time, int absolute)
{
    unsigned char *registers = gpu->registers;
    // keep relative and absolute alarms in separate slots. GPU_NO_ALARM is
    // nonzero, so the first relative alarm uses slot 1
    unsigned int index = 0;
    unsigned __int64 at;
    if (absolute) {
        if (!gpu->relative_alarm) {
            index = 1;
        }
        at = time;
    } else {
        if (gpu->relative_alarm) {
            index = 1;
        }
        gpu->relative_alarm = index;
        at = time + timer_read(registers);
    }
    gpu->alarms[index] = at;
    if ((gpu->alarms[0] < gpu->alarms[1] || gpu->alarms[1] == 0) &&
        gpu->alarms[0] != 0) {
        gpu->alarm = 0;
    } else {
        gpu->alarm = 1;
    }
    unsigned __int64 next = gpu->alarms[gpu->alarm];
    if (next) {
        register_write(registers, PTIMER_ALARM_0, (unsigned int)next);
        if (!gpu->alarm_enabled) {
            // @hack redundant: gpu->registers appears here in place of the
            // local registers
            register_write(gpu->registers, PTIMER_INTR_EN_0, 1);
            gpu->alarm_enabled = 1;
        }
    }
}

void gpu_mode_register_set(Gpu *gpu)
{
    unsigned char *registers = gpu->registers;
    if (XboxHardwareInfo.Flags & XBOX_HW_FLAG_KEEP_RAMDAC_MODE) {
        return;
    }
    unsigned int value = 0;
    switch ((gpu->av_mode >> 16) & 0xff) {
    case 0xf:
        value = 0xdaebc;
        break;
    case 0x10:
        value = 0xe2194;
        break;
    case 0x12:
        value = 0x108e48;
        break;
    }
    if (value) {
        register_write(registers, 0x680680, value);
        register_write(registers, 0x6806a0,
                       ~register_read(registers, 0x6806a0) & 1);
    }
}
