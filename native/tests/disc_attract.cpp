// Leave the title alone until its demos have all played and the first one
// starts again. Then press Start in each, and once more on the title.
#include "disc_input.h"
#include "disc_picture.h"
#include <d3d8.h>
#include "file/partition.h"
#include "file/read.h"
#include "game/mode.h"
#include "game/world.h"
#include "map/map.h"
#include "math/matrix_stack.h"
#include "menu/banner.h"
#include "movie/player.h"
#include "render/vertex_draw.h"
#include "scene/scene.h"
#include "map/load.h"
#include "screen/ripple.h"
#include "screen/screen.h"
#include "system/task.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

// The records of src/game/attract.cpp, which has no header.
struct AttractTurn {
    unsigned char kind, pad_1;
    unsigned short value;
};
struct AttractDemoBanner {
    int scene, kind;
};
struct AttractState {
    int steps;
    unsigned char done, next_asked, kind, index;
};
extern AttractTurn attract_turns[18];
extern AttractDemoBanner attract_demo_banners[5];
extern AttractState attract_state;
extern int attract_title_plain;
extern unsigned char attract_restarted;
extern unsigned int title_screen_rise_steps;
extern unsigned int title_screen_enter_steps;

namespace
{
enum TurnKind { title_turn = 2, title_wait_turn, demo_turn, jump_turn };
constexpr int title_banner = 5;
// Every demo lasts past the first of these, and the third shows its glow then.
constexpr unsigned picture_clock = 600, start_clock = 120;

int turn_after(int index)
{
    const auto &next = attract_turns[index + 1];
    return next.kind == jump_turn ? next.value : index + 1;
}

// Take one game frame. The install before the loop, a movie and every turn end
// within this many. Before its first step a turn waits for files, a title
// waits for its map and the menus wait for theirs. Reads finish in their own
// time, so only a clock bounds those.
void step(WORD buttons = 0)
{
    using Clock = std::chrono::steady_clock;
    static auto moved = Clock::now();
    static unsigned frames;
    const int index = attract_state.index;
    XINPUT_GAMEPAD pad{};
    pad.wButtons = buttons;
    device_step(pad);
    frames = !attract_restarted || movie_running ? frames + 1 : 0;
    if (frames || attract_state.index != index ||
        (game_mode == MODE_ATTRACT && attract_state.steps &&
         attract_state.kind != title_turn)) {
        moved = Clock::now();
    }
    if (frames > 12000 || attract_state.steps > 12000 ||
        Clock::now() - moved > std::chrono::seconds(120)) {
        std::fprintf(stderr,
                     "Attract: stuck in turn %d, kind %d step %d, mode %d, "
                     "scene %d clock %u, title %d\n",
                     attract_state.index, attract_state.kind,
                     attract_state.steps, game_mode, scene_current, scene_clock,
                     menu_banner.title.mode);
        std::abort();
    }
}

// Sit through the title until a demo's scene plays, and return its turn. The
// source leaves out a demo whose scene has not loaded by the time it starts.
int wait_for_demo()
{
    while (attract_state.kind != demo_turn) {
        const int index = attract_state.index;
        step();
        assert(game_mode != MODE_MENU_FADE && scene_current == SCENE_NONE);
        assert(attract_state.index == index ||
               attract_state.index == turn_after(index));
    }
    const int turn = attract_state.index;
    const auto scene = attract_turns[turn].value;
    // The title already stands in front of the map the scene starts from.
    assert(map_current == scene_map(scene));
    while (scene_current != scene) {
        step();
        if (attract_state.index != turn) {
            std::fprintf(stderr,
                         "Attract: scene %d of turn %d was left out, its files "
                         "had not loaded when the title's wait ended\n",
                         scene, turn);
            std::abort();
        }
    }
    assert(!attract_title_plain && menu_banner.title.demo_started);
    return turn;
}

// Only strips that stand in the world count. The banner alone is no demo.
void keep_picture(std::vector<Picture> &pictures, const std::string &name)
{
    const auto &frame = latest_picture();
    std::vector<size_t> world;
    for (size_t i = 0; i < frame.draws().size(); ++i) {
        if (!frame.draws()[i].state.screen) {
            world.push_back(i);
        }
    }
    assert(!world.empty());
    pictures.push_back({scene_clock, frame, std::move(world), name.c_str(),
                        false, 0, latest_shadows()});
}

// The pictures must hold the part a shadow volume hides in the first demo and
// the glow of the third, so that Metal draws the state of each. Each demo fills
// the focus unit's shadow buffer, and only the fourth a stage's as well.
void check_states(const std::vector<Picture> &pictures)
{
    using namespace ngb::frame;
    constexpr size_t stage_demo = 3;
    unsigned tested = 0, glows = 0;
    for (size_t i = 0; i < pictures.size(); ++i) {
        const auto &picture = pictures[i];
        auto filled = [&](std::string_view name) {
            return std::ranges::count_if(picture.shadows, [&](const auto &s) {
                return s.name == name && !s.pass->draws().empty();
            });
        };
        assert(filled("focus") == 1 && filled("casters") == (i == stage_demo));
        for (const auto &draw : picture.frame.draws()) {
            const auto &state = draw.state;
            tested += state.stencil == Stencil::equal_zero_all;
            glows += state.stage_count &&
                     state.stages[0].rgb == Combine::texture_factor;
        }
    }
    assert(tested && glows);
}

// Watch the demo to its own end, then look at what the source puts up.
void watch_demo(int turn, std::vector<Picture> &pictures,
                const std::string &name)
{
    const auto scene = attract_turns[turn].value;
    const auto shadow = stage_shadow();
    unsigned clock = 0;
    while (scene_current == scene) {
        assert(attract_state.index == turn && scene_clock >= clock);
        if (stream_pictures && clock < picture_clock &&
            scene_clock >= picture_clock) {
            keep_picture(pictures, name);
        }
        clock = scene_clock;
        step();
    }
    while (attract_state.index == turn) {
        step();
    }
    assert(clock > picture_clock && !scene_skipped &&
           scene_current == SCENE_NONE && game_mode == MODE_ATTRACT &&
           attract_state.index == turn_after(turn));
    const auto &title = menu_banner.title;
    const auto *banner = std::find_if(
        std::begin(attract_demo_banners), std::end(attract_demo_banners),
        [&](const auto &row) { return row.scene == scene; });
    assert(banner != std::end(attract_demo_banners));
    if (banner->kind == title_banner) {
        assert(title.mode == TITLE_SHOWN && attract_title_plain);
    } else {
        assert(title.mode == TITLE_SCRIPT && title.kind == banner->kind &&
               !attract_title_plain);
    }
    const auto [casters, receivers] = stage_shadow();
    std::fprintf(stderr,
                 "Demo of scene %d played to clock %u, banner %d, stage shadow "
                 "of %u strips on %u\n",
                 scene, clock, banner->kind, casters - shadow.casters,
                 receivers - shadow.receivers);
    // Only a stage that lists casters fills that buffer, and it falls on some.
    assert((casters > shadow.casters) == (receivers > shadow.receivers));
}

// A synthetic ripple over the screen. No demo has one of the game's own. The
// game writes into the vertices of a ripple that it draws, and release_game has
// to take them back like that.
void start_ripple()
{
    screen_ripples[0].matrix = matrix_base;
    screen_ripples[0].steps_left = RIPPLE_SHORT_STEPS;
}
bool ripple_drawn()
{
    const auto &ripple = screen_ripples[0];
    return std::memcmp(vertex_buffer_data(ripple.buffers[ripple.buffer]),
                       ripple_strip_vertices, sizeof ripple_strip_vertices);
}

// Start closes the scene and shows the plain title, over the next one's map.
void start_in_demo(int turn)
{
    const auto scene = attract_turns[turn].value;
    while (scene_clock < start_clock) {
        step();
        assert(scene_current == scene);
    }
    step(XINPUT_GAMEPAD_START);
    int next = turn_after(turn);
    while (attract_turns[next].kind != title_turn) {
        next = turn_after(next);
    }
    assert(game_mode == MODE_ATTRACT && attract_state.index == next &&
           attract_state.kind == title_turn);
    assert(scene_current == SCENE_NONE && scene_pending == SCENE_NONE &&
           !task_state(SCENE_TASK));
    assert(menu_banner.title.mode == TITLE_SHOWN && attract_title_plain &&
           (screen_flags & SCREEN_DISSOLVING));
    std::fprintf(stderr, "Start at clock %u of scene %d, title in turn %d\n",
                 start_clock, scene, next);
}

// While the title waits, the first demo's files load, and most of their
// archives are new to the game. Press Start in a turn that a read spends on the
// table of one. The game closes the demo and gives its memory back, so that
// read must not begin after all.
void start_in_wait()
{
    // The title takes no button before it has come in.
    const auto entering = [] {
        const auto &title = menu_banner.title;
        return title.mode == TITLE_ENTERING &&
               title.steps < title_screen_rise_steps + title_screen_enter_steps;
    };
    unsigned turns = 0;
    while (attract_state.kind != title_wait_turn || entering() ||
           partitions_load_status == PARTITIONS_LOAD_IDLE ||
           (screen_flags & SCREEN_DISSOLVING)) {
        step();
        turns += attract_state.kind == title_wait_turn;
    }
    assert(turns && attract_title_plain && task_state(READ_TASK));
    step(XINPUT_GAMEPAD_START);
    assert(game_mode == MODE_MENU_FADE && !task_state(READ_TASK));
    // The menus ask for files of their own some turns later.
    for (unsigned left = 0; left < 8; ++left) {
        assert(!read_queue_status(FILE_KEY_NONE));
        assert(std::ranges::none_of(archive_reads,
                                    [](auto *read) { return read; }));
        step();
    }
    while (game_mode != MODE_MAIN_MENU || !task_state(TASK_MENUS)) {
        step();
    }
    std::printf("Start in turn %u of the title's wait ended the demo's read "
                "before it began, then the main menu\n",
                turns);
}
} // namespace

