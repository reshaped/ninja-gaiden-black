#include "disc_starts.h"
#include "disc_input.h"
#include "disc_link.h"
#include "observed.h"
#include "file/install.h"
#include "file/rows.h"
#include "game/mode.h"
#include "game/play.h"
#include "input/pad.h"
#include "map/ids.h"
#include "map/map.h"
#include "menu/install_screen.h"
#include "stage/stage.h"
#include "system/task.h"
#include "save/saved_game.h"
#include "ui/chapter_screen.h"
#include <cassert>
#include <chrono>
#include <cstdio>

extern int install_ready_step;
extern void run_synthetic_start();

namespace
{
Synthetic declared;

// Go on until done, and press Start on each turn that press asks for.
template <class Done, class Press> void step_until(Done done, Press press)
{
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    bool down = false;
    while (!done()) {
        assert(Clock::now() - start < std::chrono::minutes(5));
        down = !down && press();
        XINPUT_GAMEPAD pad{};
        pad.wButtons = down ? XINPUT_GAMEPAD_START : 0;
        device_step(pad);
    }
}

bool at_prompt()
{
    return chapter_screen_state == CHAPTER_SCREEN_WAITING &&
           chapter_screen_prompt_step && pad_notice_allowed_in_play;
}

// The install screen comes back while an archive of the chapter is missing.
bool installed()
{
    return install_screen_state == INSTALL_SCREEN_PROMPT && install_ready_step;
}
} // namespace

const SyntheticStarts *synthetic_starts;

void declare_synthetic(Synthetic writes)
{
    assert(declared == Synthetic::None);
    declared = writes;
}

void require_synthetic(Synthetic write)
{
    if (write != declared) {
        throw UndeclaredWrite("a synthetic write in a run without its option");
    }
}

void check_writes_refused()
{
    struct Writer {
        Synthetic write;
        void (*run)();
    };
    constexpr Writer writers[] = {
        {Synthetic::Difficulty, write_synthetic_difficulty},
        {Synthetic::Start, [] { write_start(MAP_SUIRO_00, STAGE_ID_NONE); }},
        {Synthetic::Start, [] { start_again(MAP_SUIRO_00, STAGE_ID_NONE); }},
        {Synthetic::Start, run_synthetic_start},
        {Synthetic::Story, link_test::end_chapter},
        {Synthetic::Story, [] { link_test::save_here(); }},
    };
    const auto map = map_next, stage = map_next_stage;
    const auto difficulty = saved_game.difficulty;
    const int turn = system_state.frame_count;
    for (const auto &writer : writers) {
        if (writer.write == declared) {
            continue;
        }
        bool refused = false;
        try {
            writer.run();
        } catch (const UndeclaredWrite &) {
            refused = true;
        }
        assert(refused);
    }
    assert(map_next == map && map_next_stage == stage && !play_end &&
           saved_game.difficulty == difficulty &&
           system_state.frame_count == turn);
}

// Synthetic. No menu offers difficulty 0. The game takes it only from the offer
// that follows three defeats, and then goes on from a save. Write it once, on
// the turn between the menus and New Game's own step, which loads its files.
void write_synthetic_difficulty()
{
    require_synthetic(Synthetic::Difficulty);
    assert(game_mode == MODE_NEW_GAME && game_mode_before != MODE_NEW_GAME &&
           saved_game.difficulty == new_game_difficulty &&
           *synthetic_difficulty != new_game_difficulty);
    std::printf("SYNTHETIC: difficulty %d for the %d that New Game chose\n",
                *synthetic_difficulty, saved_game.difficulty);
    saved_game.difficulty = *synthetic_difficulty;
}

void write_start(unsigned short map, unsigned short stage)
{
    require_synthetic(Synthetic::Start);
    assert(game_mode == MODE_PLAY && tasks[MAP_TASK].function == map_task &&
           task_state(play_tasks[0].task) && map_state == MAP_STATE_NONE &&
           map_current == MAP_NONE);
    assert(map_next == MAP_YASIKI_00 && map_next_stage == STAGE_ID_NONE);
    if (stage == STAGE_ID_NONE) {
        std::printf("SYNTHETIC: play starts on map %u\n", map);
    } else {
        std::printf("SYNTHETIC: play starts on map %u, stage %u\n", map, stage);
    }
    map_next = map;
    map_next_stage = stage;
}

void start_again(unsigned short map, unsigned short stage)
{
    require_synthetic(Synthetic::Start);
    assert(at_prompt() && map_state == MAP_STATE_STARTING &&
           play_hold == PLAY_TASKS_HELD && !play_end);
    // mode_play_step takes the answer once map_change lets play go.
    play_end = PLAY_END_RETRY;
    step_until([] { return game_mode_running == MODE_PLAY_END; }, at_prompt);
    step_until(
        [] {
            return game_mode_running == MODE_PLAY &&
                   tasks[MAP_TASK].function == map_task &&
                   task_state(play_tasks[0].task);
        },
        [] { return false; });
    write_start(map, stage);
    step_until(at_prompt, installed);
    assert(install_screen_state == INSTALL_SCREEN_OFF && map_current == map);
}
