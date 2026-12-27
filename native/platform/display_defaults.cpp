#include "display_device.h"
#include <d3d8.h>
#include "d3d8/device.h"
#include "d3d8/state.h"

#include <algorithm>
#include <iterator>

namespace ngb
{
// The hardware setters in sdk/d3d8/device.cpp also write GPU registers.
// The Mac consumes the cached states. Initialize them from the same retail
// tables before the first frame can read or change them.
void display_defaults()
{
    static constexpr unsigned values[] = {
#include "d3d8/device/render_state_defaults.inc"
    };
    static constexpr unsigned char stage_values[] = {
#include "d3d8/device/texture_stage_state_defaults.inc"
    };
    static_assert(std::size(values) == D3DRS_MAX - PIXEL_SHADER_STATES);
    static_assert(std::size(stage_values) == D3DTSS_MAX);
    auto &device = *D3D__pDevice;
    for (unsigned i = 0; i < D3DTS_MAX; ++i) {
        D3DMATRIX identity{};
        for (unsigned n = 0; n < 4; ++n) {
            identity.m[n][n] = 1;
        }
        D3DDevice_SetTransform(i, &identity);
    }
    for (unsigned i = PIXEL_SHADER_STATES; i < D3DRS_MAX; ++i) {
        if (i != D3DRS_MULTISAMPLEMODE && i != D3DRS_SWAPFILTER &&
            i != D3DRS_PRESENTATIONINTERVAL) {
            D3D__RenderState[i] = values[i - PIXEL_SHADER_STATES];
        }
    }
    D3D__RenderState[D3DRS_ZENABLE] = device.depth_surface != nullptr;
    for (unsigned i = 0; i < D3DTSS_MAXSTAGES; ++i) {
        std::copy_n(stage_values, D3DTSS_MAX, D3D__TextureState[i]);
        D3D__TextureState[i][D3DTSS_TEXCOORDINDEX] = i;
    }
    D3D__TextureState[0][D3DTSS_COLOROP] = D3DTOP_MODULATE;
    D3D__TextureState[0][D3DTSS_ALPHAOP] = D3DTOP_SELECTARG1;
    D3DDevice_SetScreenSpaceOffset(0, 0);
}
} // namespace ngb
