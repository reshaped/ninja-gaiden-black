// video encoder flicker filter

#include <d3d8.h>
#include "d3d8/section.h"

// the filter last sent
unsigned int flicker_filter;

void D3DDevice_SetFlickerFilter(unsigned int filter)
{
    // @hack spelling: read device before the test rather than after it
    D3DDevice *device = D3D__pDevice;
    if (flicker_filter_sent && flicker_filter == filter) {
        return;
    }
    AvSendTVEncoderOption(device->gpu.registers, AV_OPTION_FLICKER_FILTER,
                          filter, 0);
    flicker_filter_sent = 1;
    flicker_filter = filter;
}
