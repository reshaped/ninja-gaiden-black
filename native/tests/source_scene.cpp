#include <cassert>
#include <initializer_list>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <thread>
#include <xgraphics.h>
#include "camera/rig.h"
#include "camera/script.h"
#include "d3d8/format.h"
#include "effect/decal.h"
#include "effect/effect.h"
#include "effect/kinds.h"
#include "model/model.h"
#include "shadow/buffer.h"
#include "fiber.h"
#include "scene_read.h"
#include "stop.h"
#include "test_clock.h"
#include "event/conditions.h"
#include "event/event.h"
#include "file/pack.h"
#include "game/boot.h"
#include "game/frame.h"
#include "game/mode.h"
#include "game/play.h"
#include "hud/hud.h"
#include "input/pad.h"
#include "item/table.h"
#include "character/info.h"
#include "map/frame.h"
#include "math/float.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "render/draw_queue.h"
#include "render/pass_states.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "scene/command_codes.h"
#include "scene/commands.h"
#include "scene/list.h"
#include "scene/scene.h"
#include "system/main.h"

extern void protect_unused_devices();
extern void check_platform();
extern void check_limb_overrun();
extern void vblank_callback(D3DVBLANKDATA *);
extern void check_addresses();
extern void check_sparks();
extern void check_swarm();
extern void check_mission_texts();
extern void check_arithmetic();
extern void check_unset_values();
extern void check_flash_step_areas();
extern void check_flash_step_picture();
extern CameraRig *camera_request_script_rig;
extern bool (*request_script_commands[REQUEST_SCRIPT_COMMANDS])(
    CameraRequestScript *, unsigned int);
extern void check_pack_bindings();
extern void check_array_bounds();
extern void load_snapshot_pair(const char *root);
extern void check_snapshot(bool wait);
extern void check_map_scene(bool skip, bool delayed, bool menu);
extern unsigned short *scene_command_at;
extern unsigned short scene_wait_clock;
extern unsigned short scene_wait_steps;

extern unsigned char xg_format_info[];
static D3DTexture shadow;
static unsigned int descriptions;

// The fixture supplies just one linear depth texture to shadow_scene_end.
void texture_level_describe(D3DTexture *texture, unsigned int level,
                            D3DSURFACE_DESC *description)
{
    assert(texture == &shadow && level == 0 && task_current == SCENE_TASK);
    assert(scene_current == SCENE_NONE);
    *description = {};
    description->Format = D3DFMT_LIN_D24S8;
    description->Type = D3DRTYPE_TEXTURE;
    description->Usage = D3DUSAGE_DEPTHSTENCIL;
    description->Width = 128;
    description->Height = 128;
    description->Size = 128 * 128 * 4;
    ++descriptions;
}

