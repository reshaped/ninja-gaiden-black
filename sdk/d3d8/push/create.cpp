// push buffer sizing and allocation

#include <xbox.h>
#include "d3d8/device.h"
#include "d3d8/push_buffer.h"
#include "d3d8/resource.h"
#include "d3d8/section.h"

unsigned int push_buffer_kick_off_size;

unsigned int push_buffer_size;

#define PUSH_BUFFER_ALIGNMENT 0x1000

// first fence time. done starts at TIME_FIRST - 1
#define TIME_FIRST 5

long push_buffer_create(D3DDevice *device)
{
    PushWord *base =
        (PushWord *)contiguous_alloc(push_buffer_size, PUSH_BUFFER_ALIGNMENT,
                                     XALLOC_MEMPROTECT_WRITECOMBINE);
    device->base = base;
    if (!base) {
        return E_OUTOFMEMORY;
    }
    device->end = base + push_buffer_size / sizeof(PushWord);
    device->put = base;
    device->limit = base + push_buffer_kick_off_size / sizeof(PushWord) -
                    PUSH_MARGIN / sizeof(PushWord);
    device->time = TIME_FIRST;
    *device->done = TIME_FIRST - TIME_PER_FENCE;

    // the ring has a fence for each push_buffer_kick_off_size bytes of the
    // buffer. their number is rounded up to a power of two, and is two at
    // least
    unsigned int last = (push_buffer_size - 1) / push_buffer_kick_off_size;
    unsigned int bits = 0;
    do {
        last >>= 1;
        bits++;
    } while (last);
    unsigned int length = 1 << bits;
    device->fence_mask = length - 1;
    device->fences = (Fence *)XMemAllocDefault(
        length * sizeof(Fence),
        D3D_ALLOC(0, 1, 4, XALLOC_MEMPROTECT_READWRITE));
    if (!device->fences) {
        return E_OUTOFMEMORY;
    }
    return 0;
}
