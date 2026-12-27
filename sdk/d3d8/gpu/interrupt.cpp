// NV2A interrupt handler and deferred processing

#include <xboxkrnl.h>
#include "d3d8/gpu/gpu.h"
#include "d3d8/gpu/registers.h"
#include "d3d8/section.h"

#define PVIDEO_INTR 0x8100
#define PVIDEO_INTR_BUFFER_0 1

// @hack redundant: this helper reads gpu->registers again instead of leaving
// the test in gpu_dpc
static inline void gpu_video_interrupt(Gpu *gpu)
{
    unsigned char *registers = gpu->registers;
    if (register_read(registers, PVIDEO_INTR) & PVIDEO_INTR_BUFFER_0) {
        register_write(registers, PVIDEO_INTR, PVIDEO_INTR_BUFFER_0);
    }
}

unsigned int display_start;

// @hack implicit: no return, instead of returning a local that the block sets
unsigned int Gpu::TimeStamp()
{
    // @asm opcode: rdtsc
    // clang-format off
    __asm rdtsc
    // clang-format on
}

unsigned char __stdcall gpu_isr(KINTERRUPT *interrupt, void *context)
{
    Gpu *gpu = (Gpu *)context;
    unsigned char *registers = gpu->registers;
    if (!gpu->ready || !register_read(registers, PMC_INTR_EN_0)) {
        return 0;
    }
    unsigned int kind = gpu->av_mode & GPU_MODE_KIND;
    int interlaced_fields = kind == GPU_MODE_KIND_INTERLACED_FIELDS &&
                            (gpu->mode_flags & AV_FLAGS_INTERLACED);
    if (!gpu->field_read &&
        ((gpu->mode_flags & AV_FLAGS_FIELD) || interlaced_fields) &&
        (register_read(registers, PMC_INTR_0) & PMC_INTR_0_PCRTC)) {
        gpu_field_read(gpu);
        unsigned int i = gpu->flip_count & 1;
        gpu->field_read = 1;
        if (gpu->flips[i].pending &&
            gpu->flips[i].vblank == gpu->vblank_count + 1) {
            display_start = gpu->flips[i].address;
        }
        gpu_display_start_set(gpu, display_start);
    }
    register_write(registers, PMC_INTR_EN_0, 0);
    KeInsertQueueDpc(&gpu->dpc, 0, 0);
    return 1;
}

void __stdcall gpu_dpc(KDPC *dpc, void *context, void *argument_1,
                       void *argument_2)
{
    Gpu *gpu = (Gpu *)context;
    unsigned char *registers = gpu->registers;
    unsigned int pending;
    do {
        unsigned int status = register_read(registers, PMC_INTR_0);
        pending = 0;
        if (status & PMC_INTR_0_PGRAPH) {
            pending = gpu->GraphicsInterrupt();
        }
        // @hack redundant: a test for any interrupt but PGRAPH's, which the
        // tests inside it make again
        if (status & ~PMC_INTR_0_PGRAPH) {
            if (status & PMC_INTR_0_PTIMER) {
                pending |= gpu_timer_interrupt(gpu);
            }
            if (status & PMC_INTR_0_PCRTC) {
                // gpu_timer_interrupt counts the frames PTIMER paces
                if (gpu->frame_period == 0) {
                    pending |= gpu_vblank(gpu);
                } else {
                    do {
                        register_write(registers, PCRTC_INTR_0,
                                       PCRTC_INTR_0_VBLANK);
                        status = register_read(registers, PMC_INTR_0);
                    } while (status & PMC_INTR_0_PCRTC);
                }
            }
            if (status & PMC_INTR_0_PFIFO) {
                pending |= gpu_fifo_interrupt(gpu);
            }
            if (status & PMC_INTR_0_PVIDEO) {
                gpu_video_interrupt(gpu);
            }
        }
    } while (pending);
    gpu->field_read = 0;
    register_write(registers, PMC_INTR_EN_0, gpu->interrupt_enable);
}