namespace
{
struct Script {
    Pack pack;
    unsigned int offsets[2];
    unsigned short ids[4];
    unsigned short commands[26];
};

Script script = {{},
                 {offsetof(Script, ids), offsetof(Script, commands)},
                 {0, SCENE_BLOCK_COMMANDS, PACK_IDS_END, 0},
                 {SCENE_COMMAND_MUSIC_HOLD,
                  0,
                  0,
                  0,
                  SCENE_COMMAND_SECTION,
                  SCENE_MARK_SKIPPABLE,
                  SCENE_COMMAND_WAIT,
                  SCENE_WAIT_STEPS,
                  3,
                  0,
                  0,
                  0,
                  SCENE_COMMAND_HUD_SHOWN,
                  1,
                  SCENE_COMMAND_SECTION,
                  SCENE_MARK_SKIP_TARGET,
                  SCENE_COMMAND_HUD_SHOWN,
                  0,
                  SCENE_COMMAND_SECTION,
                  SCENE_MARK_SKIP_TARGET_END,
                  SCENE_COMMAND_RANDOM_SEED,
                  SCENE_SEED_GIVEN,
                  1,
                  0,
                  SCENE_COMMAND_END,
                  0}};

SceneListEntry files[] = {{SCENE_LOAD_SCRIPT, 7, 0, 0},
                          {SCENE_LOAD_END, 0, 0, 0}};

void prepare()
{
    language = LANGUAGE_ENGLISH;
    game_mode_running = MODE_PLAY;
    frame_step = 1.0F;
    steps_per_second = 60;
    matrix_stack_reset();
    xg_format_info[D3DFMT_LIN_D24S8] = 32;
    xg_format_info[D3DFMT_LIN_R5G6B5] = 16;
    XGSetTextureHeader(128, 128, 1, D3DFMT_LIN_D24S8, &shadow, 0, 0);
    focus_shadow_texture = &shadow;
    matrix_identity(&map_frames[0].to_world);
    matrix_identity(&map_frames[0].from_world);
    for (auto &unit : units) {
        unit.family = UNIT_NO_FAMILY;
    }
    for (auto &info : character_infos) {
        for (auto &item : info.slot_items) {
            item = ITEM_NONE;
        }
    }
    scene_count = 1;
    scene_current = scene_index = SCENE_NONE;
    scene_lists[0] = files;
    scene_command_sizes[SCENE_COMMAND_HUD_SHOWN] = {SCENE_COMMAND_HUD_SHOWN, 4};
    Load load{};
    load.file = files[0].value;
    load.owner = load.scene = FILE_KEY_NONE;
    load.start = reinterpret_cast<FileAddress>(&script);
    load.end = load.start + sizeof(script);
    load.size = sizeof(script);
    load.active = load.kept = 1;
    scene_file_relocate(&script.pack, sizeof(script));
    bool added = file_block_add(&load);
    assert(added && (load.start >> 32) != 0);
}

int step;
int resumed;
int observed;
void request()
{
    assert(task_current == MAP_TASK);
    scene_play(0);
    assert(scene_is_playing() && scene_state == SCENE_STARTING);
    assert(scene_current == SCENE_NONE);
    do {
        task_leave(1);
    } while (scene_is_playing());
    assert(!task_state(SCENE_TASK));
    assert(system_save.scenes_seen[0] && scene_current == SCENE_NONE);
    // Draw from the actual consumer after the scene seeded the stream.
    assert(random_below(32768) == (scene_skipped ? 61 : 41));
    assert(random_below(32768) == (scene_skipped ? 17422 : 18467));
    ++resumed;
    observed = step;
}

void run(bool seen, bool start)
{
    bool skip = seen && start;
    script.commands[22] = skip ? 7 : 1;
    const auto reads = descriptions;
    focus_color_target = nullptr;
    resumed = observed = 0;
    system_save.scenes_seen[0] = seen;
    pads[player_pads[0]].pressed = 0;
    hud_shown = -1;
    task_start(MAP_TASK, request);
    step = 1;
    tasks_run();
    assert(scene_current == 0 && scene_state == SCENE_WAITING);
    assert(scene_commands == script.commands);
    assert(scene_command_at == script.commands + 12);
    assert(scene_wait_steps == 2 && scene_clock == 0);
    auto stack = tasks[SCENE_TASK].fiber;
    assert(ngb::visits(stack) == 1);
    ++step;
    if (start) {
        pads[player_pads[0]].pressed = PAD_START;
    }
    tasks_run();
    assert(scene_clock == 1 && scene_wait_steps == 1);
    assert(scene_command_at == script.commands + (skip ? 16 : 12));
    pads[player_pads[0]].pressed = 0;
    assert(stack == tasks[SCENE_TASK].fiber && ngb::visits(stack) == 2);
    assert(hud_shown == -1);
    if (!skip) {
        ++step;
        tasks_run();
        assert(scene_clock == 2 && !scene_wait_steps && scene_is_playing());
        assert(hud_shown == -1);
    }
    ++step;
    tasks_run();
    assert(!scene_is_playing() && !resumed && !task_state(SCENE_TASK));
    assert(scene_wait_clock == (skip ? 2 : 3) && !scene_clock);
    assert(scene_command_at == script.commands + 26);
    assert(descriptions == reads + 1 &&
           focus_color_target == &focus_color_surface);
    assert((focus_color_target->Size & D3DSIZE_WIDTH_MASK) == 127);
    assert(((focus_color_target->Size & D3DSIZE_HEIGHT_MASK) >>
            D3DSIZE_HEIGHT_SHIFT) == 127);
    assert(scene_skipped == skip && hud_shown == !skip);
    assert(system_save.scenes_seen[0] && scene_current == SCENE_NONE);
    ++step;
    tasks_run();
    assert(observed == step && resumed == 1);
    assert(!ngb::live_stacks());
    std::printf("seen=%d Start=%d skip=%d HUD=%d end=%d next map=%d\n", seen,
                start, scene_skipped, hud_shown, step - 1, observed);
}

void play_wait()
{
    task_yield(60);
    task_leave(1);
}

// A synthetic draw needs no GPU. Slot 14 must retain the object and pass
// the distinct material argument, then release both command pools.
struct DrawProbe {
    PassStates *states;
    unsigned step;
    unsigned material;
};
unsigned levels;

void enter_probe(DrawProbe *draw)
{
    assert(task_current == DRAW_TASK && draw->step == 0);
    ++draw->step;
}

void material_probe(DrawProbe *draw, unsigned *material)
{
    assert(draw->step == 1 && material == &draw->material);
    ++*material;
    ++draw->step;
}

void leave_probe(DrawProbe *draw)
{
    assert(draw->step == 2);
    ++draw->step;
}

// The source queues a float as its bits, in a word that extends the sign.
void level_probe(float level)
{
    assert(level == -0.7F);
    ++levels;
}

void consume_probe(DrawProbe *draw)
{
    state_commands_apply_with(draw->states->draw, &draw->material);
    state_commands_apply(draw->states->after);
}

void check_draw_task()
{
    task_start(DRAW_TASK, draw_task);
    tasks_run();
    DrawProbe draw{};
    assert(reinterpret_cast<StateWord>(&draw) > 0xffffffffLL);
    draw.states =
        pass_states_calls_queue(nullptr, STATE_OBJECT_CALLBACK(enter_probe),
                                STATE_OBJECT_CALLBACK(leave_probe), &draw);
    assert(draw.states && draw.states->draw && draw.states->after);
    auto *command = state_commands_take(1);
    assert(command);
    STATE_COMMAND_PUSH(draw.states->draw->next, command,
                       STATE_CALL_WITH_MATERIAL, STATE_STAGE_MATERIAL,
                       (StateWord)STATE_MATERIAL_CALLBACK(material_probe),
                       (StateWord)&draw);
    command = state_commands_take(1);
    assert(command);
    STATE_COMMAND_PUSH(draw.states->after, command, STATE_CALL,
                       STATE_STAGE_NONE, (StateWord)STATE_CALLBACK(level_probe),
                       (int)float_bits(-0.7F));
    DrawItem item{(DrawArgument)&draw, DRAW_CALLBACK(consume_probe), {}};
    draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_FIRST);
    assert(pass_states_count == 1 && state_command_count == 4 && !draw.step);
    tasks_run();
    assert(draw.step == 3 && draw.material == 1 && levels == 1);
    assert(!pass_states_count && !state_command_count &&
           draw_queue_node_next == draw_queue_nodes);
    tasks_run();
    assert(draw.step == 3 && draw.material == 1 && levels == 1);
    task_end(DRAW_TASK);
    assert(!ngb::live_stacks());
}

