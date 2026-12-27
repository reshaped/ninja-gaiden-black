// deferred vertical blank, PTIMER, PGRAPH and PFIFO handlers and the kernel
// shutdown callback

#include <d3d8.h>
#include <d3d8types.h>
#include <windef.h>
#include <xboxkrnl.h>
#include "d3d8/device.h"
#include "d3d8/gpu/gpu.h"
#include "d3d8/gpu/registers.h"
#include "d3d8/push_buffer.h"
#include "d3d8/resource.h"
#include "d3d8/section.h"

void gpu_software_method(Gpu *gpu, unsigned int data);

int gpu_vblank(Gpu *gpu)
{
    unsigned char *registers = gpu->registers;
    unsigned int now = gpu->TimeStamp();
    if (gpu->blank_time) {
        gpu->blank_cycles = now - gpu->blank_time;
    }
    gpu->blank_time = now;
    gpu->vblank_count++;
    unsigned char index = register_read_byte(registers, VGA_CRTC_INDEX);
    unsigned int flags = 0;
    if (gpu_flips_show(gpu)) {
        flags = D3DVBLANK_SWAPDONE;
    } else if (gpu->vblank_count == gpu->due_vblank) {
        gpu->due_vblank++;
        flags = D3DVBLANK_SWAPMISSED;
    }
    if (!(gpu->mode_flags & AV_FLAGS_FIELD)) {
        gpu_field_read(gpu);
    }
    do {
        register_write(registers, PCRTC_INTR_0, PCRTC_INTR_0_VBLANK);
    } while (register_read(registers, PMC_INTR_0) & PMC_INTR_0_PCRTC);
    KeSetEvent(&gpu->blank_event, EVENT_INCREMENT, FALSE);
    if (gpu->vblank_callback) {
        D3DVBLANKDATA report;
        report.VBlank = gpu->vblank_count;
        report.Swap = gpu->flip_count;
        report.Flags = flags;
        gpu->vblank_callback(&report);
    }
    register_write_byte(registers, VGA_CRTC_INDEX, index);
    return 0;
}

#define PTIMER_INTR_0 0x9100
#define PTIMER_INTR_0_ALARM 1

int gpu_timer_interrupt(Gpu *gpu)
{
    register_write(gpu->registers, PTIMER_INTR_0, PTIMER_INTR_0_ALARM);
    int index = gpu->alarm;
    if (index == GPU_NO_ALARM || gpu->alarms[index] == 0) {
        register_write(gpu->registers, PTIMER_INTR_EN_0, 0);
        gpu->alarm_enabled = 0;
        return 0;
    }
    for (int served = 0; served < 2; served++) {
        gpu->alarm = (index + 1) % 2;
        gpu->alarms[index] = 0;
        if (index == gpu->relative_alarm) {
            // PTIMER isn't given the other alarm here. that waits for the next
            // gpu_alarm_set, and nothing sets a relative alarm
            gpu->relative_alarm = GPU_NO_ALARM;
            if (gpu->alarm_callback) {
                GpuAlarmCallback callback = gpu->alarm_callback;
                gpu->alarm_callback = 0;
                callback(gpu->alarm_context);
            }
        } else if (gpu->frame_period > 0) {
            gpu->frame_time += gpu->frame_period;
            gpu_alarm_set(gpu, gpu->frame_time, GPU_ALARM_ABSOLUTE);
            gpu_vblank(gpu);
        }
        index = gpu->alarm;
        unsigned __int64 next = gpu->alarms[index];
        if (!next || timer_read(gpu->registers) < next) {
            break;
        }
    }
    return 0;
}

#define PGRAPH_NSOURCE 0x400108 // why PGRAPH interrupted
#define PGRAPH_NSOURCE_ILLEGAL_MTHD 0x40
// the interrupts that trap a method
#define PGRAPH_INTR_NOTIFY 1
#define PGRAPH_INTR_ERROR 0x100000
// the method trapped, and its data
#define PGRAPH_TRAPPED_ADDR 0x400704
#define PGRAPH_TRAPPED_ADDR_MTHD 0x1ffc
#define PGRAPH_TRAPPED_ADDR_CHID_SHIFT 20
#define PGRAPH_TRAPPED_DATA 0x400708

