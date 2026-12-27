#include "disc_input.h"
#include "archive_device.h"
#include "stream_buffer.h"
#include "disc_picture.h"
#include "observed.h"
#include "content/disc.h"
#include "movie_device.h"
#include "graphics_memory.h"
#include "skips.h"
#include <cri_adxt.h>
#include <cri_mwsfd.h>
#include <d3d8.h>
#include <dsound.h>
#include <winbase.h>
#include "d3d8/state.h"
#include "game/frame.h"
#include "game/mode.h"
#include "game/mode_files.h"
#include "game/play.h"
#include "map/map.h"
#include "input/pad.h"
#include "movie/player.h"
#include "render/draw_queue.h"
#include "save/system_save.h"
#include "sound/stream.h"
#include "sound/channel.h"
#include "system/main.h"
#include "system/task.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <fstream>
#include <array>
#include <algorithm>

extern unsigned read_seed();
extern unsigned next_seed(unsigned seed);
extern int movie_cue_ready;
extern MwsfdSubtitle movie_cue;
extern int movies_ended;
extern unsigned char movie_waiting_first_frame;
extern unsigned int soft_display_filter;
extern bool find_open;
namespace
{
unsigned draws, soft_changes;
unsigned filter;
} // namespace

void note_flicker_filter(unsigned level)
{
    filter = level;
}
void note_luma_filter()
{
    ++soft_changes;
}

// The game names each front speaker twice, and slots of one bin add up. A blank
// after the start the library has passed the volume on too.
static void check_movie_ring()
{
    void *buffer = nullptr;
    adxxb_get_sound_buffer(
        static_cast<ADX_TALK *>(mwPlyGetAdxtHn(movie_player)), &buffer);
    const auto *ring =
        ngb::stream_buffer(static_cast<LPDIRECTSOUNDBUFFER>(buffer));
    assert(ring);
    const int each = ngb::sound::gain(
        ngb::sound::attenuation(ngb::movie_playback().volume * 10));
    const auto &heard = ring->heard();
    assert(each > 0 && heard.left[0] == 2 * each && !heard.left[1] &&
           !heard.right[0] && heard.right[1] == 2 * each);
}
void check_movie_picture()
{
    assert(movie_running);
    assert(D3D__pDevice->vertex_shader_handle == (D3DFVF_XYZRHW | D3DFVF_TEX1));
    assert(D3D__pDevice->textures[0] == &movie_textures[movie_texture_index]);
    assert(movie_quad[1].u > 0 && movie_quad[1].u <= MOVIE_WIDTH);
    assert(movie_quad[2].v > 0 && movie_quad[2].v <= MOVIE_HEIGHT);
    assert(!filter && soft_display_filter);
    assert(!D3D__RenderState[D3DRS_ZENABLE] &&
           !D3D__RenderState[D3DRS_FOGENABLE]);
    assert(D3D__TextureState[0][D3DTSS_ADDRESSU] == D3DTADDRESS_CLAMP);
    assert(D3D__TextureState[0][D3DTSS_ADDRESSV] == D3DTADDRESS_CLAMP);
    ++draws;
    if (ngb::movie_playback().converted > 1) {
        check_movie_ring();
    }
}
// Two pictures need a place each inside the game's own memory.
static void check_movie_places()
{
    auto base = reinterpret_cast<uintptr_t>(system_state.blocks[0].address);
    unsigned size = system_state.blocks[0].size;
    constexpr unsigned bytes = MOVIE_WIDTH * MOVIE_HEIGHT * 4;
    for (auto invalid :
         {base - bytes, base + bytes - 1, base + size - bytes + 1}) {
        try {
            ngb::check_movie_surfaces(base, invalid, bytes);
            assert(false);
        } catch (const std::runtime_error &) {
        }
    }
    ngb::check_movie_surfaces(base + size - bytes, base, bytes);
}

static void check_movie_released()
{
    assert(!movie_running && !movie_player && !find_open);
    for (auto &texture : movie_textures) {
        assert(!(texture.Common & D3DCOMMON_INTREFCOUNT_MASK));
        for (auto *bound : D3D__pDevice->textures) {
            assert(bound != &texture);
        }
    }
}

// What the device has seen so far. The startup movie has been here before.
struct MovieCounts {
    unsigned draws = ::draws, soft_changes = ::soft_changes;
    int ended = movies_ended;
};