bool attract_start_in_wait;

void check_attract()
{
    if (attract_start_in_wait) {
        start_in_wait();
        return;
    }
    const auto demos = size_t(
        std::count_if(std::begin(attract_turns), std::end(attract_turns),
                      [](const auto &row) { return row.kind == demo_turn; }));
    std::vector<int> played;
    std::vector<std::string> names(demos);
    std::vector<Picture> pictures;
    for (int turn = wait_for_demo(); played.empty() || turn != played.front();
         turn = wait_for_demo()) {
        assert(played.size() < demos);
        auto &name = names[played.size()];
        name = "demo-" + std::to_string(attract_turns[turn].value);
        played.push_back(turn);
        watch_demo(turn, pictures, name);
    }
    assert(played.size() == demos && stage_shadow().casters);
    for (size_t i = 0; i < demos; ++i) {
        const int turn = i ? wait_for_demo() : played.front();
        assert(turn == played[i]);
        if (!i) {
            assert(!ripple_drawn());
            start_ripple();
        }
        start_in_demo(turn);
        assert(ripple_drawn());
    }
    // The same button opens the menus once the title has come back.
    while (attract_state.kind != title_wait_turn ||
           (screen_flags & SCREEN_DISSOLVING)) {
        step();
        assert(game_mode == MODE_ATTRACT);
    }
    step(XINPUT_GAMEPAD_START);
    assert(game_mode == MODE_MENU_FADE &&
           menu_banner.title.mode == TITLE_LEAVING);
    while (game_mode != MODE_MAIN_MENU || !task_state(TASK_MENUS)) {
        step();
    }
    assert(pictures.size() == (stream_pictures ? demos : 0));
    if (stream_pictures) {
        check_states(pictures);
    }
    if (picture_path) {
        render_pictures(pictures, picture_path, NGB_SHADER_DIRECTORY);
    }
    std::printf("%zu demos in the source's order and round to the first, Start "
                "back to the title from each, then the main menu\n",
                demos);
}