unsigned int Gpu::GraphicsInterrupt()
{
    unsigned char *registers = this->registers;
    register_write(registers, PGRAPH_FIFO, 0);
    unsigned int status = register_read(registers, PGRAPH_INTR);
    unsigned int method = register_read(registers, PGRAPH_TRAPPED_ADDR);
    unsigned int source = register_read(registers, PGRAPH_NSOURCE);
    method &= PGRAPH_TRAPPED_ADDR_MTHD;
    if (status & PGRAPH_INTR_CONTEXT_SWITCH) {
        // @bug logic: the mask clears all channel bits. a PGRAPH request from
        // any channel loads the context for channel zero
        unsigned int channel =
            (method >> PGRAPH_TRAPPED_ADDR_CHID_SHIFT) & 0x1f;
        register_write(registers, PGRAPH_INTR, PGRAPH_INTR_CONTEXT_SWITCH);
        // @hack redundant: this loop reads this->registers instead of the
        // local registers
        while (register_read(this->registers, PGRAPH_STATUS))
            ;
        SetGraphicsChannel(channel);
        status = register_read(registers, PGRAPH_INTR);
        if (!status) {
            register_write(registers, PGRAPH_FIFO, 1);
            return register_read(registers, PGRAPH_INTR);
        }
    }
    register_write(registers, PGRAPH_INTR, status);
    if (source && (status & (PGRAPH_INTR_NOTIFY | PGRAPH_INTR_ERROR))) {
        unsigned int data = register_read(registers, PGRAPH_TRAPPED_DATA);
        if (!(source & PGRAPH_NSOURCE_ILLEGAL_MTHD)) {
            if (method == NV097_NO_OPERATION) {
                gpu_software_method(this, data);
            } else {
                gpu_error_report(GPU_ERROR_GRAPHICS, source, method, data);
            }
        }
    }
    register_write(registers, PGRAPH_FIFO, 1);
    return register_read(registers, PGRAPH_INTR);
}

#define PFIFO_INTR_0_CACHE_ERROR 1
#define PFIFO_INTR_0_DMA_PUSHER 0x1000 // an error in the push buffer
#define PFIFO_INTR_0_SEMAPHORE 0x100000
#define PFIFO_INTR_0_ACQUIRE_TIMEOUT 0x1000000
#define PFIFO_DEBUG_0 0x2080
#define PFIFO_CACHES_DMA_SUSPEND_BUSY 0x10
#define PULL0_HASH_BUSY 0x1000 // set in PFIFO_CACHE1_PULL0
// the most reads made for PULL0_HASH_BUSY to clear
#define PULL0_WAIT_READS 0xffff

