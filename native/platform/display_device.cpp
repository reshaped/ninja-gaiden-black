#include "display_device.h"
#include <d3d8.h>
#include <d3d8types.h>
#include <xboxkrnl.h>
#include <xgraphics.h>
#include "d3d8/device.h"
#include "d3d8/format.h"
#include "d3d8/gpu/gpu.h"
#include "d3d8/push_buffer.h"
#include "d3d8/resource.h"
#include "d3d8/state.h"
#include "d3d8/vertex_shader.h"

#include <cstring>
#include <iterator>
#include <numeric>
#include <stdexcept>
#include <string>
#include <utility>

// The part of Direct3D that waits for a television. The game chooses when to
// swap and how many blanks a picture stays up. This counts the blanks and shows
// the flips as gpu_software_method and gpu_vblank in sdk/d3d8/gpu do, for a
// chip that needs no time to draw. A blank passes only when the game waits for
// one, so nothing here depends on the time of day.
D3DDevice d3d_device;
D3DDevice *D3D__pDevice;
unsigned index_base;
unsigned push_buffer_size;
unsigned push_buffer_kick_off_size;

namespace ngb
{
DisplayEvents display_events;
}

namespace
{
// The device's time as each flip was queued. The chip stalls after a flip until
// it shows, so it reaches no fence of that time or later before then.
unsigned flip_times[2];

void show_flips(Gpu &gpu)
{
    for (;;) {
        const unsigned i = gpu.flip_count & 1;
        auto &flip = gpu.flips[i];
        if (!flip.pending || flip.vblank != gpu.vblank_count) {
            return;
        }
        flip.pending = 0;
        gpu.ramp_pending[i] = 0;
        ++gpu.flip_count;
    }
}

void queue_flip(D3DDevice &device)
{
    auto &gpu = device.gpu;
    const unsigned asked = D3D__RenderState[D3DRS_PRESENTATIONINTERVAL];
    unsigned interval = 0;
    if (asked == D3DPRESENT_INTERVAL_DEFAULT ||
        asked & D3DPRESENT_INTERVAL_ONE) {
        interval |= 1;
    }
    if (asked & D3DPRESENT_INTERVAL_TWO) {
        interval |= 2;
    }
    if (asked & D3DPRESENT_INTERVAL_THREE) {
        interval |= 3;
    }
    unsigned target = gpu.queued_vblank + interval;
    if (int(target - gpu.vblank_count) <= 0) {
        target = asked & D3DPRESENT_INTERVAL_IMMEDIATE ? gpu.vblank_count
                                                       : gpu.vblank_count + 1;
    }
    gpu.due_vblank = target + interval;
    gpu.queued_vblank = target;
    const unsigned i = gpu.queued_count++ & 1;
    if (gpu.flips[i].pending) {
        throw std::runtime_error("a third flip queued before the first showed");
    }
    gpu.flips[i] = {1, target, device.buffers[1]->Data};
    flip_times[i] = device.time;
    show_flips(gpu);
}

// The buffers that frame_buffers_make lays out. Nothing reads their pixels
// here, so they only need places of their own.
void make_buffers(D3DDevice &device, const D3DPRESENT_PARAMETERS &asked)
{
    const unsigned width = asked.BackBufferWidth;
    const unsigned height = asked.BackBufferHeight;
    const unsigned bytes = width * height * 4;
    device.buffer_count = 2;
    for (unsigned i = 0; i < device.buffer_count; ++i) {
        device.buffers[i] = &device.surfaces[i];
        XGSetSurfaceHeader(width, height, asked.BackBufferFormat,
                           device.buffers[i], i * bytes, 0);
    }
    device.depth_surface = &device.depth;
    XGSetSurfaceHeader(width, height, asked.AutoDepthStencilFormat,
                       device.depth_surface, device.buffer_count * bytes, 0);
    device.render_target = device.buffers[0];
    device.depth_buffer = device.depth_surface;
    device.render_target->Common += D3DCOMMON_INTREFCOUNT_1;
    device.depth_buffer->Common += D3DCOMMON_INTREFCOUNT_1;
    device.target_scale_x = device.target_scale_y = 1.0F;
    device.scale_x = device.scale_y = 1.0F;
    depth_format_max(device.depth_surface, &device.scale_z);
    device.clip_width = width;
    device.clip_height = height;
    device.viewport = {0, 0, width, height, 0.0F, 1.0F};
}
} // namespace

