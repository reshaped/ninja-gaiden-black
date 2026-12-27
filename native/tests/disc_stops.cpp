// Force the stops that need a mounted disc or the picture, in a process of its
// own. check_stops.py reads the report from outside. The game has booted and
// shows its title, and the file read is real. The refused draw, the refused
// picture, the failed check, the lost unit and the empty event are synthetic,
// and so is the task that makes them in the slot of the game's own draw_task.
#include "disc_files.h"
#include "disc_input.h"
#include "held_tasks.h"
#include "content/disc.h"
#include "event/event.h"
#include "file/block.h"
#include "file/directory.h"
#include "file/load.h"
#include "file/partition.h"
#include "file/read.h"
#include "frame/frame.h"
#include "menu/banner.h"
#include "movie/player.h"
#include "mac/window.h"
#include "profile.h"
#include "profile_storage.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "render/state_cache.h"
#include "source_frame.h"
#include "system/main.h"
#include "system/task.h"
#include "unit/unit.h"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string_view>
#include <vector>

extern void observe_synthetic_turn();

namespace
{
// Keep each step on the stack in an optimized build.
#define STEP __attribute__((noinline, disable_tail_calls))

// Read one file as the game does. Its bytes are only compared.
void read_file(const ngb::content::Disc &disc)
{
    const auto scripts = DiscTables(disc).scene_script_files;
    const auto id =
        *std::find_if(scripts.begin(), scripts.end(),
                      [](auto file) { return file != FILE_KEY_NONE; });
    std::vector<std::byte> bytes(file_block_size(id));
    assert(read_queue_add(bytes.data(), id));
    const auto start = std::chrono::steady_clock::now();
    while (read_queue_status(id)) {
        assert(std::chrono::steady_clock::now() - start <
               std::chrono::seconds(30));
        device_step({});
    }
    const auto expected = disc_file(disc, id);
    assert(std::equal(expected.begin(), expected.end(), bytes.begin()));
    std::printf("Read file %u\n", id);
}

STEP void draw_unknown_blend()
{
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 1);
    render_state_set_cached_inline(D3DRS_SRCBLEND, D3DBLEND_ZERO);
    render_state_set_cached_inline(D3DRS_DESTBLEND, D3DBLEND_ZERO);
    ngb::frame::State draw;
    ngb::source_blend(draw);
}

STEP void fail_device()
{
    assert(D3D__pDevice->put == nullptr);
}

// A picture that takes an image of the frame around it, and there is none.
STEP void submit_unknown_picture()
{
    ngb::frame::Builder picture(640, 480);
    picture.outer(1);
    ngb::mac::Window::unshown(NGB_SHADER_DIRECTORY)
        .submit(std::make_shared<ngb::frame::Frame>(picture.finish()), 1);
    for (;;) {
        task_leave(1);
    }
}

// A file that no archive holds. The game asks for it until it opens.
STEP void ask_outside_archives()
{
    static int buffer;
    archive_file_request("none", &buffer, -1, 0);
}

// The two wrong results that a synthetic start looks for after each turn.
STEP void lose_unit()
{
    for (auto &unit : units) {
        unit.family = UNIT_NO_FAMILY;
    }
    units[3].family = UNIT_OBJECT;
    units[3].kind = 5;
    observe_synthetic_turn();
    units[3].velocity[1] = NAN;
    observe_synthetic_turn();
}

STEP void run_empty_event()
{
    // The first event has no actions, so the game's scan finds the second's.
    static unsigned words[] = {EVENT_CONDITIONS,  EVENT_END,
                               EVENT_CONDITIONS,  EVENT_ACTIONS,
                               EVENT_GROUP_UNRUN, EVENT_END};
    for (auto &unit : units) {
        unit.family = UNIT_NO_FAMILY;
    }
    events[7].offset = 4;
    events[7].conditions = words + 1;
    events[7].actions = words + 4;
    observe_synthetic_turn();
    events[7].state = EVENT_TESTING;
    observe_synthetic_turn();
}

// A run that stops leaves models in use, and their pool aborts over that.
struct Models {
    ~Models()
    {
        std::fputs("The models were taken down\n", stderr);
        std::abort();
    }
};

STEP void check_picture()
{
    Models models;
    draw_unknown_blend();
}
} // namespace

// Skip the startup movie and wait for the end of the title's entrance, once its
// map is there.
void wait_title()
{
    const auto start = std::chrono::steady_clock::now();
    XINPUT_GAMEPAD pad{};
    do {
        assert(std::chrono::steady_clock::now() - start <
               std::chrono::seconds(30));
        pad.bAnalogButtons[1] = movie_running ? 255 : 0; // B
        device_step(pad);
    } while (menu_banner.title.mode != TITLE_ENTERING ||
             menu_banner.title.steps <
                 title_screen_rise_steps + title_screen_enter_steps ||
             load_queue_busy() || task_state(READ_TASK));
}

void force_disc_stop(const ngb::content::Disc &disc, std::string_view kind)
{
    TemporaryProfile folder;
    ngb::Profile profile(folder.path.c_str());
    std::printf("Profile folder %s\n", folder.path.parent_path().c_str());
    connect_display();
    boot_game();
    wait_title();
    // The title still installs archives. Hold that, so that the last thing the
    // game asks of a device is the test's read.
    const OnlyTasks drawing{DRAW_TASK};
    read_file(disc);
    // A task stops in the next turn, and the test itself after this one.
    std::printf("Stop at turn %d\n",
                system_state.frame_count + (kind != "check"));
    if (kind == "check") {
        check_picture();
    }
    task_end(DRAW_TASK);
    if (kind == "window") {
        // The game goes on beside the window's queue.
        task_start(DRAW_TASK, submit_unknown_picture);
        const auto forced = std::chrono::steady_clock::now();
        while (std::chrono::steady_clock::now() - forced <
               std::chrono::seconds(10)) {
            device_step({});
        }
        std::puts("The game ran on");
        return;
    }
    const auto stopping = kind == "picture"  ? draw_unknown_blend
                          : kind == "device" ? fail_device
                          : kind == "unit"   ? lose_unit
                          : kind == "event"  ? run_empty_event
                          : kind == "file"   ? ask_outside_archives
                                             : nullptr;
    assert(stopping);
    task_start(DRAW_TASK, stopping);
    device_step({});
    std::puts("The game ran on");
}
