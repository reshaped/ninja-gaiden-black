#include "disc_picture.h"
#include "camera/view.h"
#include "observed.h"
#include "disc_input.h"
#include "app/utility_drive.h"
#include "display_device.h"
#include "fiber.h"
#include "vertex_data.h"
#include "stage/stage.h"
#include "scene/command_codes.h"
#include "model_draws.h"
#include "push_commands.h"
#include "skips.h"
#include "sound_device.h"
#include "d3d8/device.h"
#include "d3d8/pixel_shader.h"
#include "d3d8/light.h"
#include "d3d8/push_buffer.h"
#include "d3d8/state.h"
#include "d3d8/vertex_shader.h"
#include "file/block.h"
#include "effect/record.h"
#include "particle/particle.h"
#include "model/mesh.h"
#include "file/install.h"
#include "file/partition.h"
#include "file/load.h"
#include "file/loaded.h"
#include "game/mode_files.h"
#include "game/play.h"
#include "input/gamepad.h"
#include "input/pad.h"
#include "event/event.h"
#include "game/pad_control.h"
#include "game/pads.h"
#include "game/mode.h"
#include "game/world.h"
#include "map/play.h"
#include "scene/list.h"
#include "lighting/node_light.h"
#include "map/frame.h"
#include "map/map.h"
#include "menu/install_screen.h"
#include "movie/player.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/mirror.h"
#include "render/shader.h"
#include "render/pass_states.h"
#include "render/graphics.h"
#include "render/state_cache.h"
#include "render/vertex.h"
#include "render/vertex_draw.h"
#include "scene/scene.h"
#include "scene/snapshot.h"
#include "screen/buffer.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "shadow/buffer.h"
#include "shadow/receiver.h"
#include "sound/play.h"
#include "sound/channel.h"
#include "sound/stream.h"
#include <cri_adxt.h>
#include "system/main.h"
#include "system/task.h"
#include "ui/chapter_screen.h"
#include "ui/image_bank.h"
#include "unit/unit.h"
#include "object/drift.h"
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <optional>
#include <set>
#include <thread>

extern void check_buffers();
extern void check_stream_device(int music);
extern unsigned focus_strip_count;
extern void check_utility();
extern int install_ready_step;

namespace
{
void step(WORD buttons = 0, short y = 0)
{
    XINPUT_GAMEPAD sample{};
    sample.wButtons = buttons;
    sample.sThumbLY = y;
    device_step(sample);
}
} // namespace

