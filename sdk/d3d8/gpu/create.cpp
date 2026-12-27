// register the NV2A interrupt, deferred procedure call and shutdown handler
// with the kernel before starting the GPU

#include <conio.h>
#include <windef.h>
#include <xboxkrnl.h>
#include "d3d8/gpu/gpu.h"
#include "d3d8/section.h"

// the chip's interrupt on the bus, as HalGetInterruptVector takes it
#define GPU_BUS_INTERRUPT_LEVEL 3

// the chip on the PCI bus, and its AGP command register, with the field for the
// requests it may have waiting
#define GPU_PCI_BUS 1
#define GPU_PCI_SLOT 0
#define GPU_AGP_COMMAND 0x4c
#define GPU_AGP_REQUEST_DEPTH 0x1f000000

int gpu_create(Gpu *gpu)
{
    KeInitializeDpc(&gpu->dpc, gpu_dpc, gpu);
    KeInitializeEvent(&gpu->fence_event, NotificationEvent, TRUE);
    KeInitializeEvent(&gpu->blank_event, NotificationEvent, TRUE);
    if (!gpu_map_registers(gpu)) {
        return 0;
    }
    if (!gpu_read_identity(gpu)) {
        return 0;
    }
    KIRQL irql;
    ULONG vector = HalGetInterruptVector(GPU_BUS_INTERRUPT_LEVEL, &irql);
    KeInitializeInterrupt(&gpu->interrupt, gpu_isr, gpu, vector, irql,
                          LevelSensitive, TRUE);
    if (!KeConnectInterrupt(&gpu->interrupt)) {
        return 0;
    }
    gpu->shutdown.NotificationRoutine = gpu_shutdown_notify;
    gpu->shutdown.Priority = 0;
    HalRegisterShutdownNotification(&gpu->shutdown, TRUE);
    if (!gpu_start_units(gpu)) {
        return 0;
    }
    for (unsigned int i = 0; i < 2; i++) {
        D3DGAMMARAMP *ramp = &gpu->ramps[i];
        for (unsigned int level = 0; level < sizeof(ramp->red); level++) {
            ramp->red[level] = (unsigned char)level;
            ramp->green[level] = (unsigned char)level;
            ramp->blue[level] = (unsigned char)level;
        }
    }
    _outp(GPU_FIELD_PORT, 1);
    ULONG command;
    HalReadWritePCISpace(GPU_PCI_BUS, GPU_PCI_SLOT, GPU_AGP_COMMAND, &command,
                         sizeof(command), FALSE);
    command |= GPU_AGP_REQUEST_DEPTH;
    HalReadWritePCISpace(GPU_PCI_BUS, GPU_PCI_SLOT, GPU_AGP_COMMAND, &command,
                         sizeof(command), TRUE);
    // gpu_isr ignores interrupts until ready is set, so set it before
    // gpu_start_engines enables interrupts
    gpu->ready = 1;
    if (!gpu_start_engines(gpu)) {
        return 0;
    }
    return 1;
}