long __stdcall Direct3D_CreateDevice(unsigned flags,
                                     D3DPRESENT_PARAMETERS *asked,
                                     D3DDevice **out)
{
    // These are what the game asks for on an NTSC console with the standard AV
    // pack, for either shape of television. Another picture needs a mode of its
    // own below.
    if (flags != D3DCREATE_HARDWARE_VERTEXPROCESSING ||
        (asked->Flags & ~D3DPRESENTFLAG_WIDESCREEN) ||
        asked->BackBufferWidth != 720 || asked->BackBufferHeight != 480 ||
        asked->BackBufferFormat != D3DFMT_LIN_A8R8G8B8 ||
        asked->BackBufferCount != 1 ||
        asked->AutoDepthStencilFormat != D3DFMT_LIN_D24S8 ||
        asked->MultiSampleType != D3DMULTISAMPLE_NONE ||
        asked->SwapEffect != D3DSWAPEFFECT_DISCARD ||
        asked->FullScreen_RefreshRateInHz) {
        throw std::runtime_error("unsupported display parameters");
    }
    if (D3D__pDevice) {
        throw std::runtime_error("a second display device");
    }
    auto &device = d3d_device;
    std::memset(&device, 0, sizeof(device));
    D3D__pDevice = &device;
    device.references = 1;
    make_buffers(device, *asked);
    // Draws copy what they read at submission, so no resource waits for a later
    // fence.
    device.done = &device.time;
    // A new device shows each level as it is.
    for (auto &ramp : device.gpu.ramps) {
        std::iota(std::begin(ramp.red), std::end(ramp.red), 0);
        std::iota(std::begin(ramp.green), std::end(ramp.green), 0);
        std::iota(std::begin(ramp.blue), std::end(ramp.blue), 0);
    }
    // That mode is interlaced. Swaps wait for the blanks of either field.
    device.gpu.mode_flags = AV_FLAGS_INTERLACED | AV_FLAGS_60Hz;
    ngb::display_events.commands();
    device.vertex_shader = &fvf_vertex_shader;
    D3DDevice_SetVertexShader(D3DFVF_XYZRHW);
    D3DDevice_SetVertexShader(D3DFVF_XYZ);
    ngb::display_defaults();
    D3D__RenderState[D3DRS_PRESENTATIONINTERVAL] =
        asked->FullScreen_PresentationInterval;
    *out = &device;
    return 0;
}

unsigned D3DDevice_Swap(unsigned flags)
{
    auto &device = *D3D__pDevice;
    if (flags != D3DSWAP_DEFAULT) {
        throw std::runtime_error("unsupported swap " + std::to_string(flags));
    }
    auto &swaps = device.gpu.channel_memory.swap_count;
    fence_insert(0);
    if (const auto fence = device.swap_fences[(swaps - 1) & 1]) {
        time_wait(fence, TIME_WAIT_FLIP);
    }
    ++swaps;
    std::swap(device.buffers[0]->Data, device.buffers[1]->Data);
    std::swap(device.buffers[0]->Lock, device.buffers[1]->Lock);
    ngb::display_events.commands();
    queue_flip(device);
    device.swap_fences[swaps & 1] = fence_insert(0);
    D3D__DirtyFlags |= DIRTY_LIGHTING | DIRTY_LIGHT_SLOTS;
    if (ngb::display_events.swapped) {
        ngb::display_events.swapped();
    }
    return swaps;
}

void ngb::vertical_blank()
{
    auto &gpu = D3D__pDevice->gpu;
    ++gpu.vblank_count;
    const unsigned shown = gpu.flip_count;
    show_flips(gpu);
    unsigned flags = 0;
    if (gpu.flip_count != shown) {
        flags = D3DVBLANK_SWAPDONE;
    } else if (gpu.vblank_count == gpu.due_vblank) {
        ++gpu.due_vblank;
        flags = D3DVBLANK_SWAPMISSED;
    }
    // display_mode_apply starts the count so that the two always differ.
    gpu.field = ~gpu.vblank_count & 1;
    if (gpu.vblank_callback) {
        D3DVBLANKDATA report{gpu.vblank_count, gpu.flip_count, flags};
        gpu.vblank_callback(&report);
    }
    if (display_events.blank) {
        display_events.blank();
    }
}

void D3DDevice_BlockUntilVerticalBlank()
{
    ngb::vertical_blank();
}

void __stdcall time_wait(unsigned time, unsigned)
{
    auto &gpu = D3D__pDevice->gpu;
    while (gpu.flip_count != gpu.queued_count &&
           int(time - flip_times[gpu.flip_count & 1]) >= 0) {
        ngb::vertical_blank();
    }
}

void ngb::release_display()
{
    std::memset(&d3d_device, 0, sizeof(d3d_device));
    D3D__pDevice = nullptr;
}
