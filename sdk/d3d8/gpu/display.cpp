// scanout buffer, gamma ramp and display mode selection

#include <d3d8types.h>
#include <winerror.h>
#include <xboxkrnl.h>
#include "d3d8/format.h"
#include "d3d8/gpu/gpu.h"
#include "d3d8/gpu/registers.h"
#include "d3d8/section.h"

#define DISPLAY_MODES 185 // the last is a row whose flags are all ones

// a display mode the video encoder can give
struct GpuDisplayMode {
    // the television standard in AV_STANDARD_MASK, the AV pack or 0 for any in
    // AV_PACK_MASK, and AV_FLAGS_ in the rest
    unsigned int flags;
    unsigned short width;
    unsigned short height;
    unsigned int av_mode; // for AvSetDisplayMode, or 0 in the last row
};

// have PTIMER pace the frames from now, period nanoseconds apart
// @hack link: plain inline would make gpu_display_mode_set call this out of
// line, so it uses __forceinline
static __forceinline void gpu_frames_pace(Gpu *gpu, unsigned __int64 period)
{
    gpu->frame_period = period;
    gpu->frame_time = timer_read(gpu->registers) + period;
    gpu_alarm_set(gpu, gpu->frame_time, GPU_ALARM_ABSOLUTE);
}

// sorted by television standard, then AV pack. rows for any pack come last
GpuDisplayMode display_modes[DISPLAY_MODES] = {
#include "d3d8/gpu/display/display_modes.inc"
};

unsigned long cached_av_capabilities;

#define PCRTC_START 0x600800 // the address the display reads from

void gpu_display_start_set(Gpu *gpu, unsigned int address)
{
    unsigned char *registers = gpu->registers;
    // @hack spelling: tests field before mode_pending instead of after it
    int field_is_0 = gpu->field == 0;
    if (gpu->mode_pending) {
        return;
    }
    // the start moves back a line for field 0. in a mode of AV_FLAGS_FIELD,
    // display_mode_apply makes a line half the pitch
    if ((gpu->mode_flags & AV_FLAGS_FIELD) &&
        (gpu->av_mode & GPU_MODE_KIND) != GPU_MODE_KIND_INTERLACED_FIELDS &&
        field_is_0) {
        address -= gpu->pitch / 2;
    } else if ((gpu->av_mode & GPU_MODE_KIND) ==
                   GPU_MODE_KIND_INTERLACED_FIELDS &&
               (gpu->mode_flags & AV_FLAGS_INTERLACED) && field_is_0) {
        address -= gpu->pitch;
    }
    register_write(registers, PCRTC_START, address);
}

// the VGA palette, which holds the gamma ramp. the red, green and blue of each
// level are written in turn, from the level in VGA_DAC_WRITE_INDEX
#define VGA_DAC_WRITE_INDEX 0x6813c8
#define VGA_DAC_DATA 0x6813c9

void gpu_gamma_ramp_load(Gpu *gpu, const D3DGAMMARAMP *ramp)
{
    unsigned char *registers = gpu->registers;
    register_write_byte(registers, VGA_DAC_WRITE_INDEX, 0);
    for (unsigned int level = 0; level < sizeof(ramp->red); level++) {
        // @hack spelling: a cast reads PFIFO_CACHE1_DMA_PUT instead of
        // register_read
        if ((level & 7) == 0) {
            *(volatile unsigned int *)(registers + PFIFO_CACHE1_DMA_PUT);
        }
        register_write_byte(registers, VGA_DAC_DATA, ramp->red[level]);
        register_write_byte(registers, VGA_DAC_DATA, ramp->green[level]);
        register_write_byte(registers, VGA_DAC_DATA, ramp->blue[level]);
    }
}

// return the AV pack, television standard and settings the encoder reports
unsigned long av_capabilities_ask()
{
    if (cached_av_capabilities == 0) {
        AvSendTVEncoderOption(0, AV_QUERY_AV_CAPABILITIES, 0,
                              &cached_av_capabilities);
    }
    return cached_av_capabilities;
}

// start at the first row matching the TV standard. return the first row for
// this AV pack or any pack, falling back to the last row
GpuDisplayMode *display_mode_find()
{
    unsigned long capabilities = av_capabilities_ask();
    unsigned int standard = capabilities & AV_STANDARD_MASK;
    unsigned int pack = capabilities & AV_PACK_MASK;
    GpuDisplayMode *mode;
    unsigned int i;
    for (i = 0; i < DISPLAY_MODES; i++) {
        mode = &display_modes[i];
        if ((mode->flags & AV_STANDARD_MASK) == standard) {
            break;
        }
    }
    for (; i < DISPLAY_MODES; i++) {
        mode = &display_modes[i];
        unsigned int row_pack = mode->flags & AV_PACK_MASK;
        if (!row_pack || row_pack == pack) {
            break;
        }
    }
    return mode;
}

