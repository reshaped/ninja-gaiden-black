#include "disc_input.h"
#include "event/action_codes.h"
#include "event/event.h"
#include "file/block.h"
#include "file/load.h"
#include "game/pads.h"
#include "camera/rig.h"
#include "camera/script.h"
#include "game/play.h"
#include "game/world.h"
#include "input/pad.h"
#include "map/map.h"
#include "map/play.h"
#include "map/stream.h"
#include "save/system_save.h"
#include "scene/command_codes.h"
#include "scene/scene.h"
#include <cstdlib>
#include "scene/list.h"
#include "system/task.h"
#include "unit/unit.h"
#include "unit/kinds.h"
#include <algorithm>
#include <bit>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <optional>

namespace
{
struct Input {
    unsigned steps;
    int forward;
    int right;
    bool jump = false;
};

// Adapted from the comparison recording in tests/traverse.cpp at 544fda5.
// Counts advance on controllable turns. No pose, heading, event or scene
// is supplied by the fixture.
constexpr Input recording[] = {{168, 127, 0},
                               {50, 84, -111},
                               {119, 119, -12},
                               {55, 118, -19, true},
                               // Across the gap after the thrown note
                               {50, 117, 48},
                               {32, 126, -10},
                               {38, 126, -10, true},
                               {36, 0, 0},
                               {8, -127, 0},
                               {38, 0, 0},
                               {37, -127, 0},
                               {34, 0, 0},
                               // Run up the wall and move along the edge
                               {8, 125, 23},
                               {57, 125, 23, true},
                               {110, 40, 113},
                               {20, 0, 0},
                               {20, 127, 0, true},
                               {36, 127, 0},
                               // Second ledge and the path above
                               {20, 87, -96},
                               {54, 92, -92, true},
                               {34, 110, -43},
                               {20, 127, 0, true},
                               {36, 127, 0},
                               {48, 118, 48},
                               {72, 126, 10},
                               {39, 105, -71},
                               {60, 86, -92},
                               {98, 95, -83}};

// The thrown note
constexpr unsigned note_keys[] = {EVENT_ACTION_HOLD_BY_KEYS, UNIT_ITEM,
                                  ITEM_AY_KU, 0x20};

// The place that an event of the current map sends the note to
Vector note_place()
{
    std::optional<Vector> found;
    for (const auto &event : events) {
        bool held = false;
        for (auto *word = event.actions; word && *word != EVENT_END; ++word) {
            if (*word == EVENT_ACTION_HOLD_BY_KEYS) {
                held = std::equal(std::begin(note_keys), std::end(note_keys),
                                  word);
            } else if (held && *word == EVENT_ACTION_ITEM_SEND_TOWARD) {
                assert(!found && "The map sends the note twice");
                found = {std::bit_cast<float>(word[1]),
                         std::bit_cast<float>(word[2]),
                         std::bit_cast<float>(word[3]), 1};
            }
        }
    }
    assert(found && "The map does not send the note");
    return *found;
}

struct Trail {
    const Vector rest = note_place();
    unsigned turns = 0, samples = 1;
    unsigned load_starts = 0;
    bool camera_request = false, camera_cut = false;
    bool flying = false, landed = false, loaded = false;
    void observe()
    {
        for (auto &actor : units) {
            if (actor.family != UNIT_ITEM || actor.kind != note_keys[2] ||
                actor.number != note_keys[3]) {
                continue;
            }
            auto *p = actor.position;
            if (p[1] > 3 && p[1] < 10) {
                flying = true;
            }
            if (std::hypot(p[0] - rest.x, p[1] - rest.y, p[2] - rest.z) <
                .002F) {
                assert(flying);
                landed = true;
            }
        }
        loaded |= events[21].state == EVENT_SPENT;
        // The model's SET_EXIT must continue to its camera label. The
        // following original camera update consumes that exit setting.
        const auto &rig = camera_system.rigs[camera_system.current];
        const auto &request = camera_request_script;
        if (rig.mode == CAMERA_MODE_SCRIPT && request.unit == &units[0] &&
            request.label == 72) {
            assert(rig.script_label == request.label);
            assert(rig.modes.script.exit == CAMERA_SCRIPT_EXIT_SUBJECT_CUT);
            camera_request = true;
            camera_cut |= rig.cut != 0;
        }
    }
    // Take a turn, and say whether it began the scene.
    bool turn(const XINPUT_GAMEPAD &pad)
    {
        const bool loading = events[21].state == EVENT_RUNNING;
        device_step(pad);
        if (scene_is_playing()) {
            assert(flying && landed && load_starts == 1 && loaded);
            assert(camera_request && camera_cut);
            assert(scene_current != SCENE_NONE && scene_pending == SCENE_NONE);
            return true;
        }
        if (!loading && events[21].state == EVENT_RUNNING) {
            ++load_starts;
        }
        observe();
        return false;
    }
    // Event 21 asks for the scene's files, and the map's preload steps then
    // load the scene's stage. The load queue is empty for a few turns between
    // the two. Do not ask the game's scene_ready, which rewrites its load list.
    bool scene_files_in() const
    {
        return loaded && map_preload_step == MAP_PRELOAD_STEP_TAKE &&
               preload_request_kind == PRELOAD_REQUEST_NONE &&
               !load_queue_busy_inline();
    }
    // The scene cuts in on the player's last run. If its files came later than
    // that, the scene would find the player somewhere else and standing. These
    // turns are no part of the climb, so they have a limit of their own.
    void wait_for_scene_files()
    {
        using Clock = std::chrono::steady_clock;
        const auto began = Clock::now();
        unsigned waited = 0;
        for (; !scene_files_in(); ++waited) {
            assert(load_starts == 1 &&
                   Clock::now() - began < std::chrono::minutes(5));
            const bool begun = turn({});
            assert(!begun);
        }
        if (waited) {
            std::printf("Stood %u turns until the scene's files were in\n",
                        waited);
        }
    }
    void walk()
    {
        assert(player_control && !scene_is_playing());
        bool first = true;
        for (const auto &command : recording) {
            auto pad =
                test_sample(command.forward, command.right, command.jump);
            // The entry test already observed the first held stick.
            unsigned i = first ? 1 : 0;
            first = false;
            if (&command == std::end(recording) - 1) {
                wait_for_scene_files();
            }
            while (i < command.steps) {
                assert(++turns < 2400);
                const bool steering = player_control;
                const bool begun = turn(steering ? pad : XINPUT_GAMEPAD{});
                if (steering && player_control) {
                    ++samples;
                    ++i;
                }
                if (begun) {
                    return;
                }
            }
        }
        std::fprintf(stderr, "Trail exhausted at turn %u, sample %u, move %u\n",
                     turns, samples, units[0].move);
        std::abort();
    }
};

// scene_place_load uses the shared script area. Other files loaded for
// this cast are tagged with the scene. Only those are released by event 23.
struct SceneFiles {
    unsigned short scene, script;
    FileAddress start{}, end{};
    unsigned count{};
    explicit SceneFiles(unsigned short id)
        : scene(id), script(scene_script_file(id))
    {
        assert(file_range_kept(script, &start, &end) > 0 && end > start);
        auto cursor = reinterpret_cast<FileAddress>(scene_commands);
        assert(start <= cursor && cursor < end);
        count = tagged(true);
        assert(count);
    }
    unsigned tagged(bool kept) const
    {
        unsigned n = 0;
        for (auto &b : file_blocks) {
            if (!b.used || b.scene != scene) {
                continue;
            }
            assert(bool(b.kept) == kept && b.file != script);
            ++n;
        }
        return n;
    }
    void check_script() const
    {
        FileAddress a{}, b{};
        assert(file_range_kept(script, &a, &b) > 0 && a == start && b == end);
    }
};

void check_successors(const SceneFiles &files, const XINPUT_GAMEPAD &held)
{
    // The closing step belongs to the scene task. The snapshot contains
    // the completed request and event 23 waiting for its time-one actions.
    assert(!play_step_ran && !task_state(SCENE_TASK));
    assert(events[21].state == EVENT_SPENT && events[22].state == EVENT_SPENT);
    assert(events[23].state == EVENT_RUNNING && events[23].action_steps == 1);
    assert(events[27].state == EVENT_IDLE && events[518].state == EVENT_IDLE);
    files.check_script();
    assert(files.tagged(true) == files.count);
    assert(load_queue.head == load_queue.tail);
    const auto slot = load_queue.tail;
    const auto &unload = load_queue.requests[slot];
    const auto &player = units[0];
    const auto restored = player.positions[0];
    const auto idle = player.move;
    const auto &pad = pads[player_pads[0]];
    const auto &game = play_pads[player_pads[0]];
    Vector placed{};
    unsigned first = 0;
    for (unsigned turn = 1; turn <= 5; ++turn) {
        device_step(held);
        assert(play_step_ran && player_control && !scene_skipped &&
               !scene_is_playing() && !world_paused && !play_menu_out);
        assert((pad.held & PAD_START) && (pad.held & PAD_LEFT_STICK_UP) &&
               !(pad.pressed & (PAD_START | PAD_LEFT_STICK_UP)));
        files.check_script();
        if (turn == 1) {
            assert(files.tagged(false) == files.count);
            assert(unload.kind == UNLOAD_SCENE && unload.scene == files.scene);
            assert(load_queue.head == slot &&
                   load_queue.tail == (slot + 1) % LOAD_REQUESTS);
        } else if (turn == 2) {
            assert(load_queue.head == load_queue.tail && !files.tagged(false));
        }
        assert(events[27].state == EVENT_RUNNING &&
               events[518].state == EVENT_SPENT);
        if (turn < 5) {
            assert(events[23].state == EVENT_RUNNING &&
                   events[23].action_steps == turn + 1);
            assert(events[30].state == EVENT_IDLE);
        } else {
            assert(events[23].state == EVENT_SPENT &&
                   events[30].state == EVENT_TESTING);
        }
        auto &pos = player.positions[0];
        if (turn == 1) {
            placed = pos;
            assert(std::hypot(pos.x - restored.x, pos.z - restored.z) > .5F);
            assert(player.move == idle && !game.stick_length);
        } else if (turn == 2) {
            assert(game.stick_length == PAD_STICK_FULL &&
                   !(game.pressed & PAD_LEFT_STICK_UP));
            assert(player.move != idle && events[25].state == EVENT_SPENT);
            first = player.move;
        } else if (turn == 3) {
            const auto step = std::hypot(pos.x - placed.x, pos.z - placed.z);
            assert(step > .001F && step < .25F);
        }
    }
    std::printf("Event 23 released %u blocks and kept script %u. Events 27 and "
                "518 ran on turn 1, held stick -> move %u on turn 2, "
                "moved on turn 3\n",
                files.count, files.script, first);
}
} // namespace