void check_decal_sources()
{
    // Synthetic blood on the floor can have an owner or no source unit.
    // The same pool must age both while marking only the owner.
    Model model{};
    model.nodes.made = 1;
    auto old_axis = axis_z;
    axis_z = {0, 0, 1, 0};
    const int was_aging = decals_age;
    decals_age = 1;
    decals_reset();
    matrix_stack_reset();
    const Vector normal{0, 1, 0, 0};
    const Vector travel{1, -1, 0, 0};
    Vector hit{0, 0, 0, 1};
    auto *owner = &units[UNITS - 1];
    for (Unit *source : {static_cast<Unit *>(nullptr), owner}) {
        for (int &used : unit_used_by_effects) {
            used = 0;
        }
        assert(decal_add(&normal, &travel, &model, EFFECT_BLOOD, source,
                         nullptr, &hit));
        for (int step = 0; step <= 120; ++step) {
            assert(decals_step());
            for (int i = 0; i < UNITS; ++i) {
                assert(unit_used_by_effects[i] == (source == &units[i]));
                unit_used_by_effects[i] = 0;
            }
        }
        assert(!decals_step());
    }
    decals_age = was_aging;
    axis_z = old_axis;
    std::puts(
        "Ownerless and owned blood decals expired with only the source marked");
}