#define HDTV_FLAGS                                                             \
    (AV_FLAGS_HDTV_720p | AV_FLAGS_HDTV_1080i | AV_FLAGS_HDTV_480p)

// the nanoseconds between paced frames
#define PACED_FRAME_60 16683350 // 59.94 hertz
#define PACED_FRAME_50 20000000

long __stdcall gpu_display_mode_set(Gpu *gpu, unsigned int width,
                                    unsigned int height, unsigned int refresh,
                                    unsigned int flags, unsigned int format,
                                    unsigned int pitch)
{
    format = format_linear(format);
    GpuDisplayMode *mode = display_mode_find();
    unsigned long capabilities = av_capabilities_ask();
    unsigned int rows_pack = mode->flags & AV_PACK_MASK;
    unsigned int pack = capabilities & AV_PACK_MASK;
    unsigned int rate = capabilities & (AV_FLAGS_60Hz | AV_FLAGS_50Hz);
    unsigned int hdtv = 0;
    unsigned int scan =
        flags & (D3DPRESENTFLAG_INTERLACED | D3DPRESENTFLAG_PROGRESSIVE);
    if (flags & D3DPRESENTFLAG_FIELD) {
        scan &= ~D3DPRESENTFLAG_INTERLACED;
    }
    if (pack == AV_PACK_HDTV) {
        hdtv = capabilities & HDTV_FLAGS;
    }
    // @bug logic: omitting D3DPRESENTFLAG_EMULATE_REFRESH_RATE leaves any
    // earlier frame pacing active
    // @bug logic: pacing starts before the mode search and stays active if the
    // search returns E_FAIL
    switch (refresh) {
    case 60:
        if ((flags & D3DPRESENTFLAG_EMULATE_REFRESH_RATE) &&
            (rate & AV_FLAGS_50Hz)) {
            gpu_frames_pace(gpu, PACED_FRAME_60);
            rate = AV_FLAGS_50Hz;
        } else {
            rate = AV_FLAGS_60Hz;
        }
        break;
    case 50:
        if ((flags & D3DPRESENTFLAG_EMULATE_REFRESH_RATE) &&
            (rate & AV_FLAGS_60Hz)) {
            gpu_frames_pace(gpu, PACED_FRAME_50);
            rate = AV_FLAGS_60Hz;
        } else {
            rate = AV_FLAGS_50Hz;
        }
        break;
    }
    unsigned int av_mode = 0;
    if (pack) {
        // @bug memory: a television standard without rows starts the search at
        // the last row, whose pack is 0xff. the search then reads past the
        // table's end, until a word whose low byte isn't 0xff
        for (;; mode++) {
            if ((mode->flags & AV_PACK_MASK) != rows_pack) {
                return E_FAIL;
            }
            if (pack == AV_PACK_HDTV && !(hdtv & mode->flags) &&
                (mode->flags & HDTV_FLAGS)) {
                continue;
            }
            if (mode->width != width || mode->height != height) {
                continue;
            }
            if (!(mode->flags & AV_FLAGS_WIDESCREEN) !=
                !(flags & D3DPRESENTFLAG_WIDESCREEN)) {
                continue;
            }
            if (!(mode->flags & AV_FLAGS_FIELD) !=
                !(flags & D3DPRESENTFLAG_FIELD)) {
                continue;
            }
            if (!(mode->flags & AV_FLAGS_10x11PAR) !=
                !(flags & D3DPRESENTFLAG_10X11PIXELASPECTRATIO)) {
                continue;
            }
            if (!(rate & mode->flags)) {
                continue;
            }
            if (!scan ||
                ((scan & D3DPRESENTFLAG_INTERLACED) &&
                 (mode->flags & AV_FLAGS_INTERLACED)) ||
                ((scan & D3DPRESENTFLAG_PROGRESSIVE) &&
                 !(mode->flags & AV_FLAGS_INTERLACED))) {
                break;
            }
        }
        av_mode = mode->av_mode;
        if (!av_mode) {
            return E_FAIL;
        }
        // @hack spelling: av_mode cleared and tested afterward, rather than
        // E_FAIL returned from each test
        if (!(capabilities & rate)) {
            av_mode = 0;
        }
        // a 720p or 1080i mode can be widescreen whatever the settings allow
        if ((pack != AV_PACK_HDTV ||
             !(mode->flags & (AV_FLAGS_HDTV_720p | AV_FLAGS_HDTV_1080i))) &&
            (flags & D3DPRESENTFLAG_WIDESCREEN) &&
            !(capabilities & AV_FLAGS_WIDESCREEN)) {
            av_mode = 0;
        }
        if (!av_mode) {
            return E_FAIL;
        }
    }
    gpu->format = format;
    gpu->pitch = pitch;
    gpu->av_mode = av_mode;
    gpu->ramp_pending[gpu->ramp] = 1;
    gpu->mode_flags = mode->flags;
    gpu->mode_pending = 1;
    return S_OK;
}