// Press Start once, as soon as the game offers it. It does so only for a movie
// that the settings call watched, or as the app does, for any at once.
static void skip_opening_movie()
{
    const auto seen = std::to_array(system_save.movies_seen);
    const auto requested = movie_playing;
    unsigned turns = 0, presses = 0;
    while (movie_playing != MOVIE_NONE) {
        assert(++turns < 500);
        if (movie_running) {
            assert(movie_playing_index >= 0 && movie_playing_index < MOVIES);
            assert(bool(system_save.movies_seen[movie_playing_index]) ==
                   !ngb::skips_unseen);
        }
        XINPUT_GAMEPAD pad{};
        const bool press =
            movie_running && !presses &&
            (pad_notice_allowed_in_play || ngb::skips_unseen);
        if (press) {
            pad.wButtons = XINPUT_GAMEPAD_START;
        }
        device_step(pad);
        if (press) {
            ++presses;
            assert(pads[0].pressed & PAD_START);
        }
    }
    assert(presses == 1 && std::to_array(system_save.movies_seen) == seen);
    check_movie_released();
    const auto &playback = ngb::movie_playback();
    assert(playback.destroyed && !playback.ended && playback.stopped);
    assert(playback.converted && playback.converted < 2940);
    assert(map_state == MAP_STATE_STARTING && task_state(MAP_TASK));
    std::fprintf(stderr,
                 "Watched movie %u stopped on controller input after %u "
                 "pictures\n",
                 requested, unsigned(playback.converted));
}

namespace
{
// Follow a movie from its first turn, which can be the one that asked for it.
class WatchedMovie
{
    using Clock = std::chrono::steady_clock;
    const unsigned requested = movie_playing;
    Clock::time_point progress = Clock::now();
    int last_texture = 0;

  public:
    int index = MOVIE_INDEX_NONE;
    unsigned pictures = 0, cues = 0;

    void observe()
    {
        if (!movie_running) {
            return;
        }
        const auto &playback = ngb::movie_playback();
        if (index == MOVIE_INDEX_NONE) {
            index = movie_playing_index;
            assert(index >= 0 && index < MOVIES);
            assert(!system_save.movies_seen[index]);
            assert(movie_texture_bases[0] && movie_texture_bases[1] &&
                   movie_texture_bases[0] != movie_texture_bases[1]);
            std::fprintf(stderr, "movie %u -> %d channel %d, %llu ticks\n",
                         requested, index, playback.channel, playback.duration);
        }
        assert(index == movie_playing_index && !movie_waiting_first_frame);
        assert(!system_save.movies_seen[index] && tasks[MAP_TASK].wait == 1);
        if (playback.converted != pictures) {
            assert(movie_texture_index != last_texture);
            last_texture = movie_texture_index;
            progress = Clock::now();
            ++pictures;
            assert(pictures == playback.converted);
        }
        if (movie_cue_ready && movie_cue.is_new) {
            ++cues;
        }
    }
    // CTest limits total runtime. Track the actual decoder separately.
    void check_progress() const
    {
        if (Clock::now() - progress > std::chrono::seconds(30)) {
            std::fprintf(stderr,
                         "movie %u stalled after %u pictures, %u cues\n",
                         requested, pictures, cues);
            std::abort();
        }
    }
};
} // namespace

static void watch_opening_movie(const MovieCounts &before)
{
    const auto requested = movie_playing;
    WatchedMovie watched;
    watched.observe();
    while (movie_playing != MOVIE_NONE) {
        watched.check_progress();
        assert(game_mode == MODE_PLAY && task_state(MAP_TASK));
        const bool shown = movie_running;
        unsigned seed = shown ? read_seed() : 0;
        device_step({});
        if (shown) {
            // A movie's turn starts on the second field. The SDK starts its
            // count of blanks so that this one is even.
            const auto &gpu = D3D__pDevice->gpu;
            assert(gpu.field && gpu.vblank_count % 2 == 0);
            // Until its last turn a frame draws one random number, and play's
            // own step three, for watched_totals_check. Nothing else draws.
            for (int i = 0; i < 4; ++i) {
                seed = next_seed(seed);
            }
            assert(!movie_running || read_seed() == seed);
        }
        watched.observe();
    }
    const int index = watched.index;
    const unsigned pictures = watched.pictures, cues = watched.cues;
    const unsigned drawn = draws - before.draws;
    const auto &playback = ngb::movie_playback();
    assert(index != MOVIE_INDEX_NONE && system_save.movies_seen[index]);
    check_movie_released();
    assert(movies_ended == before.ended + 1 &&
           movie_playing_index == MOVIE_INDEX_NONE);
    assert(playback.destroyed && playback.ended && !playback.stopped);
    assert(playback.released == playback.decoded &&
           playback.converted == playback.released &&
           playback.converted == pictures);
    assert(playback.duration == playback.last_picture_end);
    assert(soft_changes == before.soft_changes + 2 && filter == 5 &&
           !soft_display_filter);
    std::printf(
        "movie %u -> %d, %u pictures, %u draws, %u new cues, map %u starting\n",
        requested, index, pictures, drawn, cues, map_current);
    // The last turn draws the last picture again before the movie ends.
    assert(cues == 67 && drawn == 2941 && pictures == 2940);
    assert(map_state == MAP_STATE_STARTING && task_state(MAP_TASK));
}

void check_opening_movie()
{
    const MovieCounts before;
    check_movie_places();
    // map_change asks for it on its first turn.
    for (unsigned turn = 0; movie_playing == MOVIE_NONE; ++turn) {
        assert(turn < 60);
        device_step({});
    }
    if (entry_seen) {
        skip_opening_movie();
    } else {
        watch_opening_movie(before);
    }
}