void check_trail(bool replay)
{
    Trail path;
    path.walk();
    const auto id = scene_current;
    assert(id == 64 && bool(system_save.scenes_seen[id]) == replay);
    const SceneFiles files(id);
    assert(play_step_ran && !scene_clock);
    assert(events[21].state == EVENT_IDLE && events[22].state == EVENT_IDLE &&
           events[23].state == EVENT_IDLE);
    unsigned turns = 0, pressed = 0;
    XINPUT_GAMEPAD held{};
    while (scene_is_playing()) {
        assert(++turns < 1200 && scene_current == id && task_state(SCENE_TASK));
        assert(tasks[SCENE_TASK].function == scene_task);
        if (!pressed && scene_skip == SCENE_SKIP_ON && scene_clock &&
            scene_wait_mode != SCENE_WAIT_LOADS &&
            scene_wait_mode != SCENE_WAIT_STAGE_FILES) {
            pressed = turns;
            held.wButtons = XINPUT_GAMEPAD_START;
            held.sThumbLY = 32767;
        }
        device_step(held);
        if (turns == pressed) {
            assert(pads[player_pads[0]].pressed & PAD_START);
            assert(scene_skip == (replay ? SCENE_SKIP_OFF : SCENE_SKIP_ON));
        }
        assert(!play_step_ran);
    }
    assert(pressed == 181 && system_save.scenes_seen[id] &&
           bool(scene_skipped) == replay);
    assert(turns == (replay ? 182U : 190U));
    std::printf("Note landed, %u controller samples in %u turns, scene %u "
                "Start at %u, %u frames, skipped %u\n",
                path.samples, path.turns, id, pressed, turns, scene_skipped);
    check_successors(files, held);
}
