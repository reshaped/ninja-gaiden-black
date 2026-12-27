// Hold Start and Back until the game restarts itself, then reach the main menu
// again through the title.
#include "disc_files.h"
#include "disc_input.h"
#include "disc_read.h"
#include "content/disc.h"
#include "network_device.h"
#include "mac/pads.h"
#include "file/loaded.h"
#include "game/boot.h"
#include "game/mode.h"
#include "game/mode_files.h"
#include "game/screens.h"
#include "menu/banner.h"
#include "movie/movie.h"
#include "screen/screen.h"
#include "system/task.h"
#include "ui/image_bank.h"
#include <bit>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>

extern unsigned int title_screen_rise_steps;
extern unsigned int title_screen_enter_steps;

namespace
{
// Reads finish in their own time, so only a clock can bound these waits.
template <class Done> unsigned step_until(const char *what, Done done)
{
    using Clock = std::chrono::steady_clock;
    const auto began = Clock::now();
    unsigned turns = 0;
    for (; !done(); ++turns) {
        if (Clock::now() - began > std::chrono::seconds(120)) {
            std::fprintf(stderr,
                         "Restart: no %s, mode %d, files %d, title %d\n", what,
                         game_mode, mode_files_state, menu_banner.title.mode);
            std::abort();
        }
        device_step({});
    }
    return turns;
}
} // namespace

void spoil_image_bank()
{
    assert(image_banks[0].loaded);
    *static_cast<unsigned char *>(image_banks[0].data) ^= 0xff;
}

void check_soft_reset()
{
    const int from = game_mode;
    ngb::mac::Keys keys{};
    keys[36] = keys[48] = true; // Return and Tab
    const auto both =
        std::bit_cast<XINPUT_GAMEPAD>(ngb::mac::keyboard_sample(keys));
    spoil_image_bank();
    unsigned held = 0;
    while (!game_restarting) {
        assert(++held < 40 && game_mode != MODE_ATTRACT);
        device_step(both);
    }
    check_restarted(from, held);
}

// The spoiled byte of image bank 0 must load again, and the title must lead
// back to the main menu.
void check_restarted(int from, unsigned held)
{
    // The game saves its settings before it changes the mode.
    const auto loading = step_until("restart", [] { return !game_restarting; });
    assert(game_mode == MODE_ATTRACT);
    assert(!task_state(TASK_MENUS)); // The title's own map task runs by now.
    assert(movie_playing == MOVIE_NONE);
    assert(ngb::take_network_calls() == 5);

    // The range between the heap's ends was unloaded, or the spoiled byte would
    // still be there.
    const auto &place = loaded_files[LOADED_IMAGE_BANK_0];
    assert(FileAddress(place.data) >> 32 && image_banks[0].loaded &&
           image_banks[0].file == place.data);
    const auto file = disc_file(*mounted_disc, IMAGE_BANK_0_FILE);
    const size_t data = uintptr_t(image_banks[0].data) - uintptr_t(place.data);
    assert(file.size() > data &&
           !std::memcmp(image_banks[0].data, file.data() + data,
                        file.size() - data));

    const auto title = step_until("title", [] {
        return game_mode == MODE_ATTRACT &&
               menu_banner.title.mode == TITLE_ENTERING &&
               menu_banner.title.steps >=
                   title_screen_rise_steps + title_screen_enter_steps &&
               !(screen_flags & SCREEN_DISSOLVING);
    });
    XINPUT_GAMEPAD press{};
    press.wButtons = XINPUT_GAMEPAD_START;
    device_step(press);
    assert(menu_banner.title.mode == TITLE_LEAVING);
    step_until("main menu", [] {
        return game_mode == MODE_MAIN_MENU && task_state(TASK_MENUS);
    });
    for (int i = 0; i < 35; ++i) {
        device_step({});
    }
    std::printf("Restarted from mode %d after %u held turns, %u to load and %u "
                "to the title\n",
                from, held, loading, title);
}
