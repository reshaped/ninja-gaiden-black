#include <cri_adxt.h>
#include <d3d8.h>
#include <d3d8types.h>
#include <string.h>
#include <xbox.h>
#include "d3d8/device.h"
#include "d3d8/push_buffer.h"
#include "d3d8/resource.h"
#include "d3d8/state.h"
#include "game/frame.h"
#include "render/graphics.h"
#include "render/state_cache.h"

// unbind the index buffer and clear both copies of its base
static inline void device_indices_clear(void)
{
    D3DDevice *device = D3D__pDevice;
    D3DResource *buffer = device->index_buffer;
    index_base = 0;
    if (buffer) {
        resource_internal_release(buffer);
    }
    device->index_buffer = 0;
    device->index_base = 0;
}

// return the remaining reference count. the last release destroys the device
static inline unsigned long device_release(void)
{
    D3DDevice *device = D3D__pDevice;
    if (device->references == 1) {
        device_destroy(device);
        D3D__pDevice = 0;
        memset(device, 0, sizeof(*device));
        return 0;
    }
    return --device->references;
}

// each DisplayMode's D3DPRESENT_INTERVAL_ bits
int presentation_intervals[DISPLAY_MODES] = {
#include "render/graphics/presentation_intervals.inc"
};

D3DDevice *graphics_device; // nothing reads it

int device_reset_pending;

int device_remake_pending;

D3DCOLOR clear_color;

// cached state after startup, with no textures or transforms and a zero
// material
StateCache state_cache_initial;

int display_mode_next;

D3DPRESENT_PARAMETERS present_parameters;

int graphics_started = 0; // nothing reads it

void graphics_start(void)
{
    graphics_started = 1;
    push_buffer_size = 0x100000;
    push_buffer_kick_off_size = 0x8000;
    unsigned long pack = XGetAVPack();
    unsigned long standard = XGetVideoStandard();
    unsigned long flags = XGetVideoFlags();
    memset(&present_parameters, 0, sizeof(present_parameters));
    // @hack redundant: keep the explicit stores to Flags, refresh rate and
    // width even when the defaults already match
    present_parameters.Flags = 0;
    present_parameters.BackBufferFormat = D3DFMT_LIN_A8R8G8B8;
    present_parameters.BackBufferWidth = 720;
    present_parameters.BackBufferHeight = 480;
    present_parameters.BackBufferCount = 1;
    present_parameters.EnableAutoDepthStencil = 1;
    present_parameters.AutoDepthStencilFormat = D3DFMT_LIN_D24S8;
    present_parameters.MultiSampleType = D3DMULTISAMPLE_NONE;
    present_parameters.SwapEffect = D3DSWAPEFFECT_DISCARD;
    if (standard == XC_VIDEO_STANDARD_PAL_I) {
        if (!(flags & XC_VIDEO_FLAGS_PAL_60Hz)) {
            present_parameters.Flags = D3DPRESENTFLAG_EMULATE_REFRESH_RATE;
        }
        present_parameters.FullScreen_RefreshRateInHz = 60;
    } else {
        present_parameters.FullScreen_RefreshRateInHz = 0;
    }
    present_parameters.FullScreen_PresentationInterval =
        presentation_intervals[DISPLAY_MODE_60_OR_IMMEDIATE];
    if (flags & XC_VIDEO_FLAGS_WIDESCREEN) {
        present_parameters.BackBufferWidth = 720;
        present_parameters.Flags |= D3DPRESENTFLAG_WIDESCREEN;
    }
    if (pack == XC_AV_PACK_HDTV && (flags & XC_VIDEO_FLAGS_HDTV_480p)) {
        present_parameters.Flags |= D3DPRESENTFLAG_PROGRESSIVE;
    }
    Direct3D_CreateDevice(D3DCREATE_HARDWARE_VERTEXPROCESSING,
                          &present_parameters, &graphics_device);
    D3DDevice_Clear(0, 0, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL,
                    0, 1.0F, 0);
    D3DDevice_Swap(D3DSWAP_DEFAULT);
    render_states_reset();
    // Direct3D still has white_material. the cache now reports zeros, so a
    // request for a zero material will leave white_material bound
    state_cache_read(&state_cache_initial);
    state_cache = state_cache_initial;
    device_reset_pending = 0;
    device_remake_pending = 0;
    display_mode = DISPLAY_MODE_60_OR_IMMEDIATE;
    display_mode_next = DISPLAY_MODE_NONE;
}