void check_camera_operand()
{
    // Use the same table and complete command word as the script runner.
    // An incorrectly cast callback could compare the opcode as well.
    auto *previous = camera_request_script_rig;
    CameraRig rig{};
    camera_request_script_rig = &rig;
    CameraRequestScript state{};
    auto ask = request_script_commands[REQUEST_SCRIPT_COMMAND_SET_EXIT];
    constexpr unsigned code = REQUEST_SCRIPT_COMMAND_SET_EXIT << 16;
    assert(ask(&state, code | CAMERA_SCRIPT_EXIT_SUBJECT_CUT));
    assert(rig.modes.script.exit == CAMERA_SCRIPT_EXIT_SUBJECT_CUT);
    assert(!ask(&state, code | CAMERA_SCRIPT_EXITS));
    assert(rig.modes.script.exit == CAMERA_SCRIPT_EXIT_SUBJECT_CUT);
    state.skip_depth = 1;
    assert(ask(&state, code | CAMERA_SCRIPT_EXIT_GOAL));
    assert(rig.modes.script.exit == CAMERA_SCRIPT_EXIT_SUBJECT_CUT);
    state.skip_depth = 0;
    assert(ask(&state, code | CAMERA_SCRIPT_EXIT_AIM_TARGET_CUT));
    assert(rig.modes.script.exit == CAMERA_SCRIPT_EXIT_AIM_TARGET_CUT);
    camera_request_script_rig = previous;
    std::puts("Camera request table accepted low-word operands, skipped a "
              "branch and rejected the first invalid exit");
}

// A seed below zero in a scene script asks for the time. It must start the
// same sequence as the supplied second, then follow the display's blanks.
void check_clock(int64_t seconds)
{
    auto first_draw = [](int seed) {
        alignas(int) unsigned short command[4] = {SCENE_COMMAND_RANDOM_SEED,
                                                  SCENE_SEED_GIVEN};
        static_assert(sizeof(command) == 4 + sizeof(seed));
        std::memcpy(command + 2, &seed, sizeof(seed));
        auto *at = reinterpret_cast<SceneRandomSeedCommand *>(command);
        scene_command_random_seed(&at);
        assert(static_cast<void *>(at) == command + 4);
        return random_below(32768);
    };
    assert(!system_state.vertical_blanks);
    const int start = first_draw(int(seconds));
    const int next = first_draw(int(seconds + 1));
    assert(start != next && first_draw(-1) == start);
    for (int i = 0; i < 59; ++i) {
        vblank_callback(nullptr);
    }
    assert(first_draw(-1) == start);
    vblank_callback(nullptr);
    assert(first_draw(-1) == next);
    std::puts("A scene seeded from the time drew the supplied clock's numbers, "
              "then the next second's after 60 blanks");
}