// Follow the install and the load of the chapter's map to the prompt that
// waits for the player. The stage is built there, but play is still held, so no
// task of play has taken a turn on it.
void check_chapter_prompt()
{
    using Clock = std::chrono::steady_clock;
    auto start = Clock::now();
    assert(gamepads_connected == 1 && player_pads[0] == 0);
    bool copying = false, loading = false;
    // The map's file goes into the frame that play does not use. Only a
    // complete one is named there.
    const int used = map_frame_current;
    const int first_turn = system_state.frame_count;
    int install_turns = 0;
    bool partly_copied = false;
    bool map_loading = false, map_loaded = false;
    const auto observe_map = [&] {
        if (map_frame_current != used) {
            const bool named = map_frame_maps[map_frame_current] != MAP_NONE;
            assert(!map_loaded || named);
            map_loading |= !named;
            map_loaded |= named;
        }
    };
    const auto install_step = [&](WORD buttons) {
        assert(Clock::now() - start < std::chrono::minutes(5));
        step(buttons);
        observe_map();
        partly_copied |= copied_bytes() != 0;
        if (install_waiting) {
            install_turns = system_state.frame_count - first_turn;
        }
        if (install_copy_status == INSTALL_COPYING) {
            assert(!install_record_get(install_archive_copying));
            assert(install_waiting && !install_ready_step);
            copying = true;
        }
        loading |= partitions_load_status == PARTITIONS_LOAD_RUNNING;
    };
    // The played rate copies everything while the screen still opens.
    const unsigned early =
        played_copy() ? INSTALL_SCREEN_OPENING : INSTALL_SCREEN_PROMPT;
    do {
        install_step(0);
    } while (install_screen_state != early || !install_waiting);
    install_step(XINPUT_GAMEPAD_START);
    assert(pads[0].pressed & PAD_START);
    assert(install_screen_state == early);
    while (!install_ready_step) {
        install_step(XINPUT_GAMEPAD_START);
    }
    assert(copying && loading && !install_waiting &&
           pad_notice_allowed_in_play);
    assert(play_hold == PLAY_TASKS_HELD && map_state == MAP_STATE_STARTING);
    assert(!chapter_screen_prompt_step && tasks[MAP_TASK].wait == 1);
    check_utility();
    std::fprintf(stderr, "install over after %d turns\n", install_turns);
    // However busy the Mac is, a played turn copies a chunk. The source's rate
    // takes three turns for one.
    assert(!played_copy() || install_turns < 1500);
    // No turn has the time for the largest archive.
    assert(partly_copied);
    step(XINPUT_GAMEPAD_START);
    assert(!(pads[0].pressed & PAD_START));
    assert(install_screen_state == INSTALL_SCREEN_PROMPT);
    step();
    assert(pads[0].released & PAD_START);
    step(XINPUT_GAMEPAD_START);
    assert(install_screen_state == INSTALL_SCREEN_CLOSING);
    std::fprintf(stderr, "install closed on new press after %u polls\n",
                 device_calls().polls);
    while (!chapter_screen_prompt_step || !pad_notice_allowed_in_play) {
        assert(Clock::now() - start < std::chrono::minutes(5));
        step();
        observe_map();
    }
    assert(!install_waiting && pad_notice_allowed_in_play);
    std::fprintf(stderr, "chapter prompt %d state %u\n",
                 chapter_screen_prompt_step, chapter_screen_state);
    assert(install_screen_state == INSTALL_SCREEN_OFF &&
           chapter_screen_state == CHAPTER_SCREEN_WAITING);
    assert(map_state == MAP_STATE_STARTING && play_hold == PLAY_TASKS_HELD);
    assert(map_loading && map_loaded &&
           map_frame_maps[map_frame_current] == map_current);
}

// Answer the prompt and follow the chapter's screen until it is gone.
void check_chapter()
{
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    check_chapter_prompt();
    step(XINPUT_GAMEPAD_START);
    assert(chapter_screen_state == CHAPTER_SCREEN_CHANGE_FADING);
    std::fprintf(stderr, "chapter accepted at %u\n", device_calls().polls);
    while (chapter_screen_state != CHAPTER_SCREEN_IDLE) {
        assert(Clock::now() - start < std::chrono::minutes(5));
        step();
    }
    if (task_state(DRAW_TASK)) {
        const auto &drawn = submitted();
        std::fprintf(stderr,
                     "draw_task screens %u textured %u panels %u tints\n",
                     drawn.quads, drawn.panels, drawn.tints);
    }
    auto &bank = image_banks[PLAY_IMAGES_BANK];
    auto first = FileAddress(loaded_files[LOADED_SHARED_FILES].data);
    auto end = FileAddress(loaded_files[LOADED_COMMON_MOTIONS].data);
    assert(bank.loaded && bank.image_count && FileAddress(bank.file) == first);
    assert(file_address(PLAY_IMAGES_FILE, first, end) == first);
    assert(!image_banks[CHAPTER_SCREEN_BANK].loaded);
    std::printf("play images reloaded, %u images\n", bank.image_count);
    assert(map_state == MAP_STATE_STARTING && !chapter_screen_prompt_step);
    assert(play_hold == PLAY_TASKS_HELD && tasks[MAP_TASK].wait == 1);
}