unsigned int __stdcall gpu_fifo_interrupt(Gpu *gpu)
{
    unsigned char *registers = gpu->registers;
    unsigned int status = register_read(registers, PFIFO_INTR_0);
    if (status & PFIFO_INTR_0_SEMAPHORE) {
        register_write(registers, PFIFO_INTR_0, PFIFO_INTR_0_SEMAPHORE);
    }
    if (status & PFIFO_INTR_0_ACQUIRE_TIMEOUT) {
        register_write(registers, PFIFO_INTR_0, PFIFO_INTR_0_ACQUIRE_TIMEOUT);
    }
    status = register_read(registers, PFIFO_INTR_0);
    if (status & PFIFO_INTR_0_CACHE_ERROR) {
        unsigned int pull = register_read(registers, PFIFO_CACHE1_PULL0);
        register_write(registers, PFIFO_CACHES, 0);
        register_write(registers, PFIFO_CACHE1_PULL0, 0);
        register_write(registers, PFIFO_INTR_0, PFIFO_INTR_0_CACHE_ERROR);
        for (unsigned int count = PULL0_WAIT_READS;
             count && (pull & PULL0_HASH_BUSY); count--) {
            pull = register_read(registers, PFIFO_CACHE1_PULL0);
        }
        register_write(registers, PFIFO_CACHE1_HASH, 0);
        register_write(registers, PFIFO_CACHE1_PULL0, 1);
        register_write(registers, PFIFO_CACHES, 1);
    }
    if (status & PFIFO_INTR_0_DMA_PUSHER) {
        gpu_error_report(GPU_ERROR_FIFO, 0, 0, 0);
        register_write(registers, PFIFO_INTR_0, PFIFO_INTR_0_DMA_PUSHER);
        register_write(registers, PFIFO_CACHE1_DMA_STATE, 0);
        if (register_read(registers, PFIFO_CACHE1_DMA_PUT) !=
            register_read(registers, PFIFO_CACHE1_DMA_GET)) {
            register_write(registers, PFIFO_CACHE1_DMA_GET,
                           register_read(registers, PFIFO_CACHE1_DMA_GET) + 4);
        }
    }
    if (register_read(registers, PFIFO_CACHE1_DMA_PUSH) &
        PFIFO_DMA_PUSH_SUSPENDED) {
        while (!(register_read(registers, PFIFO_CACHE1_STATUS) & PFIFO_EMPTY) &&
               !register_read(registers, PFIFO_INTR_0)) {
            if (register_read(registers, PGRAPH_INTR)) {
                gpu->GraphicsInterrupt();
            }
            // @bug logic: while PTIMER paces frames, gpu_dpc only acknowledges
            // display blanks. counting them here as well as timer ticks
            // advances vblank_count too fast and shows flips early
            if (register_read(registers, PMC_INTR_0) & PMC_INTR_0_PCRTC) {
                gpu_vblank(gpu);
            }
        }
        if (register_read(registers, PFIFO_CACHE1_STATUS) & PFIFO_EMPTY) {
            while (register_read(registers, PFIFO_CACHES) &
                   PFIFO_CACHES_DMA_SUSPEND_BUSY)
                ;
            register_write(registers, PFIFO_CACHE1_DMA_PUSH,
                           register_read(registers, PFIFO_CACHE1_DMA_PUSH) &
                               ~PFIFO_DMA_PUSH_SUSPENDED);
        }
    }
    if (!register_read(registers, PFIFO_INTR_0)) {
        register_write(registers, PFIFO_CACHE1_PULL0, 1);
        register_write(registers, PFIFO_CACHES, 1);
    }
    return register_read(registers, PFIFO_INTR_0) |
           (register_read(registers, PFIFO_DEBUG_0) & 1);
}

// software methods use the depth/stencil and color clear registers as a pair of
// arguments, in that order
#define PGRAPH_ZSTENCIL_CLEAR_VALUE 0x401a88
#define PGRAPH_COLOR_CLEAR_VALUE 0x40186c

