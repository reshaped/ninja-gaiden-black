// The way through the link when the next map cannot be read.
//
// The source makes a read that fails on the utility drive again, from the disc.
// The change then goes on. A read that fails on the disc shows the notice of a
// bad disc from inside the read task and never returns, so that no other task
// takes another turn. A read that is only late has to hold the change up for as
// long as it takes, and no longer.
//
// One start is the save of make_link_start. The controller brings the player to
// the bucket, and the read fails in the preload. The events of these two maps
// only follow a link that has been loaded before. In the save of
// make_change_start the one that follows it waits from the first turn, and
// nothing has asked for the map. So the change itself has to load it, under its
// cover.
#include "disc_link.h"
#include "archive_device.h"
#include "disc_picture.h"
#include "character/state.h"
#include "file/directory.h"
#include "file/loaded.h"
#include "file/read.h"
#include "game/play.h"
#include "input/pad.h"
#include "map/file.h"
#include "map/frame.h"
#include "map/link.h"
#include "map/map.h"
#include "map/play.h"
#include "map/stream.h"
#include "map/suspend.h"
#include "save/saved_game.h"
#include "stage/stage.h"
#include "system/disc_error.h"
#include "system/task.h"

#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string_view>
#include <vector>

extern int tasks_step_count;

namespace
{
using namespace link_test;
using Clock = std::chrono::steady_clock;

// The first file of this kind that the next map needs from this drive.
struct Fault {
    FileKind kind{};
    bool copy = false; // on the utility drive
    ngb::DriveAnswer answer = ngb::DriveAnswer::data;
} fault;

struct Faulted {
    int file = -1;
    Clock::time_point asked;
    unsigned again = 0; // times that the game asked the disc for it afterwards
    double waited() const // seconds since the request
    {
        return std::chrono::duration<double>(Clock::now() - asked).count();
    }
} faulted;

ngb::DriveAnswer answer_drive(int file, const char *archive)
{
    const bool copy = archive[0] == 'Z' || archive[0] == 'z';
    if (faulted.file >= 0) {
        faulted.again += file == faulted.file && !copy;
        return ngb::DriveAnswer::data;
    }
    const bool next =
        map_current == down.to || map_preload_step != MAP_PRELOAD_STEP_TAKE;
    if (!next || copy != fault.copy || file_kind(short(file)) != fault.kind) {
        return ngb::DriveAnswer::data;
    }
    faulted = {file, Clock::now()};
    std::printf("The read of file %d from %s %s, map %u, preload step %u\n",
                file, archive,
                fault.answer == ngb::DriveAnswer::error ? "fails" : "is late",
                map_current, map_preload_step);
    return fault.answer;
}

// Whether the fault ends the session.
bool prepare_fault()
{
    const std::string_view file = link_arguments[0], answer = link_arguments[1];
    if (file == "nothing") {
        return false;
    }
    assert(file == "copy" || file == "map" || file == "stage");
    assert(answer == "error" || answer == "late");
    fault.kind = file == "map" ? FILE_MAP : FILE_MODEL;
    fault.copy = file == "copy";
    fault.answer =
        answer == "error" ? ngb::DriveAnswer::error : ngb::DriveAnswer::late;
    ngb::test_drive(answer_drive);
    return !fault.copy && fault.answer == ngb::DriveAnswer::error;
}

// The player is through in spite of the fault. Only a read that failed was made
// again, and nothing took a late one for a failure.
void check_repaired()
{
    if (fault.answer == ngb::DriveAnswer::data) {
        return;
    }
    const bool late = fault.answer == ngb::DriveAnswer::late;
    assert(faulted.file >= 0 && faulted.again == (late ? 0U : 1U));
    assert(!late || faulted.waited() > ngb::late_read.count());
    std::printf("SYNTHETIC: the change went on after the %s read\n",
                late ? "late" : "failed");
}

// The notice shows its pictures from inside the read task.
bool notice_shown()
{
    return task_current == READ_TASK && disc_error_texture;
}

// The game's memory that any turn of play would change.
std::vector<std::byte> world()
{
    std::vector<std::byte> bytes;
    const auto add = [&](const auto &object) {
        const auto *at = reinterpret_cast<const std::byte *>(&object);
        bytes.insert(bytes.end(), at, at + sizeof(object));
    };
    add(units);
    add(character_infos);
    add(character_states);
    add(events);
    add(stages);
    add(saved_game);
    add(map_sections);
    add(map_frame_maps);
    add(map_frame_current);
    add(map_current);
    add(map_state);
    add(followed_link);
    add(play_hold);
    add(tasks_step_count);
    add(system_state.frame_count);
    const unsigned seed = read_seed();
    add(seed);
    return bytes;
}

// The notice goes on for as long as anybody looks at it, whatever they press.
void check_notice()
{
    assert(faulted.file >= 0 && !faulted.again);
    const double waited = faulted.waited();
    const auto held = world();
    constexpr int pictures = 300;
    for (int i = 0; i < pictures; ++i) {
        XINPUT_GAMEPAD sample{};
        if (i % 4 == 1) {
            sample = button(unsigned(i / 4) % 8);
        } else if (i % 4 == 3) {
            sample.wButtons = XINPUT_GAMEPAD_START;
            sample.sThumbLY = 32767;
        }
        const int blanks = system_state.vertical_blanks;
        device_step(sample);
        assert(system_state.vertical_blanks == blanks + 1);
        assert(notice_shown() && world() == held);
        assert(i % 4 != 3 || pads[0].pressed & PAD_START);
    }
    std::printf("SYNTHETIC notice\tseconds=%.1f\tpictures=%d\n", waited,
                pictures);
    if (picture_device()) {
        constexpr unsigned width = 720, height = 480;
        const auto pixels =
            frame_pixels(latest_picture(), NGB_SHADER_DIRECTORY);
        assert(pixels.size() == size_t(width) * height * 4);
        unsigned text = 0, outside = 0;
        for (unsigned i = 0; i < width * height; ++i) {
            // The source draws the text in two lines across the middle.
            const unsigned x = i % width, y = i / width;
            const bool inside = x >= 103 && x < 617 && y >= 207 && y < 273;
            const bool lit = pixels[4 * i] > 128;
            text += inside && lit;
            outside += !inside && lit;
        }
        std::printf("The picture has %u bright pixels in the text and %u "
                    "elsewhere\n",
                    text, outside);
        assert(text > 2000 && !outside);
    }
    ngb::test_drive({});
}
} // namespace