template <class T, size_t N>
static void check_record_pool(int kind, T (&records)[N])
{
    auto *pool = effect_record_pool_find(kind);
    assert(pool && pool->records == records && pool->size == sizeof(T));
}
static void check_inline_layout()
{
    // Texture stage i reads the set of coordinates i in these.
    constexpr auto sets = [](unsigned count) {
        return ((1U << count) - 1) << VERTEX_INPUT_TEXCOORD0;
    };
    VertexShader shader{};
    vertex_shader_from_fvf(&shader, D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX2);
    assert(inline_layout(shader, sizeof(EffectVertex), sets(2)));
    assert(!inline_layout(shader, sizeof(EffectVertex) - 4, sets(2)));
    assert(inline_layout(shader, sizeof(EffectVertex) - 4, sets(1)));
    for (unsigned read : {0U, sets(2)}) {
        assert(!inline_layout(shader, sizeof(EffectVertex) + 4, read));
    }
    shader.inputs[VERTEX_INPUT_TEXCOORD0].offset += 4;
    assert(!inline_layout(shader, sizeof(EffectVertex), sets(2)));
    vertex_shader_from_fvf(&shader, D3DFVF_XYZRHW | D3DFVF_TEX1);
    assert(inline_layout(shader, sizeof(ScreenVertex), sets(1)));
    // quad_line_draw leaves the panels' format set and draws these.
    vertex_shader_from_fvf(&shader,
                           D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1);
    assert(inline_layout(shader, sizeof(ScreenColorVertex), 0));
    assert(!inline_layout(shader, sizeof(ScreenColorVertex), sets(1)));
    assert(!inline_layout(shader, sizeof(ScreenColorVertex) - 4, 0));
    // The scrolled picture names three sets and supplies two.
    vertex_shader_from_fvf(&shader, D3DFVF_XYZRHW | D3DFVF_TEX3);
    assert(inline_layout(shader, 8 * sizeof(float), sets(2)));
    assert(!inline_layout(shader, 8 * sizeof(float), sets(3)));
    // A warp vertex ends in two words that no input names.
    vertex_shader_from_fvf(&shader, WARP_VERTEX_FORMAT);
    constexpr unsigned unnamed = sizeof(WarpVertex::pad_38);
    assert(inline_layout(shader, sizeof(WarpVertex), sets(4), unnamed));
    assert(!inline_layout(shader, sizeof(WarpVertex), sets(4)));
    assert(!inline_layout(shader, sizeof(WarpVertex) + 4, sets(4), unnamed));
    assert(complete_primitive(D3DPT_TRIANGLESTRIP, 12));
    assert(complete_primitive(D3DPT_TRIANGLESTRIP, 2));
    assert(!complete_primitive(D3DPT_TRIANGLESTRIP, 0));
    assert(!complete_primitive(D3DPT_QUADLIST, 7));
    assert(!complete_primitive(0, 4));
}

