#include "disc_input.h"
#include "model_bindings.h"
#include "profile_storage.h"
#include "character/info.h"
#include "event/event.h"
#include "file/block.h"
#include "file/directory.h"
#include "file/load.h"
#include "file/loaded.h"
#include "game/mode.h"
#include "game/pads.h"
#include "game/play.h"
#include "game/boot.h"
#include "game/world.h"
#include "input/pad.h"
#include "map/end.h"
#include "map/file.h"
#include "map/ids.h"
#include "map/map.h"
#include "map/play.h"
#include "menu/end_prompt.h"
#include "model/file.h"
#include "model/model.h"
#include "game/mode_files.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "scene/scene.h"
#include "screen/freeze.h"
#include "screen/screen.h"
#include "stage/stage.h"
#include "system/main.h"
#include "system/task.h"
#include "ui/chapter_screen.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <iterator>

namespace
{
const auto &player = units[0];

// Events spent on the way into the first encounter.
constexpr unsigned encounter[] = {21, 22, 23, 25, 518};

int health()
{
    assert(player.family == UNIT_CHARACTER && player.record < CHARACTERS);
    return character_infos[player.record].health_total;
}

int64_t settings_revision()
{
    return stored("SELECT revision FROM settings WHERE id=1");
}

int64_t saved_games()
{
    return stored("SELECT count(*) FROM games");
}

// A live directory belongs to exactly one loaded model block. A released one
// may only describe bytes that no later file has covered.
void check_models()
{
    static ngb::BoundModel bound[2 * FILE_BLOCKS];
    const auto count = ngb::bound_models(bound, std::size(bound));
    assert(count <= std::size(bound));
    unsigned loaded = 0, live = 0;
    for (const auto &b : file_blocks) {
        if (!b.used || b.file == FILE_KEY_NONE) {
            continue;
        }
        const auto size = loaded_directory->directory->files[b.file].size;
        const bool model = file_kind(b.file) == FILE_MODEL;
        loaded += model;
        for (size_t i = 0; i < count; ++i) {
            const auto at = FileAddress(bound[i].file);
            if (bound[i].released) {
                assert(at >= b.start + size || b.start >= at + bound[i].bytes);
            } else {
                live += model && at == b.start;
            }
        }
    }
    size_t released = 0;
    for (size_t i = 0; i < count; ++i) {
        released += bound[i].released;
    }
    assert(live == loaded && live + released == count);
}

bool bound(const Model *model)
{
    static ngb::BoundModel rows[2 * FILE_BLOCKS];
    const auto count = ngb::bound_models(rows, std::size(rows));
    return std::any_of(rows, rows + count, [&](const auto &row) {
        return row.file == model->file && !row.released;
    });
}

void step(const XINPUT_GAMEPAD &sample = {})
{
    device_step(sample);
    check_models();
}

// File reads finish in their own time, so a turn count cannot bound a wait
// that includes one.
class Wait
{
    using Clock = std::chrono::steady_clock;
    Clock::time_point start = Clock::now();