// the low bits of the NV097_NO_OPERATION payload select the software method
void gpu_software_method(Gpu *gpu, unsigned int data)
{
    unsigned char *registers = gpu->registers;
    unsigned int argument = data >> SOFTWARE_ARGUMENT_SHIFT;
    switch (data & ((1 << SOFTWARE_ARGUMENT_SHIFT) - 1)) {
    case SOFTWARE_METHOD_FLIP: {
        unsigned int interval = argument & FLIP_BLANKS;
        unsigned int immediate = argument & FLIP_IMMEDIATE;
        unsigned int address = argument & ~(FLIP_BLANKS | FLIP_IMMEDIATE);
        unsigned int target = gpu->queued_vblank + interval;
        unsigned int vblank = gpu->vblank_count;
        unsigned int missed = 0;
        int until = 0;
        int ahead = target - vblank;
        if (ahead <= 0) {
            if (interval) {
                missed = 1 - ahead;
            }
            target = immediate ? vblank : vblank + 1;
            ahead = target - vblank;
        }
        gpu->due_vblank = target + interval;
        gpu->queued_vblank = target;
        // estimate the cycles until the target vertical blank from the last
        // measured interval
        if (gpu->blank_cycles) {
            until =
                gpu->blank_cycles * ahead + gpu->blank_time - gpu->TimeStamp();
            if (until < 0) {
                until = 0;
            }
        }
        unsigned int i = gpu->queued_count & 1;
        gpu->flips[i].pending = 1;
        gpu->flips[i].vblank = target;
        gpu->flips[i].address = address;
        gpu->queued_count++;
        gpu_flips_show(gpu);
        if (gpu->swap_callback) {
            D3DSWAPDATA report;
            report.Swap = gpu->queued_count;
            report.SwapVBlank = target;
            report.MissedVBlanks = missed;
            report.TimeUntilSwapVBlank = until;
            report.TimeBetweenSwapVBlanks = gpu->blank_cycles * interval;
            gpu->swap_callback(&report);
        }
        break;
    }
    case SOFTWARE_METHOD_11:
        break;
    case SOFTWARE_METHOD_OWN_RUN_CHAIN:
        d3d_device.runs_waiting--;
        push_buffer_runs_finish(&d3d_device.runs[argument]);
        write_combine_flush();
        break;
    case SOFTWARE_METHOD_RUN_CHAIN:
        d3d_device.runs_waiting--;
        // fall through
    case SOFTWARE_METHOD_RECORDED_RUN:
        push_buffer_runs_finish((PushBufferRun *)(argument | PHYSICAL_MAP));
        write_combine_flush();
        break;
    case SOFTWARE_METHOD_FENCE:
        KeSetEvent(&gpu->fence_event, EVENT_INCREMENT, FALSE);
        break;
    case SOFTWARE_METHOD_6:
    case SOFTWARE_METHOD_CALLBACK: {
        D3DCALLBACK callback =
            (D3DCALLBACK)register_read(registers, PGRAPH_ZSTENCIL_CLEAR_VALUE);
        callback(register_read(registers, PGRAPH_COLOR_CLEAR_VALUE));
        break;
    }
    case SOFTWARE_METHOD_DXT1_NOISE:
        rdi_write(registers, 0xe0, 0x50, argument);
        rdi_write(registers, 0xdf, 8, argument);
        break;
    case SOFTWARE_METHOD_REGISTER_WRITE: {
        unsigned int offset =
            register_read(registers, PGRAPH_ZSTENCIL_CLEAR_VALUE);
        register_write(registers, offset,
                       register_read(registers, PGRAPH_COLOR_CLEAR_VALUE));
        break;
    }
    default:
        gpu_error_report(GPU_ERROR_SOFTWARE_METHOD, 0, 0, data);
    }
}

// the border's colour, black as YCbCr
#define PRAMDAC_FP_MARGIN_COLOR 0x68084c
#define MARGIN_BLACK_YCBCR 0x800080

void __stdcall gpu_shutdown_notify(HAL_SHUTDOWN_REGISTRATION *registration)
{
    Gpu *gpu = CONTAINING_RECORD(registration, Gpu, shutdown);
    unsigned char *registers = gpu->registers;
    // SCART and VGA take RGB, and the other packs YCbCr
    if (cached_av_capabilities) {
        if ((cached_av_capabilities & AV_PACK_MASK) == AV_PACK_SCART ||
            (cached_av_capabilities & AV_PACK_MASK) == AV_PACK_VGA) {
            register_write(registers, PRAMDAC_FP_MARGIN_COLOR, 0);
        } else {
            register_write(registers, PRAMDAC_FP_MARGIN_COLOR,
                           MARGIN_BLACK_YCBCR);
        }
    }
    register_write(registers, PMC_INTR_EN_0, 0);
    gpu_shut_down(gpu);
}
