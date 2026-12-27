#include "movie_device.h"
#include "archive_device.h"
#include "movie_sound.h"
#include "stop.h"
#include "content/disc.h"
#include "mac/audio_video.h"
#include "sofdec/mwsfd/handle.h"
#include "sofdec/sfx/sfx.h"
#include "movie/player.h"
#include "system/main.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <new>
#include <optional>
#include <stdexcept>

namespace
{
using ngb::mac::Movie;
using ngb::mac::Picture;

struct Player {
    MwsfdHandle *handle{};
    std::unique_ptr<ngb::MovieSound> audio;
    std::unique_ptr<Movie> decoder;
    std::vector<uint8_t> metadata;
    Picture picture{};
    int began{}, paused_at{}, pitch{}, height{};
    bool borrowed{}, paused{}, sound{true}, converted{};
};

thread_local Player device;
thread_local ngb::MoviePlayback report;
thread_local MwsfdInitPrm init;

Player &player(MwsfdHandle *handle)
{
    if (!handle || handle != device.handle || !handle->used) {
        throw std::runtime_error("inactive movie player");
    }
    return device;
}

int clock_ticks(const Player &p)
{
    auto now = p.paused ? p.paused_at : system_state.vertical_blanks;
    auto blanks = now - p.began;
    if (blanks < 0 || !(init.vhz > 0)) {
        throw std::runtime_error("invalid movie clock");
    }
    return int(std::llround(blanks * 90000.0 / init.vhz));
}

bool inside_heap(uintptr_t address, size_t bytes)
{
    auto &heap = system_state.blocks[0];
    auto base = reinterpret_cast<uintptr_t>(heap.address);
    return base && address >= base && address - base <= heap.size &&
           bytes <= heap.size - (address - base);
}
} // namespace

namespace ngb
{
const MoviePlayback &movie_playback()
{
    return report;
}

std::string movie_path(const char *name)
{
    std::string path(name);
    std::replace(path.begin(), path.end(), '\\', '/');
    if (path.starts_with("d:/") || path.starts_with("D:/")) {
        path.erase(0, 3);
    }
    if (!path.starts_with("movie/") || path.find('/', 6) != std::string::npos ||
        path.find("..") != std::string::npos) {
        throw std::runtime_error("invalid movie path " + path);
    }
    return path;
}
} // namespace ngb

void mwPlyInitSfdFx(MwsfdInitPrm *request)
{
    if (!request || !std::isfinite(request->vhz) || request->vhz <= 0 ||
        request->vsyncs != 1 || request->latency != 1 || device.handle) {
        throw std::runtime_error("unsupported Sofdec initialization");
    }
    init = *request;
    ADXT_Init();
}

int mwPlyCalcWorkCprmSfd(MwsfdCrePrm *params)
{
    if (!params || params->ftype != MWSFD_FTYPE_SFD ||
        params->max_width != MOVIE_WIDTH ||
        params->max_height != MOVIE_HEIGHT ||
        (params->compo_mode != SFX_COMPO_AUTO &&
         params->compo_mode != SFX_COMPO_OPAQUE)) {
        throw std::runtime_error("unsupported movie parameters");
    }
    // VideoToolbox owns its private storage. The SDK handle remains in
    // the work block reserved and released by movie_play_pending.
    return sizeof(MwsfdHandle);
}

MwsfdHandle *mwPlyCreateSofdec(MwsfdCrePrm *params)
{
    auto address = reinterpret_cast<uintptr_t>(params->work);
    if (!init.vhz || device.handle || address % alignof(MwsfdHandle) ||
        params->work_size < mwPlyCalcWorkCprmSfd(params) ||
        !inside_heap(address, params->work_size)) {
        throw std::runtime_error("invalid movie work block");
    }
    report = {};
    auto *h = new (params->work) MwsfdHandle{};
    h->used = 1;
    h->stat = MWE_PLY_STAT_STOP;
    h->cprm = *params;
    h->work = params->work;
    h->work_size = params->work_size;
    device.audio = std::make_unique<ngb::MovieSound>();
    h->adxt = device.audio->player();
    device.handle = h;
    return h;
}

void mwPlyDestroy(MwsfdHandle *handle)
{
    auto &p = player(handle);
    if (p.borrowed || (handle->stat != MWE_PLY_STAT_STOP &&
                       handle->stat != MWE_PLY_STAT_PLAYEND)) {
        throw std::runtime_error("movie still in use at release");
    }
    std::destroy_at(handle);
    device = {};
    report.destroyed = true;
}

void mwPlyPause(MwsfdHandle *handle, int on)
{
    auto &p = player(handle);
    if (p.paused == bool(on)) {
        return;
    }
    if (on) {
        p.paused_at = system_state.vertical_blanks;
    } else {
        p.began += system_state.vertical_blanks - p.paused_at;
    }
    p.paused = on;
    ADXT_Pause(p.audio->player(), on);
}

void mwPlySetAudioCh(MwsfdHandle *handle, int channel)
{
    if (player(handle).decoder || channel < 0 || channel >= 32) {
        throw std::runtime_error("invalid movie audio selection");
    }
    report.channel = channel;
}

void mwPlySetAudioSw(MwsfdHandle *handle, int on)
{
    player(handle).sound = on;
}

void mwPlySetOutVol(MwsfdHandle *handle, int volume)
{
    ADXT_SetOutVol(player(handle).audio->player(), volume);
    report.volume = volume;
}

void *mwPlyGetAdxtHn(MwsfdHandle *handle)
{
    return player(handle).audio->player();
}