// Without a supplied clock the game takes the Mac's time in its own zone. The
// zone set here is 5:30 ahead of UTC all year, so its hour and minute both
// differ from UTC's on any machine. It stays set for the later checks, where a
// supplied clock must ignore it.
void check_mac_clock()
{
    setenv("TZ", "Asia/Kolkata", 1);
    tzset();
    SYSTEMTIME now;
    time_t before, after;
    do {
        before = time(nullptr);
        GetLocalTime(&now);
        after = time(nullptr);
    } while (before != after);
    before += (5 * 60 + 30) * 60;
    struct tm at{};
    gmtime_r(&before, &at);
    assert(now.wYear == at.tm_year + 1900 && now.wMonth == at.tm_mon + 1 &&
           now.wDay == at.tm_mday && now.wDayOfWeek == at.tm_wday);
    assert(now.wHour == at.tm_hour && now.wMinute == at.tm_min &&
           now.wSecond == at.tm_sec && !now.wMilliseconds);
    std::puts("With no supplied clock the game read the Mac's time in the "
              "Mac's zone");
}

// Synthetic conditions, one second on each side of the supplied clock. The
// words follow the map files' layout.
void check_time_of_day(int64_t seconds)
{
    const auto day = unsigned(
        (seconds + system_state.vertical_blanks * 1001 / 60000) % 86400);
    auto passes = [](bool at_most, unsigned when) {
        unsigned words[] = {CONDITION_LOCAL_TIME, at_most,   when / 3600,
                            when / 60 % 60,       when % 60, EVENT_ACTIONS};
        Event event{};
        unsigned *next = nullptr;
        const bool result = event_conditions_run(1, &event, words, &next);
        assert(next == std::end(words) - 1);
        return result;
    };
    assert(passes(false, day) && passes(true, day));
    if (day > 0) {
        assert(passes(false, day - 1) && !passes(true, day - 1));
    }
    if (day < 86399) {
        assert(!passes(false, day + 1) && passes(true, day + 1));
    }
    SYSTEMTIME now;
    GetLocalTime(&now);
    assert((now.wHour * 60U + now.wMinute) * 60 + now.wSecond == day);
    std::printf("Events compared the supplied clock's time of day, %02u:%02u:"
                "%02u\n",
                now.wHour, now.wMinute, now.wSecond);
}

void simulation(const char *root, int64_t seconds)
{
    check_camera_operand();
    tasks_init();
    script.pack.count = 2;
    script.pack.offsets = offsetof(Script, offsets);
    script.pack.second_table = script.pack.offsets;
    check_file_capacity(&script, sizeof(script));
    check_draw_task();
    check_platform();
    check_pack_bindings();
    prepare();
    run(false, false);
    run(false, true);
    run(true, true);
    run(true, false);
    check_map_scene(false, false, false);
    check_map_scene(true, false, false);
    for (bool skip : {false, true}) {
        for (bool menu : {false, true}) {
            for (bool held : {false, true}) {
                mount_test_archive(files[0].value, &script, sizeof(script),
                                   held);
                check_map_scene(skip, true, menu);
            }
        }
    }
    if (root) {
        load_snapshot_pair(root);
    }
    check_snapshot(true);
    check_snapshot(false);
    auto initial = saved_game.play_time;
    task_start(MAP_TASK, play_wait);
    for (int i = 0; i < 60; ++i) {
        tasks_run();
        assert(saved_game.play_time == initial);
    }
    tasks_run();
    assert(saved_game.play_time == initial + 1 && task_state(MAP_TASK));
    tasks_run();
    assert(saved_game.play_time == initial + 1 && !ngb::live_stacks());
    check_decal_sources();
    check_limb_overrun();
    check_array_bounds();
    check_clock(seconds);
    check_time_of_day(seconds);
    check_addresses();
    check_sparks();
    check_swarm();
    check_mission_texts();
    check_arithmetic();
    check_unset_values();
    check_flash_step_areas();
    check_flash_step_picture();
}
} // namespace

extern void force_stop(const char *kind);

int main(int argc, char **argv)
{
    ngb::report_stops();
    if (argc == 3 && !std::strcmp(argv[1], "--stop")) {
        protect_unused_devices();
        std::thread(force_stop, argv[2]).join();
        return 0;
    }
    assert(argc == 1 || argc == 2);
    check_mac_clock();
    const auto seconds = start_test_clock();
    protect_unused_devices();
    std::thread thread(simulation, argv[1], seconds);
    thread.join();
}