void frame_present(int wait)
{
    D3DDevice_SetStreamSource(0, 0, 0);
    device_indices_clear();
    if (display_mode_next != DISPLAY_MODE_NONE) {
        int interval = presentation_intervals[display_mode_next];
        D3DDevice_SetRenderStateNotInline(D3DRS_PRESENTATIONINTERVAL, interval);
        present_parameters.FullScreen_PresentationInterval = interval;
        display_mode = display_mode_next;
        display_mode_next = DISPLAY_MODE_NONE;
    }
    if (wait) {
        D3DDevice_BlockUntilVerticalBlank();
    }
    D3DDevice_Swap(D3DSWAP_DEFAULT);
    if (device_reset_pending) {
        D3DDevice_Reset(&present_parameters);
        device_reset_pending = 0;
    }
    if (device_remake_pending) {
        ADXM_ShutdownThrd();
        D3DDevice_PersistDisplay();
        device_release();
        Direct3D_CreateDevice(D3DCREATE_HARDWARE_VERTEXPROCESSING,
                              &present_parameters, &graphics_device);
        adx_setup_threads(0);
        device_remake_pending = 0;
    }
}

void render_states_reset(void)
{
    texture_stage_state_set_cached_inline(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG2);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
    texture_stage_state_set_cached_inline(0, D3DTSS_TEXTURETRANSFORMFLAGS,
                                          D3DTTFF_DISABLE);
    texture_stage_state_set_cached_inline(0, D3DTSS_TEXCOORDINDEX, 0);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
    texture_stage_state_set_cached_inline(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    for (unsigned int stage = 0; stage < D3DTSS_MAXSTAGES; stage++) {
        texture_stage_state_set_cached_inline(stage, D3DTSS_MINFILTER,
                                              D3DTEXF_LINEAR);
        texture_stage_state_set_cached_inline(stage, D3DTSS_MAGFILTER,
                                              D3DTEXF_LINEAR);
        texture_set_cached(stage, 0);
    }
    render_state_set_cached_inline(D3DRS_VERTEXBLEND, D3DVBF_DISABLE);
    vertex_shader_set_cached_inline(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1);
    render_state_set_cached_inline(D3DRS_MULTISAMPLEANTIALIAS, 0);
    render_state_set_cached_inline(D3DRS_ZENABLE, D3DZB_TRUE);
    render_state_set_cached_inline(D3DRS_ZWRITEENABLE, 1);
    render_state_set_cached_inline(D3DRS_FOGENABLE, 0);
    render_state_set_cached_inline(D3DRS_LIGHTING, 1);
    render_state_set_cached_inline(D3DRS_AMBIENT, 0xff202020);
    render_state_set_cached_inline(D3DRS_ALPHATESTENABLE, 0);
    render_state_set_cached_inline(D3DRS_ALPHAREF, 0);
    render_state_set_cached(D3DRS_ALPHAFUNC, D3DCMP_GREATER);
    render_state_set_cached(D3DRS_ALPHABLENDENABLE, 0);
    render_state_set_cached(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    render_state_set_cached(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    render_state_set_cached_inline(D3DRS_STENCILENABLE, 0);
    render_state_set_cached(D3DRS_DITHERENABLE, 1);
    render_state_set_cached(D3DRS_FILLMODE, D3DFILL_SOLID);
    render_state_set_cached_inline(D3DRS_EDGEANTIALIAS, 0);
    render_state_set_cached(D3DRS_NORMALIZENORMALS, 0);
    render_state_set_cached(D3DRS_LOCALVIEWER, 0);
    render_state_set_cached_inline(D3DRS_CULLMODE, D3DCULL_NONE);
    memset(&white_material, 0, sizeof(white_material));
    white_material.Diffuse.r = white_material.Ambient.r = 1.0F;
    white_material.Diffuse.g = white_material.Ambient.g = 1.0F;
    white_material.Diffuse.b = white_material.Ambient.b = 1.0F;
    white_material.Diffuse.a = white_material.Ambient.a = 1.0F;
    material_set_cached(&white_material);
    render_state_set_cached(D3DRS_POINTSPRITEENABLE, 0);
    render_state_set_cached(D3DRS_POINTSCALEENABLE, 0);
}