void mwPlyStartFname(MwsfdHandle *handle, const char *name)
{
    auto &p = player(handle);
    if (p.decoder || p.paused) {
        throw std::runtime_error("invalid movie start");
    }
    const auto &disc = ngb::mounted_disc();
    report.file = ngb::movie_path(name);
    ngb::note_operation("start of movie " + report.file);
    ngb::movie::Program input(
        disc.file_size(report.file),
        [disc, path = report.file](size_t at, size_t bytes) {
            return disc.read_range(path, at, bytes);
        });
    std::optional<uint8_t> channel;
    if (p.sound) {
        channel = uint8_t(report.channel);
    }
    auto data = ngb::movie::demux(std::move(input), channel);
    if (channel && data.audio.empty()) {
        throw std::runtime_error("no sound channel " +
                                 std::to_string(report.channel) + " in " +
                                 report.file);
    }
    auto track = std::move(data.audio);
    if (handle->cprm.compo_mode == SFX_COMPO_AUTO) {
        p.metadata = std::move(data.private_data);
        auto tags = ngb::movie::metadata(p.metadata);
        if (!tags.empty()) {
            handle->additional_info.data =
                const_cast<unsigned char *>(tags.data());
            handle->additional_info.len = int(tags.size());
        }
    }
    p.decoder = std::make_unique<Movie>(std::move(data));
    report.duration = p.decoder->duration_ticks();
    if (channel) {
        p.audio->start(std::move(track));
    }
    handle->stat = MWE_PLY_STAT_PREP;
    p.began = system_state.vertical_blanks;
}

void mwSfdStop(MwsfdHandle *handle)
{
    auto &p = player(handle);
    if (p.borrowed) {
        throw std::runtime_error("movie picture still borrowed");
    }
    p.audio->stop();
    handle->stat = MWE_PLY_STAT_STOP;
    report.stopped = true;
}

int mwPlyGetStat(MwsfdHandle *handle)
{
    player(handle);
    return handle->stat;
}

void mwPlyGetTime(MwsfdHandle *handle, int *time, int *unit)
{
    *time = clock_ticks(player(handle));
    *unit = 90000;
}

void mwPlyGetCurFrm(MwsfdHandle *handle, MwsfdFrmObj *frame)
{
    auto &p = player(handle);
    if (p.borrowed || !p.decoder) {
        throw std::runtime_error("invalid movie picture request");
    }
    frame->image = nullptr;
    if (p.paused || handle->stat == MWE_PLY_STAT_PLAYEND) {
        return;
    }
    auto now = uint64_t(clock_ticks(p));
    if (now < p.picture.end) {
        return;
    }
    do {
        if (!p.decoder->next(p.picture)) {
            if (!report.decoded || report.last_picture_end != report.duration) {
                throw std::runtime_error("premature end of movie");
            }
            handle->stat = MWE_PLY_STAT_PLAYEND;
            report.ended = true;
            return;
        }
        if (p.picture.start != report.last_picture_end ||
            p.picture.end <= p.picture.start || !p.picture.width ||
            p.picture.width > MOVIE_WIDTH || !p.picture.height ||
            p.picture.height > MOVIE_HEIGHT ||
            p.picture.rgba.size() != p.picture.width * p.picture.height * 4) {
            throw std::runtime_error("invalid decoded picture");
        }
        ++report.decoded;
        report.last_picture_end = p.picture.end;
    } while (p.picture.end <= now);
    *frame = {};
    handle->stat = MWE_PLY_STAT_PLAYING;
    frame->image = p.picture.rgba.data();
    frame->width = int(p.picture.width);
    frame->height = int(p.picture.height);
    frame->time_unit = 90000;
    frame->movie_frame = frame->run_frame = int(p.picture.number);
    frame->movie_time = frame->run_time = int(p.picture.start);
    p.borrowed = true;
    p.converted = false;
}

void MWSFSFX_SetOutBufSize(MwsfdHandle *handle, int pitch, int height)
{
    auto &p = player(handle);
    if (!p.borrowed || pitch != MOVIE_WIDTH * 4 ||
        height != int(p.picture.height)) {
        throw std::runtime_error("movie destination dimensions");
    }
    p.pitch = pitch;
    p.height = height;
}

void mwsfsfx_convert_frame(MwsfdHandle *handle, MwsfdFrmObj *frame,
                           uintptr_t address)
{
    auto &p = player(handle);
    if (!p.borrowed || p.converted || frame->image != p.picture.rgba.data() ||
        int(p.picture.height) != p.height ||
        p.pitch < int(p.picture.width * 4) ||
        !inside_heap(address, p.pitch * p.height)) {
        throw std::runtime_error("invalid movie texture write");
    }
    auto *src = p.picture.rgba.data();
    for (unsigned y = 0; y < p.picture.height; ++y) {
        auto *dst = reinterpret_cast<uint8_t *>(address) + y * p.pitch;
        for (unsigned x = 0; x < p.picture.width; ++x, src += 4, dst += 4) {
            dst[0] = src[2];
            dst[1] = src[1];
            dst[2] = src[0];
            dst[3] = src[3];
        }
    }
    p.converted = true;
    ++report.converted;
}

void mwPlyRelCurFrm(MwsfdHandle *handle)
{
    auto &p = player(handle);
    if (!p.borrowed || !p.converted) {
        throw std::runtime_error("invalid movie frame release");
    }
    p.borrowed = false;
    ++report.released;
}