void check_route()
{
    check_inline_layout();
    check_record_pool(EFFECT_BLOOD, effect_blood_records);
    check_record_pool(EFFECT_UNIT_IN_WATER, effect_unit_in_water_records);
    check_record_pool(EFFECT_SKINNED_PASS, effect_skinned_pass_records);
    check_record_pool(EFFECT_WRECK_SPARKS, effect_wreck_sparks_records);
    check_record_pool(EFFECT_FIRE_NINPO, effect_fire_ninpo_records);
    check_record_pool(EFFECT_HELI, effect_rocket_records);
    check_record_pool(EFFECT_ARMY, effect_rocket_records);
    check_record_pool(EFFECT_WARP, effect_warp_records);
    check_record_pool(EFFECT_GUNSHOT, effect_gunshot_records);

    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    assert(map_state == MAP_STATE_STARTING && movie_playing == MOVIE_NONE);
    const auto &drawn = submitted();
    assert(!drawn.focus_strips);
    // The title and the menus have drawn these too.
    const auto before = drawn;
    while (map_state == MAP_STATE_STARTING) {
        assert(Clock::now() - start < std::chrono::minutes(5));
        step();
    }
    assert(map_state == MAP_STATE_STARTED && map_next == MAP_NONE &&
           play_step_ran);
    assert(play_hold == PLAY_TASKS_RUNNING && scene_current == SCENE_NONE);
    unsigned objects = 0;
    for (const auto &unit : units) {
        if (unit.family == UNIT_OBJECT && unit.carrier == UNIT_NONE) {
            ++objects;
        }
    }
    assert(objects && focus_unit == 0 && units[0].shown);
    assert(drawn.focus_strips && drawn.focus_strips == focus_strip_count &&
           drawn.focus_indices >= 3 * drawn.focus_strips);
    auto *device = D3D__pDevice;
    assert(device->render_target == device->buffers[0] &&
           device->depth_buffer && !device->depth_buffer->Parent);
    assert((focus_shadow_texture->Common &
            (D3DCOMMON_INTREFCOUNT_MASK | D3DCOMMON_REFCOUNT_MASK)) == 1);
    assert(device->viewport.Width ==
               unsigned(present_parameters.BackBufferWidth) &&
           device->viewport.Height ==
               unsigned(present_parameters.BackBufferHeight));
    assert(state_cache.transforms[D3DTS_VIEW] == &camera_matrices.view);
    assert(state_cache.transforms[D3DTS_PROJECTION] ==
           &camera_matrices.projection);
    for (auto index : {D3DTS_VIEW, D3DTS_PROJECTION}) {
        auto &matrix = device->transforms[index];
        assert(!std::memcmp(&matrix, state_cache.transforms[index],
                            sizeof(matrix)));
        for (auto &row : matrix.m) {
            for (float value : row) {
                assert(std::isfinite(value));
            }
        }
    }
    assert(device->w_near > 0 && device->w_far > device->w_near &&
           std::isfinite(device->w_far));
    for (auto &row : device->projection_viewport.m) {
        for (float value : row) {
            assert(std::isfinite(value));
        }
    }
    assert(device->light_count >= GAME_LIGHTS);
    for (int i = 0; i < GAME_LIGHTS; ++i) {
        auto &light = device->lights[i];
        assert(light.flags & LIGHT_SET);
        assert(light.slot == LIGHT_NO_SLOT ||
               (light.slot < LIGHT_SLOTS &&
                device->lights_on[light.slot] == &light));
    }
    assert(D3D__RenderState[D3DRS_STENCILFAIL] == D3DSTENCILOP_KEEP);
    assert(commands_queued() && matrix_pool_count);
    assert(draw_queue_node_next == draw_queue_nodes && !mesh_draw_count &&
           !part_draw_count && !pass_states_count && !state_command_count);
    assert(drawn.strips > before.strips && drawn.indices >= drawn.strips * 3);
    assert(drawn.quads > before.quads && drawn.panels > before.panels);
    // Direct node draws use neither of the separately allocated pools.
    assert(unsigned(mesh_draw_count_before) < MESH_DRAWS &&
           unsigned(part_draw_count_before) < PART_DRAWS);
    std::printf("frame_task -> %u objects, %u focus strips (%u indices), "
                "%td queued draws, %u matrices, restored %ux%u camera\n",
                objects, drawn.focus_strips, drawn.focus_indices,
                draw_queue_node_next - draw_queue_nodes, matrix_pool_count,
                device->viewport.Width, device->viewport.Height);
    assert(load_queue_busy_inline() && load_current.active);
    auto address = load_current.start;
    // Difficulty 0 has no entry scene.
    assert((load_current.kind == UNLOAD_RANGE) == (saved_game.difficulty > 0));
    if (load_current.kind == UNLOAD_RANGE) {
        auto base = FileAddress(loaded_files[LOADED_SCENE_FILES].data);
        assert(address == base &&
               load_current.end == base + LOADED_SCENE_FILES_SIZE);
        auto &next = load_queue.requests[(load_queue.head + 1) % LOAD_REQUESTS];
        assert(next.kind == RELOAD_RANGE && next.start == base &&
               next.end == load_current.end && next.files.count);
        return;
    }
    assert(address >= file_heap_low() && address < file_heap_high());
    step();
    assert(map_state == MAP_STATE_RUNNING && play_step_ran);
    assert(load_current.start == address && load_current.file != FILE_KEY_NONE);
}

static float distance_to(const Vector &before, const Unit &unit)
{
    auto &p = unit.positions[0];
    return std::hypot(p.x - before.x, p.y - before.y, p.z - before.z);
}

static void check_ground_step(const Vector &before)
{
    // Slot 0 must shift the last completed position before slots 6, 7
    // and 9 move, blend and settle the player. A stale zero here used to
    // carry the first pose back toward world origin.
    const Unit &player = units[0];
    assert(tasks_steps_made == 1 && task_state(0) && play_step_ran &&
           player_control && !world_paused && !scene_is_playing());
    assert(!std::memcmp(player.position_before, &before.x,
                        sizeof(player.position)));
    assert(distance_to(before, player) < .25F);
}