void check_link_fault()
{
    const bool ends = prepare_fault();
    load_game();
    reach_well();
    if (!ends) {
        check_control(down, ride(down));
        check_repaired();
        return;
    }
    const auto before = kept();
    const auto left = player.stage;
    const auto frame = map_frame_current;
    use_bucket();
    stream_pictures = true;
    const Wait wait("notice");
    unsigned turns = 0;
    for (; !notice_shown(); ++turns) {
        const auto seed = read_seed();
        const auto time = saved_game.play_time;
        wait.turn({});
        // The old map plays on until the notice, and is whole behind it.
        draws_between(seed, read_seed());
        check_quiet();
        assert(kept() == before && saved_game.play_time == time + 1);
        assert(map_current == down.from && map_frame_current == frame &&
               map_frame_maps[frame] == down.from &&
               map_state == MAP_STATE_RUNNING && !followed_link.active);
        assert(player.stage == left && stages[stage_find(left)].used &&
               !player_control && events[down.follow].state != EVENT_SPENT);
    }
    std::printf("SYNTHETIC: map %u ran %u turns after X\n", down.from, turns);
    check_notice();
    stream_pictures = false;
}

void check_change_fault()
{
    const bool ends = prepare_fault();
    load_save();
    const auto before = kept();
    const auto frame = map_frame_current;
    assert(map_current == down.from);
    stream_pictures = true;
    const Wait wait("next map");
    unsigned old = 0, loading = 0;
    for (;;) {
        const auto seed = read_seed();
        wait.turn({});
        const bool notice = notice_shown();
        const auto draws = draws_between(seed, read_seed());
        assert(kept() == before && map_frame_maps[frame] == down.from);
        if (map_current == down.from) {
            // This map loads and starts, and its first events follow the link.
            assert(!notice && map_frame_current == frame);
            ++old;
            continue;
        }
        assert(map_current == down.to && map_frame_current != frame);
        ++loading;
        if (play_hold == PLAY_TASKS_RUNNING) {
            assert(!notice && !ends && loading > 1);
            check_quiet();
            check_change(down, draws);
            break;
        }
        // Nobody plays a map that is only half there.
        assert(play_hold == PLAY_TASKS_HELD && !play_step_ran &&
               load_cover_active && map_state == MAP_STATE_STARTED);
        if (notice) {
            assert(ends);
            break;
        }
    }
    std::printf("SYNTHETIC: map %u was there %u turns, and map %u loaded %u "
                "turns under its cover\n",
                down.from, old, down.to, loading);
    if (ends) {
        check_notice();
        stream_pictures = false;
        return;
    }
    stream_pictures = false;
    unsigned after = 0;
    unsigned short idle = MOVE_NONE;
    for (; !player_control; ++after) {
        idle = player.move;
        wait.turn(after >= 90 ? toward(down.x, down.z) : XINPUT_GAMEPAD{});
        check_quiet();
        assert(kept() == before && map_current == down.to);
    }
    assert(after == 180);
    check_control(down, idle);
    check_repaired();
}
