#include <cri_adxf.h>
#include <cri_adxt.h>
#include "adx/adxt.h"
#include "adx/wxfic.h"
#include "file/root.h"
#include "file/partition.h"
#include "archive_device.h"
#include "disc_sound.h"
#include "sound_output.h"
#include "stream_buffer.h"
#include "stream_device.h"
#include "app/file_cache.h"
#include "app/session.h"
#include "content/disc.h"
#include "system/main.h"
#include "sound/stream.h"
#include "sound/play.h"
#include <array>
#include <atomic>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

void check_stream_device(int music)
{
    assert(!ngb::stream_buffers_open());
    assert(root_file_cache && root_file_cache->used &&
           cached_archive_count() + 3 == unsigned(root_file_cache->count));

    // Isolated failure after the real route, no outgoing track. Exercise
    // the original retry countdown, re-open and loop with the same member.
    int slot = stream_find_free();
    assert(slot >= 0 && !track_retry_waiting);
    // The library gives up a file whose second read in a row fails.
    unsigned opened = 0;
    std::atomic<bool> failing{true};
    std::vector<uint64_t> failed; // where each failed read began
    ngb::open_streams_with([&](const std::string &path) {
        auto file = ngb::mounted_stream(path);
        assert(file);
        ++opened;
        file->read = [&, read = file->read](uint64_t at, size_t bytes) {
            if (failing) {
                failed.push_back(at);
                throw std::runtime_error("injected failure");
            }
            return read(at, bytes);
        };
        return file;
    });
    track_play_fading_in(75, 1, music, slot, 100);
    for (unsigned i = 0; ADXT_GetStat(streams[slot].player) != ADXT_STAT_ERROR;
         ++i) {
        assert(i < 100000);
        service_audio();
        std::this_thread::yield();
    }
    assert(opened == 1 && failed.size() == 2 && failed[0] == failed[1]);
    failing = false;
    streams_step();
    assert(!streams[slot].player && track_retry_waiting &&
           track_retry_sound == music && !ngb::stream_buffers_open());
    int remaining = track_retry_frames;
    // The game waits 240 updates, and the one that failed counts.
    assert(remaining == 239);
    while (track_retry_frames > 0) {
        int frames = track_retry_frames;
        streams_step();
        assert(frames == track_retry_frames + 1 && track_retry_waiting &&
               !ngb::stream_buffers_open());
    }
    streams_step();
    assert(!track_retry_waiting && ngb::stream_buffers_open() == 1);
    assert(track_retry_stream >= 0 && track_retry_stream < SOUND_STREAMS);
    auto &retried = streams[track_retry_stream];
    assert(retried.player && retried.sound == music && retried.volume == 75);
    for (unsigned i = 0; retried.status != ADXT_STAT_PLAYING; ++i) {
        assert(i < 100000);
        service_audio();
        streams_step();
        std::this_thread::yield();
    }
    assert(opened == 2);
    for (unsigned i = 0; !retried.player->lpcnt; ++i) {
        assert(i < 1000000);
        service_audio();
        std::this_thread::yield();
    }
    streams_step();
    assert(retried.status == ADXT_STAT_PLAYING);
    sound_stop_all();
    assert(!ngb::stream_buffers_open());
    ngb::open_streams_with(nullptr);
    adx_fic_destroy(root_file_cache);
    root_file_cache = nullptr;
    std::printf("Injected read failure, retried after %d further updates and "
                "crossed one loop\n",
                remaining + 1);
}