  public:
    void turn(const XINPUT_GAMEPAD &sample = {}) const
    {
        assert(Clock::now() - start < std::chrono::minutes(5));
        step(sample);
    }
};

unsigned present()
{
    return unsigned(
        std::count_if(std::begin(units), std::end(units), [](const auto &u) {
            return u.family != UNIT_NO_FAMILY;
        }));
}

// The soldiers fight on a shelf with a drop on two sides, and they stop
// attacking a player who ends up in its far corner. Stand near the middle,
// about four metres from either drop, walk back after each knock and never
// answer.
void lose()
{
    constexpr float x = 21.5F, z = -12;
    unsigned turns = 0;
    for (; map_state != MAP_STATE_OVER; ++turns) {
        assert(turns < 12000 && map_state == MAP_STATE_RUNNING);
        XINPUT_GAMEPAD sample{};
        if (std::hypot(x - player.position[0], z - player.position[2]) > .5F) {
            sample = toward(x, z);
        }
        const int before = health();
        step(sample);
        assert(health() <= before);
    }
    assert(health() == 0 && play_over_kind == PLAY_OVER_KIND_DEFAULT);
    std::printf("Defeated after %u turns, stage %u, move %u\n", turns,
                player.stage, player.move);
}

// Each turn of the freeze holds the draw task for two blanks. Its picture is
// then late, and this display mode shows a late picture at once. The game still
// makes one step.
void check_freeze()
{
    unsigned turns = 0, held = 0;
    while (screen_freeze_steps == SCREEN_CLOCK_STOPPED) {
        assert(++turns < 60 && map_state == MAP_STATE_OVER);
        step();
    }
    assert(screen_freeze_steps == 1 && screen_freeze_time == 1);
    while (screen_freeze_steps != SCREEN_CLOCK_STOPPED) {
        const auto last = screen_freeze_steps;
        const auto time = screen_freeze_time;
        const auto blanks = system_state.vertical_blanks;
        assert(end_question.state <= QUESTION_SHOWING && !play_end);
        step();
        ++held;
        assert(tasks_steps_made == 1 && screen_freeze_time == time + 1);
        assert(screen_freeze_steps == last + 1 ||
               (last == SCREEN_FREEZE_STEPS &&
                screen_freeze_steps == SCREEN_CLOCK_STOPPED));
        assert(system_state.vertical_blanks == blanks + 2);
        // The game counts both as time that this frame needed.
        assert(std::lround(system_state.cpu_load) == 200);
    }
    assert(held == SCREEN_FREEZE_STEPS && map_state == MAP_STATE_OVER);
    // Every picture was late, so none is queued. The game makes two at once and
    // then waits for each again.
    for (int each : {0, 0, 1, 1}) {
        const auto blanks = system_state.vertical_blanks;
        step();
        assert(system_state.vertical_blanks == blanks + each);
    }
    std::printf("Freeze held %u turns for two blanks each\n", held);
}

void ask()
{
    const Wait prompt;
    while (end_question.state != QUESTION_ASKING) {
        assert(end_question.state <= QUESTION_SHOWING && !play_end);
        prompt.turn();
    }
    // Nobody has to answer. The prompt goes on asking.
    for (int i = 0; i < 90; ++i) {
        step();
        assert(end_question.state == QUESTION_ASKING && !play_end);
    }
}

void answer()
{
    ask();
    step(test_sample(0, 0, true));
    assert(pads[player_pads[0]].pressed & PAD_A);
    assert(end_question.state == QUESTION_TAKEN && !end_question.choice);
    const Wait taken;
    while (!play_end) {
        assert(map_state == MAP_STATE_OVER);
        taken.turn();
    }
    assert(play_end == PLAY_END_RETRY && game_mode == MODE_PLAY);
    assert(saved_game.save_slot == SAVED_GAME_NO_SLOT && !play_retried);
    std::printf("Prompt asked, A taken, play_end %d with no save slot\n",
                play_end);
}

// Only the chapter prompt gets a press on the way back.
void check_restart()
{
    unsigned turns = 0;
    const Wait restart;
    const auto turn = [&](const XINPUT_GAMEPAD &sample = {}) {
        assert(movie_playing == MOVIE_NONE);
        restart.turn(sample);
        ++turns;
    };
    const auto old = present();
    assert(old && task_state(MAP_TASK));
    while (game_mode == MODE_PLAY) {
        turn();
    }
    assert(game_mode == MODE_PLAY_END && !task_state(MAP_TASK));
    while (game_mode != MODE_PLAY) {
        assert(game_mode == MODE_PLAY_END);
        turn();
    }
    assert(play_retried && !play_end && !saved_game.player_kept);
    assert(saved_game.save_slot == SAVED_GAME_NO_SLOT);
    // Play's files are gone but its units still point at them. The new map
    // task reads those models once more, then empties the roster before it
    // loads anything.
    unsigned stale = 0;
    while (!task_state(MAP_TASK)) {
        assert(present() == old && map_state == MAP_STATE_OVER);
        stale = 0;
        for (const auto &u : units) {
            stale += u.family != UNIT_NO_FAMILY && u.model && !bound(u.model);
        }
        turn();
    }
    assert(stale > 0 && !present());
    assert(map_current == MAP_NONE && map_state == MAP_STATE_NONE);
    assert(std::none_of(std::begin(units), std::end(units),
                        [](const auto &u) { return u.model; }));
    // The screen can be ready before the map task has loaded its stages. Only
    // then does the task read the pad.
    while (!chapter_screen_prompt_step || !pad_notice_allowed_in_play) {
        turn();
    }
    assert(chapter_screen_state == CHAPTER_SCREEN_WAITING);
    assert(map_state == MAP_STATE_STARTING && map_current == MAP_YASIKI_00);
    XINPUT_GAMEPAD start{};
    start.wButtons = XINPUT_GAMEPAD_START;
    turn(start);
    assert(chapter_screen_state == CHAPTER_SCREEN_CHANGE_FADING);
    while (map_state != MAP_STATE_RUNNING || !player_control) {
        turn();
        assert(!scene_is_playing());
    }
    std::printf("Restarted in %u turns, %u units (%u on released models) "
                "replaced by %u\n",
                turns, old, stale, present());
}
} // namespace

