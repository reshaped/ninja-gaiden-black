// The console the game runs on: its memory, its settings and the parts of its
// devices that no other file has.
#include "console.h"
#include "sound_device.h"
#include "watch.h"
#include <d3d8.h>
#include <dsound.h>
#include <xbox.h>
#include "d3d8/device.h"
#include "d3d8/push_buffer.h"
#include "d3d8/state.h"
#include "d3d8/vertex_shader.h"
#include "file/block.h"
#include "sound/play.h"
#include "system/disc_error.h"
#include "system/main.h"
#include <cassert>
#include <cstdlib>
#include <cstring>

extern void vertex_program_keep(VertexShader *, unsigned);

unsigned long console_language = XC_LANGUAGE_ENGLISH;
bool console_widescreen;

// The SDK's shaders, lights and levels, from the call that makes each until
// the one that frees it.
static std::unordered_map<void *, size_t> allocations;

const std::unordered_map<void *, size_t> &device_allocations()
{
    return allocations;
}

void *XMemAllocDefault(unsigned long bytes, unsigned long attributes)
{
    constexpr unsigned cleared =
        D3D_ALLOC(0, 1, 4, XALLOC_MEMPROTECT_READWRITE);
    assert(attributes == device_memory || attributes == cleared ||
           attributes == report_memory || attributes == notice_memory);
    void *data = nullptr;
    if (posix_memalign(&data, 16, bytes)) {
        return nullptr;
    }
    if (attributes == cleared) {
        std::memset(data, 0, bytes);
    }
    [[maybe_unused]] const bool added = allocations.emplace(data, bytes).second;
    assert(added);
    return data;
}

void XMemFreeDefault(void *address, unsigned long attributes)
{
    assert(attributes == device_memory || attributes == report_memory ||
           attributes == notice_memory);
    [[maybe_unused]] const auto removed = allocations.erase(address);
    assert(removed == 1);
    std::free(address);
}

// The notice of a bad disc asks once, after it has changed how its image is
// cached. Neither way is different here, and it does not look at the answer.
unsigned long XQueryMemoryProtect(void *address)
{
    assert(address && address == disc_error_memory);
    return PAGE_READWRITE;
}

unsigned D3D__TextureState[D3DTSS_MAXSTAGES][D3DTSS_MAX];
// The game takes its two blocks here at the start and never gives them back.
void *XPhysicalAlloc(unsigned long bytes, unsigned long address,
                     unsigned long align, unsigned long protect)
{
    assert(address == MAXULONG_PTR && !align && protect == PAGE_READWRITE);
    void *base = nullptr;
    return posix_memalign(&base, FILE_PAGE_ALIGN, bytes) ? nullptr : base;
}

unsigned long XGetAVPack()
{
    if (session_watch.av_pack) {
        session_watch.av_pack();
    }
    return XC_AV_PACK_STANDARD;
}
// NTSC-M, which the game never names.
unsigned long XGetVideoStandard()
{
    return 1;
}
// Never a high resolution.
unsigned long XGetVideoFlags()
{
    return console_widescreen ? XC_VIDEO_FLAGS_WIDESCREEN : 0;
}
// Stereo, with nothing encoded.
unsigned long XGetAudioFlags()
{
    return 0;
}
unsigned long XGetLanguage()
{
    return console_language;
}
// The player started the disc. No other title handed over.
unsigned long XGetLaunchInfo(unsigned long *, void *)
{
    return ERROR_NOT_FOUND;
}

void D3DDevice_LoadVertexShader(VertexShaderHandle handle, unsigned address)
{
    auto *shader = reinterpret_cast<VertexShader *>(handle - 1);
    assert(D3D__pDevice && (handle & 1) && allocations.count(shader));
    assert(address < VERTEX_PROGRAM_SIZE &&
           shader->length <= VERTEX_PROGRAM_SIZE - address);
    vertex_program_keep(shader, address);
    if (session_watch.vertex_program) {
        session_watch.vertex_program(address);
    }
}

HRESULT IDirectSound_SetI3DL2Listener(LPDIRECTSOUND device,
                                      const DSI3DL2LISTENER *listener,
                                      DWORD apply)
{
    assert(device == dsound && apply == DS3D_IMMEDIATE);
    assert(reverb_preset >= 0 && reverb_preset < REVERB_PRESETS);
    assert(listener == &reverb_presets[reverb_preset]);
    ngb::set_listener_room(*listener);
    if (session_watch.reverb) {
        session_watch.reverb(reverb_preset);
    }
    return 0;
}

unsigned int soft_display_filter;
unsigned int soft_display_filter_sent;

HRESULT IDirectSound_GetSpeakerConfig(LPDIRECTSOUND device, DWORD *config)
{
    assert(device == dsound);
    *config = 0; // stereo
    return 0;
}
void AvSendTVEncoderOption(void *registers, ULONG option, ULONG parameter,
                           ULONG *result)
{
    assert(registers == D3D__pDevice->gpu.registers && !result);
    assert(option == AV_OPTION_ENABLE_LUMA_FILTER && parameter <= 1);
    if (session_watch.luma_filter) {
        session_watch.luma_filter();
    }
}
void D3DDevice_SetFlickerFilter(unsigned level)
{
    assert(level == 0 || level == 5);
    if (session_watch.flicker_filter) {
        session_watch.flicker_filter(level);
    }
}
