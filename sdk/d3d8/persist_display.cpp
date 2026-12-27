// preserve the displayed image across a reboot and track video encoder filter
// updates

#include <d3d8.h>
#include <d3d8types.h>
#include <windef.h>
#include <xboxkrnl.h>
#include "d3d8/device.h"
#include "d3d8/format.h"
#include "d3d8/gpu/gpu.h"
#include "d3d8/push_buffer.h"
#include "d3d8/resource.h"
#include "d3d8/section.h"

unsigned int soft_display_filter_sent;

unsigned int flicker_filter_sent;

long D3DDevice_PersistDisplay()
{
    D3DDevice *device = D3D__pDevice;
    void *saved = AvGetSavedDataAddress();
    if (saved) {
        MmFreeContiguousMemory(saved);
        AvSetSavedDataAddress(0);
    }
    if (!device->references) {
        return E_FAIL;
    }
    Gpu *gpu = &device->gpu;
    unsigned int next = gpu->flip_count & 1;
    while (gpu->flips[next].pending)
        ;
    D3DSurface *front = device->buffers[1];
    unsigned int format =
        (front->Format & D3DFORMAT_FORMAT_MASK) >> D3DFORMAT_FORMAT_SHIFT;
    // @hack spelling: width and height are read into locals after format,
    // instead of in the call's arguments
    unsigned int width = surface_width(front);
    unsigned int height = surface_height(front);
    D3DSurface *copy = surface_create_contiguous(width, height, format);
    if (!copy) {
        return E_FAIL;
    }
    D3DDevice_CopyRects(front, 0, 0, copy, 0);
    device_wait_all();
    // @hack spelling: registers and mode are read into locals before the loop,
    // mode through device, instead of through gpu in the call
    unsigned char *registers = gpu->registers;
    unsigned int mode = device->gpu.av_mode;
    unsigned long step = 0;
    format = format_linear(format);
    // @bug mismatched-call: AV_FLAGS_FIELD modes pass the full pitch to
    // AvSetDisplayMode, which expects half
    do {
        step = AvSetDisplayMode(registers, step, mode, format,
                                surface_pitch(copy), copy->Data);
    } while (step);
    // setting the display mode loses the video encoder's filters
    flicker_filter_sent = 0;
    soft_display_filter_sent = 0;
    gpu_mode_register_set(gpu);
    unsigned long size = MmQueryAllocationSize(copy);
    MmPersistContiguousMemory(copy, size, TRUE);
    AvSetSavedDataAddress(copy);
    return 0;
}
