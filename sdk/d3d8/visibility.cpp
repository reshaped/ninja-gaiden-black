// visibility test completion and result reporting

#include <d3d8.h>
#include <xbox.h>
#include "d3d8/device.h"
#include "d3d8/push_buffer.h"
#include "d3d8/section.h"

// return index's unwritten report, or null with no memory for its page
VisibilityReport *visibility_report_prepare(unsigned int index)
{
    D3DDevice *device = D3D__pDevice;
    unsigned int page = index / VISIBILITY_PAGE;
    if (!device->reports[page]) {
        device->reports[page] = (VisibilityReport *)XMemAllocDefault(
            VISIBILITY_PAGE * sizeof(VisibilityReport),
            D3D_ALLOC(1, 0, 1, XALLOC_MEMPROTECT_READWRITE));
        if (!device->reports[page]) {
            return 0;
        }
    }
    VisibilityReport *report = &device->reports[page][index % VISIBILITY_PAGE];
    if (!(device->flags & DEVICE_RECORDING)) {
        report->status = REPORT_UNWRITTEN;
    }
    return report;
}

// report type in the high byte for a pixel count
#define REPORT_PIXELS 0x1000000

int D3DDevice_EndVisibilityTest(unsigned int index)
{
    VisibilityReport *report = visibility_report_prepare(index);
    if (!report) {
        return E_OUTOFMEMORY;
    }
    D3DDevice *device = D3D__pDevice;
    report->time = device->time;
    PushWord *put = push_begin(device);
    // reports lie below 16 MB, leaving the high byte free for the report type
    device->put = command_write_two(
        put, PUSH_COMMAND(NV097_SET_ZPASS_PIXEL_COUNT_ENABLE, 2), 0,
#ifdef NGB_ARM64
        // a native address doesn't fit. index leads to the same report
        index | REPORT_PIXELS);
#else
        ((unsigned int)report & PHYSICAL_MASK) | REPORT_PIXELS);
#endif
    return 0;
}