void check_movement()
{
    auto start = units[0].positions[0];
    auto idle = units[0].move;
    for (int i = 0; i < 45; ++i) {
        const auto before = units[0].positions[0];
        step(0, i < 24 ? 32767 : 0);
        check_ground_step(before);
        if (!i) {
            assert(pads[player_pads[0]].pressed & PAD_LEFT_STICK_UP);
            assert(units[0].move != idle);
        } else if (i == 1) {
            // The step that picks the move still shows the pose before it.
            assert(distance_to(before, units[0]) > 0);
        }
    }
    assert(distance_to(start, units[0]) > 1 &&
           distance_to(start, units[0]) < 3);
    std::printf("First stick press, %.3f metres in 45 turns\n",
                distance_to(start, units[0]));
}

static bool blood_emitted()
{
    for (unsigned actor = 0; actor < UNITS; ++actor) {
        unsigned index = unit_effect_records[actor][EFFECT_BLOOD];
        auto *record = static_cast<EffectBloodRecord *>(
            unit_effect_record(&units[actor], EFFECT_BLOOD));
        if (index == EFFECT_NO_RECORD) {
            assert(!record);
            continue;
        }
        assert(index < EFFECT_RECORDS &&
               record == &effect_blood_records[index]);
        if (record->list && record->list->first &&
            record->list->first->kind == EFFECT_SWAT) {
            assert(record->list->used && record->list->meshes);
            return true;
        }
    }
    return false;
}

// Observations for the first map's entry script. Neither the event nor the
// scene is requested by the fixture. Only the controller can advance it.
static void check_return(bool skipped)
{
    auto &player = units[0];
    const auto origin = player.positions[0];
    const auto idle = player.move;
    assert(!scene_is_playing() && !task_state(SCENE_TASK));
    assert(!play_step_ran && map_state == MAP_STATE_STARTED && !player_control);
    assert(bool(scene_skipped) == skipped && events[484].state == EVENT_SPENT &&
           events[485].state == EVENT_SPENT &&
           events[486].state == EVENT_RUNNING && events[486].action_steps == 1);
    // Keep Start held across the return on the second viewing. On the
    // first, tilt the stick for the first time on the following map turn.
    WORD buttons = skipped ? XINPUT_GAMEPAD_START : 0;
    unsigned turns = 0;
    Vector placed{};
    while (!player_control) {
        const auto before = player.positions[0];
        assert(++turns < 120);
        step(buttons, 32767);
        auto &pad = pads[player_pads[0]];
        assert((pad.held & PAD_LEFT_STICK_UP) && !(pad.pressed & PAD_START));
        assert(bool(pad.held & PAD_START) == skipped);
        assert(bool(pad.pressed & PAD_LEFT_STICK_UP) ==
               (!skipped && turns == 1));
        assert(!scene_skipped && !world_paused && !play_menu_out &&
               play_step_ran);
        assert(map_state == MAP_STATE_RUNNING &&
               events[486].state == EVENT_SPENT);
        if (turns == 1) {
            assert(distance_to(origin, player) < .001F);
        } else if (turns == 2) {
            assert(events[2].state == EVENT_RUNNING &&
                   distance_to(origin, player) > 1);
            placed = player.positions[0];
        }
        if (!player_control) {
            assert(player.move == idle);
            if (turns > 2) {
                assert(events[2].state == EVENT_RUNNING);
                assert(distance_to(placed, player) < .01F);
            }
        } else {
            auto &input = play_pads[player_pads[0]];
            assert(events[2].state == EVENT_SPENT && turns == 25);
            assert(input.stick_length == PAD_STICK_FULL &&
                   !(input.pressed & PAD_LEFT_STICK_UP));
            assert(player.move != idle && distance_to(placed, player) > 0);
            check_ground_step(before);
        }
    }
    if (route_end == RouteEnd::Controls) {
        check_controls();
        return;
    }
    if (route_end == RouteEnd::FlashStart) {
        check_flash_start();
        return;
    }
    if (route_end == RouteEnd::Restart) {
        return; // The title test goes on from here.
    }
    if (route_end == RouteEnd::LinkStart) {
        link_run();
        return;
    }
    if (route_end != RouteEnd::Entry) {
        if (route_end == RouteEnd::Support) {
            assert(stage_find(28) == STAGE_NONE);
            std::puts(
                "Stage 28 absent at entry, waiting for the map to load it");
        }
        if (route_end == RouteEnd::Menus) {
            check_inventory();
            return;
        }
        check_trail(trail_seen);
        if (route_end == RouteEnd::Retry) {
            check_retry(placed);
            return;
        }
        if (route_end == RouteEnd::Quit) {
            check_quit();
            return;
        }
        if (route_end == RouteEnd::Session) {
            play_from_fight();
            return;
        }
        if (route_end == RouteEnd::FlashStep) {
            check_flash_step();
            return;
        }
        if (route_end == RouteEnd::FlashUnused) {
            check_flash_unused();
            return;
        }
        if (route_end == RouteEnd::FlashAir) {
            check_flash_air();
            return;
        }
        if (route_end == RouteEnd::FlashCharge) {
            check_flash_charge();
            return;
        }
        if (route_end == RouteEnd::FlashJump) {
            check_flash_jump();
            return;
        }
        if (route_end == RouteEnd::FlashCamera) {
            check_flash_camera();
            return;
        }
        if (route_end == RouteEnd::FlashInk) {
            check_flash_ink();
            return;
        }
        if (route_end == RouteEnd::FlashVideo) {
            record_flash_step();
            return;
        }
        if (route_end != RouteEnd::Trail) {
            check_encounter(route_end != RouteEnd::OnePress);
        }
        if (route_end == RouteEnd::Support || route_end == RouteEnd::Fortress ||
            route_end == RouteEnd::SavePoint || route_end == RouteEnd::Save) {
            check_crossing();
        }
        if (route_end == RouteEnd::Fortress ||
            route_end == RouteEnd::SavePoint || route_end == RouteEnd::Save) {
            check_fortress();
        }
        if (route_end == RouteEnd::SavePoint || route_end == RouteEnd::Save) {
            check_save_point();
        }
        if (route_end == RouteEnd::Save) {
            check_save();
        }
        return;
    }
    const auto first = player.move;
    for (int i = 1; i <= 36 || load_queue_busy_inline(); ++i) {
        assert(i < 500);
        const auto before = player.positions[0];
        step(0, i < 20 ? 32767 : 0);
        check_ground_step(before);
    }
    assert(distance_to(placed, player) > 1);
    std::printf("Restored event 486 finished next turn, event 2 released "
                "control on turn %u, held stick -> move %u, %.3f metres\n",
                turns, first, distance_to(placed, player));
}