void check_retry(const Vector &start)
{
    assert(saved_game.save_slot == SAVED_GAME_NO_SLOT && !play_retried);
    assert(map_current == MAP_YASIKI_00 && map_state == MAP_STATE_RUNNING);
    for (auto n : encounter) {
        assert(events[n].state == EVENT_SPENT);
    }
    assert(events[27].state == EVENT_RUNNING);
    const auto revision = settings_revision();
    const auto full = health();
    assert(revision > 0 && !saved_games());

    lose();
    check_freeze();
    answer();
    // Defeat writes the title settings. It never writes a game.
    assert(settings_revision() == revision + 1 && !saved_games());

    check_restart();
    const auto stage = static_cast<unsigned short>(
        reinterpret_cast<uintptr_t>(map_sections[MAP_SECTION_STAGE]));
    assert(map_current == MAP_YASIKI_00 && player.stage == stage);
    assert(std::hypot(player.position[0] - start.x,
                      player.position[1] - start.y,
                      player.position[2] - start.z) < .01F);
    assert(health() == full && character_infos[player.record].in_use);
    for (auto n : encounter) {
        assert(events[n].state == EVENT_IDLE);
    }
    assert(events[27].state == EVENT_IDLE);
    for (const auto &u : units) {
        if (u.family != UNIT_NO_FAMILY && u.model) {
            assert(bound(u.model));
        }
        assert(u.family != UNIT_CHARACTER || u.kind != CHAR_GENIN);
    }
    for (const auto &model : models) {
        assert(model.use <= 0 || bound(&model));
    }
    check_movement();
    assert(!saved_games() && saved_game.save_slot == SAVED_GAME_NO_SLOT);
    std::printf("Retry handed over the player at stage %u, no game saved\n",
                stage);
}

void check_quit()
{
    assert(saved_game.save_slot == SAVED_GAME_NO_SLOT);
    const auto revision = settings_revision();
    lose();
    check_freeze();
    ask();
    step(test_sample(0, 1, false));
    assert(end_question.state == QUESTION_ASKING && end_question.choice == 1);
    step();
    step(test_sample(0, 0, true));
    assert(end_question.state == QUESTION_DECLINED && !play_end);
    spoil_image_bank();

    // The restart ends the map task and removes its units in one turn.
    unsigned old = 0, stale = 0;
    const Wait restart;
    while (!game_restarting && game_mode != MODE_ATTRACT) {
        assert(!play_end || play_end == PLAY_END_QUIT);
        old = present();
        stale = 0;
        for (const auto &u : units) {
            stale += u.family != UNIT_NO_FAMILY && u.model && !bound(u.model);
        }
        restart.turn();
    }
    assert(old && !present() && saved_game.save_slot == SAVED_GAME_NO_SLOT);
    check_restarted(MODE_PLAY_END, 0);
    assert(!saved_games() && settings_revision() > revision);
    std::printf("Quit removed %u units (%u on released models) and reached "
                "the main menu, no game saved\n",
                old, stale);
}