void check_entry()
{
    auto base = load_current.start;
    auto list =
        load_queue.requests[(load_queue.head + 1) % LOAD_REQUESTS].files;
    auto end = load_current.end;
    bool published = false, emitted = false, replaced = false, pressed = false;
    unsigned duration = 0, started = SCENE_NONE, turns = 0;
    assert(events[484].state == EVENT_RUNNING && list.count);
    while (started == SCENE_NONE || scene_current != SCENE_NONE) {
        assert(++turns < 1800);
        if (load_current.kind == RELOAD_RANGE) {
            auto &q = load_queue.requests[load_queue.head];
            assert(q.kind == RELOAD_RANGE &&
                   q.start >= FileAddress(loaded_files[LOADED_BOTTOM].data) &&
                   q.end <= FileAddress(loaded_files[LOADED_TOP].data));
            assert(load_current.start >= q.start &&
                   load_current.start <= q.end);
            if (load_current.file != FILE_KEY_NONE) {
                assert(load_current.end <= q.end &&
                       load_current.end >= load_current.start);
            }
            if (!published && !q.files.count && q.start == base) {
                for (unsigned j = 0; j < list.count; ++j) {
                    auto n = file_block_find(base, end, FILE_KEY_ANY,
                                             FILE_KEY_ANY, list.files[j], 1);
                    assert(n != FILE_BLOCK_NONE);
                }
                published = true;
            }
        }
        if (scene_current == SCENE_NONE) {
            step();
            continue;
        }
        if (started == SCENE_NONE) {
            assert(published &&
                   scene_current < sizeof(system_save.scenes_seen));
            assert(bool(system_save.scenes_seen[scene_current]) ==
                   (entry_seen && !ngb::skips_unseen));
            // The first scene turn saves these events. It can also replace
            // the live table before the next end-of-frame observation.
            assert(snapshot_events[484].state == EVENT_SPENT &&
                   snapshot_events[485].state == EVENT_SPENT &&
                   snapshot_events[486].state == EVENT_RUNNING &&
                   snapshot_events[486].action_steps == 1);
            assert(scene_pending == SCENE_NONE);
            auto script = scene_script_file(scene_current);
            assert(std::find(list.files, list.files + list.count, script) !=
                   list.files + list.count);
            started = scene_current;
        }
        assert(scene_current == started && scene_is_playing() &&
               task_state(SCENE_TASK));
        assert(tasks[SCENE_TASK].function == scene_task);
        duration = (std::max)(duration, scene_clock);
        replaced |= events[486].state == EVENT_IDLE;
        emitted |= blood_emitted();
        bool ready = scene_skip == SCENE_SKIP_ON && scene_clock &&
                     scene_wait_mode != SCENE_WAIT_LOADS &&
                     scene_wait_mode != SCENE_WAIT_STAGE_FILES;
        if (ready && !pressed) {
            step(XINPUT_GAMEPAD_START, entry_seen ? 32767 : 0);
            assert(pads[player_pads[0]].pressed & PAD_START);
            pressed = true;
        } else if (pressed && entry_seen) {
            step(XINPUT_GAMEPAD_START, 32767);
        } else {
            step();
        }
    }
    assert(replaced && pressed && system_save.scenes_seen[started]);
    if (entry_seen) {
        assert(duration < 300 && !emitted);
    } else {
        assert(duration > 1100 && emitted);
    }
    std::printf("Entry %u, %u files, clock %u, skipped %u, emitted %u\n",
                started, list.count, duration, scene_skipped, emitted);
    check_return(entry_seen);
    if (route_end == RouteEnd::Session) {
        return; // It may have ended anywhere, with any sound.
    }
    sound_stop_all();
    channels_update();
    check_buffers();
}

void check_streams()
{
    // Slot 1 has scheduled the neighbour. Follow the same file through
    // publication and the first track through its original fade.
    auto read = load_current;
    assert(read.kind == LOAD_LIST && read.owner != FILE_KEY_NONE);
    unsigned turns = 0;
    auto start_move = units[0].move;
    bool pending = false, rising = false;
    SoundStream *track = nullptr;
    while (!track || load_queue_busy_inline() || units[0].move == start_move) {
        assert(++turns < 2000);
        step();
        for (auto &s : streams) {
            if (s.player && s.kind == STREAM_KIND_TRACK_FADING_IN) {
                pending |=
                    s.status == ADXT_STAT_DECINFO || s.status == ADXT_STAT_PREP;
                rising |= s.status == ADXT_STAT_PLAYING && s.volume > 0 &&
                          s.volume < track_volume;
            }
            if (s.player && s.kind == STREAM_KIND_TRACK) {
                track = &s;
            }
        }
    }
    auto block = file_block_find(0, 0, read.owner, read.scene, read.file, 0);
    assert(block != FILE_BLOCK_NONE && file_blocks[block].used);
    assert(file_blocks[block].start == read.start &&
           file_blocks[block].end == read.end);
    assert(map_state == MAP_STATE_RUNNING && play_step_ran);
    assert(pending && rising && track->volume == track_volume &&
           track->sound == music_playing);
    assert(track->status == ADXT_STAT_PLAYING);
    std::printf("file %u owner %u published, player move %u -> %u, track %d "
                "reached %.0f after %u steps\n",
                read.file, read.owner, start_move, units[0].move, track->sound,
                track->volume, turns);
    check_movement();
    // Isolate the device readback at the end of the route.
    auto elapsed = track_time_played();
    assert(elapsed > 0);
    tracks_pause();
    service_audio();
    assert(track->paused && elapsed == track_time_played());
    tracks_resume();
    service_audio();
    assert(!track->paused && track_time_played() > elapsed);
    auto music = track->sound;
    sound_stop_all();
    assert(!track->player && track_time_played() == 0 &&
           reverb_preset == REVERB_DEFAULT);
    channels_update();
    check_buffers();
    check_stream_device(music);
}
