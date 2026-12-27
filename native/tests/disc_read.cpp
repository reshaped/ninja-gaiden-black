#include "disc_files.h"
#include "archive_device.h"
#include "app/console.h"
#include "app/teardown.h"
#include "app/utility_drive.h"
#include "disc_input.h"
#include "disc_read.h"
#include "disc_starts.h"
#include "profile_storage.h"
#include "profile.h"
#include "input/gamepad.h"
#include "observed.h"
#include "file/install.h"
#include "sound/stream.h"
#include <cri_adxf.h>
#include <d3d8.h>
#include <xgraphics.h>
#include <xbox.h>
#include "shadow/buffer.h"
#include "d3d8/resource.h"
#include "d3d8/format.h"
#include "camera/view.h"
#include "d3d8/push_buffer.h"
#include "d3d8/vertex_shader.h"
#include "render/shader.h"
#include "render/vertex_draw.h"
#include "screen/buffer.h"
#include "screen/ripple.h"
#include "screen/screen.h"
#include "scene/scene.h"
#include "scene/list.h"
#include "game/mode_files.h"
#include "game/boot.h"
#include "sound/play.h"
#include "sound/bank.h"
#include "sound/channel.h"
#include "collision/stage.h"
#include "collision/mesh.h"
#include "content/pack.h"
#include "ai/group.h"
#include "content/disc.h"
#include "camera/script.h"
#include "camera/rig.h"
#include "event/action_camera.h"
#include "event/actions.h"
#include "effect/run.h"
#include "particle/list.h"
#include "event/event.h"
#include "display_device.h"
#include "sound_device.h"
#include "stream_buffer.h"
#include "fiber.h"
#include "file_usage.h"
#include "file/block.h"
#include "file/directory.h"
#include "file/load.h"
#include "file/loaded.h"
#include "file/partition.h"
#include "file/read.h"
#include "file/rows.h"
#include "game/mode.h"
#include "game/pads.h"
#include "game/screens.h"
#include "ui/bank_slots.h"
#include "ui/image_bank.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "render/point_sprite.h"
#include "game/play.h"
#include "game/world.h"
#include "map/room.h"
#include "map/load_list.h"
#include "map/file.h"
#include "map/frame.h"
#include "map/ids.h"
#include "map/map.h"
#include "math/matrix_stack.h"
#include "pack_bindings.h"
#include "motion/motion.h"
#include "motion_bindings.h"
#include "model/file.h"
#include "model/model.h"
#include "save/saved_game.h"
#include "system/disc_error.h"
#include "system/main.h"
#include "stage/stage.h"
#include "stage/piece/flock.h"
#include "stage/piece/glare.h"
#include "stage/piece/ocp2.h"
#include "stage/piece/particles.h"
#include "stage/piece/shown.h"
#include "model/cloth.h"
#include "model/material_fade.h"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <thread>
#include <unordered_map>

extern void check_screen_files(const ngb::content::Disc &);
extern void frame_game_begin();
extern void check_disc_models(const ngb::content::Disc &);
extern void check_glare(Stage &stage, int stage_index, int index);
extern void check_swarm_objects();
extern int texts_loaded, font_map_loaded, archive_request_partition;
extern unsigned char edge_block_index(int);
extern D3DSurface *saved_render_target, *saved_depth_buffer;
extern ShaderPair shader_pairs[SHADER_PAIRS];

extern unsigned short **motion_key_set_find(short, unsigned char);

// What the game has asked of the device since the process began: the room of
// each change of the listener, the place of each vertex program and the number
// of its looks at the AV pack.
static std::vector<int> listener_changes;
static std::vector<unsigned> vertex_uploads;
static unsigned av_requests;
void note_reverb(int preset)
{
    listener_changes.push_back(preset);
}
void note_vertex_program(unsigned address)
{
    vertex_uploads.push_back(address);
}
void note_av_pack()
{
    ++av_requests;
}
// The device's allocations once play has begun, before it has a stage.
static std::unordered_map<void *, size_t> play_allocations;

namespace
{
using Clock = std::chrono::steady_clock;

// The first read from an archive waits for the archive's table. Cancel one
// there and ask for nothing after it, as a skipped demo does. Its buffer then
// belongs to somebody else.
void check_cancel_before_open()
{
    const auto &disc = *mounted_disc;
    const auto &archives = disc.directory().archives;
    int partition = -1, index = -1;
    unsigned short file = FILE_KEY_NONE;
    for (size_t i = 1; i < archives.size() && file == FILE_KEY_NONE; ++i) {
        if (partitions.states[i]) {
            continue;
        }
        for (auto id : archives[i].files) {
            archive_file_find(id, &partition, &index);
            if (partition == int(i) && file_block_size(id) <= 1 << 20) {
                file = static_cast<unsigned short>(id);
                break;
            }
        }
    }
    assert(file != FILE_KEY_NONE && !task_state(READ_TASK));
    std::vector<std::byte> buffer(file_block_size(file), std::byte{0x57});
    const auto untouched = [&] {
        return std::all_of(buffer.begin(), buffer.end(),
                           [](auto b) { return b == std::byte{0x57}; });
    };
    const auto cancel = [&] {
        assert(read_queue_status(file) == READ_STATUS_READING);
        assert(partitions_load_status != PARTITIONS_LOAD_IDLE);
        read_queue_cancel();
        assert(!read_queue_status(FILE_KEY_NONE));
        for (int turn = 0; turn < 12; ++turn) {
            device_step({});
            assert(untouched());
            for (auto *read : archive_reads) {
                assert(!read);
            }
        }
        assert(!task_state(READ_TASK));
        assert(partitions_load_status == PARTITIONS_LOAD_IDLE);
        assert(partitions.states[partition] == PARTITION_FROM_DISC);
    };
    assert(read_queue_add(buffer.data(), file));
    device_step({});
    cancel();

    // A copy that does not open is read from the disc instead, whose table the
    // task then waits for with no slot. Every file being open refuses it.
    std::vector<ADX_FS *> open;
    while (auto *other = ADXF_OpenAfs(partition, index)) {
        open.push_back(other);
    }
    assert(!open.empty());
    partitions.partitions[partition]->fname[0] = 'Z';
    archive_request_partition = partition;
    assert(read_queue_add(buffer.data(), file));
    device_step({});
    for (auto *other : open) {
        ADXF_Close(other);
    }
    assert(archive_read_current == -1);
    // A track that waits to start again counts down while no read is busy, and
    // asks that of this one.
    assert(!track_retry_waiting && !track_fade_frames);
    track_retry_waiting = 1;
    track_retry_frames = 2;
    track_retry_step();
    assert(track_retry_waiting && track_retry_frames == 1);
    track_retry_waiting = track_retry_frames = 0;
    cancel();
    assert(archive_request_partition == partition);
    partitions.states[partition] = 0;
    std::printf("Source cancelled file %u twice before it opened, and nothing "
                "wrote to its buffer\n",
                file);
}

// Isolated requests to the game's read queue, which is idle here. The game
// cancels it when it restarts.
void check_cancel()
{
    const auto &disc = *mounted_disc;
    const auto scripts = DiscTables(disc).scene_script_files;
    auto first = std::find_if(scripts.begin(), scripts.end(),
                              [](auto id) { return id != FILE_KEY_NONE; });
    assert(first != scripts.end());
    auto second = std::find_if(first + 1, scripts.end(), [&](auto id) {
        return id != FILE_KEY_NONE && id != *first;
    });
    assert(second != scripts.end());
    auto expected = disc_file(disc, *second);
    auto size = (std::max)(file_block_size(*first), file_block_size(*second));
    std::vector<std::byte> buffer(size, std::byte{0x57});
    auto dest = buffer.data();
    assert(!task_state(READ_TASK));
    assert(read_queue_add(dest, *first));
    device_step({});
    assert(read_queue_status(*first) == READ_STATUS_READING);
    read_queue_cancel();
    assert(!read_queue_status(*first));
    assert(std::all_of(buffer.begin(), buffer.end(),
                       [](auto b) { return b == std::byte{0x57}; }));
    assert(read_queue_add(dest, *second));
    device_step({});
    assert(read_queue_status(*second) == READ_STATUS_READING);
    assert(std::all_of(buffer.begin(), buffer.end(),
                       [](auto b) { return b == std::byte{0x57}; }));
    auto start = Clock::now();
    while (read_queue_status(*second)) {
        assert(Clock::now() - start < std::chrono::seconds(5));
        device_step({});
    }
    assert(!task_state(READ_TASK));
    assert(std::equal(expected.begin(), expected.end(), buffer.begin()));
    for (auto file : archive_reads) {
        assert(!file);
    }
    std::printf(
        "Source cancelled file %u, reused buffer for %u, matched %zu bytes\n",
        *first, *second, expected.size());
}

// The map that map_change has mounted. The caller stands at the chapter's
// prompt, where nothing has run an event yet.
void check_map(unsigned short id)
{
    const int frame = map_frame_current;
    auto low = FileAddress(loaded_files[LOADED_MAP_FILES + frame].data);
    auto high = low + LOADED_MAP_FILE_SIZE;
    assert(low > UINT32_MAX);
    assert(map_frame_maps[frame] == map_current);
    assert(FileAddress(map_file) == low && file_address(id, low, high) == low);
    auto player = FileAddress(loaded_files[LOADED_PLAYER_FILES].data);
    auto limit = FileAddress(loaded_files[LOADED_PLAYER_FILES + 1].data);
    auto model = file_of_kind_address(FILE_MODEL, player, limit);
    auto motions = file_of_kind_address(FILE_MOTIONS, player, limit);
    auto own = file_of_kind_address(FILE_UNIT, player, limit);
    assert(model && motions && own);
    auto meshes = model_file_mesh_count(reinterpret_cast<ModelFile *>(model));
    auto keys = ngb::motion_key_sets(reinterpret_cast<void *>(motions));
    assert(meshes > 0 && keys && keys[0]);
    std::printf("Player files model %d meshes, slot %u\n", meshes,
                saved_game.player_set);
    auto base = map_file_base();
    auto end = low + loaded_directory->directory->files[id].size;
    assert(base >= low && base < end);
    auto offsets = map_sections[MAP_SECTION_EVENTS];
    unsigned count = 0, testing = 0;
    for (; offsets[count]; ++count) {
        assert(count < EVENTS);
        const auto &event = events[count];
        assert(unsigned(event.offset) == offsets[count]);
        assert(FileAddress(event.conditions) > base + offsets[count]);
        assert(event.actions > event.conditions &&
               FileAddress(event.actions) < end);
        assert(event.actions[-1] == EVENT_ACTIONS &&
               event.conditions[-1] == EVENT_CONDITIONS);
        testing += event.state == EVENT_TESTING;
    }
    assert(count && testing);
    auto camera = map_file_of_kind_address(frame, FILE_CAMERA_SCRIPT);
    assert(camera >= end && camera < high);
    auto *program = ngb::camera_program(reinterpret_cast<void *>(camera));
    std::printf("map %u bound %u events (%u testing), %d camera labels\n", id,
                count, testing, program ? program->label_count : 0);
    assert(program && program->label_count > 0);
}

// Isolated camera action and an isolated unload of the map's own range. The
// first shows admission and the actual pending request without inserting it
// into the authored event stream.
void check_map_requests(unsigned short id)
{
    const int frame = map_frame_current;
    const auto low = FileAddress(map_file);
    const auto high = low + LOADED_MAP_FILE_SIZE;
    const auto camera = map_file_of_kind_address(frame, FILE_CAMERA_SCRIPT);
    auto *program = ngb::camera_program(reinterpret_cast<void *>(camera));
    // The camera's task took its first turn before the map change.
    assert(camera_rig_is_used(camera_system.current));
    auto &rig = camera_system.rigs[camera_system.current];
    // The first room has asked for a camera, which the held task has not taken.
    rig.request_pending = 0;
    int label = program->label_count - 1;
    assert(!action_camera_program_run(ACTION_WAIT, label));
    assert(!rig.request_pending);
    assert(action_camera_program_run(ACTION_NOW, label));
    assert(rig.request_pending && rig.request_mode == CAMERA_MODE_SCRIPT);
    assert(rig.request.program == program && rig.request.index == label);
    assert(FileAddress(program->labels[label]) >= camera &&
           FileAddress(program->labels[label]) < high);
    camera_rig_reset(&rig);
    // RELOAD_RANGE marks every file kept. A simple UNLOAD_RANGE must
    // preserve it until map_frame_flip_load reuses this frame.
    assert(load_queue_unload_range(low, high));
    const auto start = Clock::now();
    while (load_queue_busy()) {
        assert(Clock::now() - start < std::chrono::seconds(5));
        device_step({});
    }
    assert(file_address(id, low, high) == low);
    assert(ngb::camera_program(reinterpret_cast<void *>(camera)) == program);
}

// What graphics_start leaves.
void check_display()
{
    assert(D3D__RenderState[D3DRS_COLORWRITEENABLE] == D3DCOLORWRITEENABLE_ALL);
    assert(D3D__RenderState[D3DRS_ZFUNC] == D3DCMP_LESSEQUAL);
    const auto &device = *D3D__pDevice;
    for (auto *surface :
         {device.buffers[0], device.buffers[1], device.depth_surface}) {
        D3DSURFACE_DESC desc{};
        D3DSurface_GetDesc(surface, &desc);
        assert(desc.Width == 720 && desc.Height == 480);
        assert(desc.Usage == (surface == device.depth_surface
                                  ? D3DUSAGE_DEPTHSTENCIL
                                  : D3DUSAGE_RENDERTARGET));
    }
}

// The display from the game's own start of it, and no more of the game. The
// boot stops at the black picture that graphics_start shows. No task has
// started and the disc has not been asked for anything, so these checks need
// none.
struct BootedDisplay {
    BootedDisplay()
    {
        connect_display();
        boot_game();
        check_display();
    }
    ~BootedDisplay()
    {
        ngb::end_game();
        ngb::release_display();
    }
};

// map_change waits for the Japanese subtitle bank in slot 1. Stop on the turn
// when slot 13 publishes it, before the movie.
void check_subtitle_bank()
{
    const auto start = Clock::now();
    const auto sounds = listener_changes.size();
    assert(!key_slot_is_loaded(SUBTITLE_KEY));
    bool waiting = false;
    do {
        assert(Clock::now() - start < std::chrono::minutes(5));
        device_step({});
        for (auto &slot : key_slots) {
            if (slot.id == SUBTITLE_KEY && slot.state == BANK_SLOT_WAITING) {
                waiting = true;
                assert(movie_playing < MOVIE_NONE);
                assert(tasks[MAP_TASK].wait == 1);
            }
        }
    } while (!key_slot_is_loaded(SUBTITLE_KEY));
    // The movie asks for silence first.
    assert(waiting && listener_changes.size() == sounds + 1);
    auto &slot = key_slots[3];
    assert(slot.id == SUBTITLE_KEY && slot.state == BANK_SLOT_LOADED);
    assert(file_address(slot.file, slot.buffer, slot.buffer_end) ==
           slot.buffer);
    assert(slot.buffer_end - slot.buffer == BANK_SLOT_BUFFER_SIZE);
    auto &bank = image_banks[slot.bank];
    assert(bank.loaded && FileAddress(bank.file) == slot.buffer);
    assert(bank.image_count && image_find(bank.first_image) == bank.images);
    assert(map_current == MAP_NONE && task_state(MAP_TASK));
    std::printf("movie request %u waiting for subtitle bank %u -> file %u, "
                "%d images\n",
                movie_playing, slot.bank, slot.file, bank.image_count);
}

// The files that every mode shares, and those of the new game's difficulty.
void check_play_files()
{
    const auto &disc = *mounted_disc;
    const auto id =
        DiscTables(disc).load_step_files.at(saved_game.difficulty).at(0);
    const auto expected = disc_file(disc, id);
    const auto &data = loaded_files[LOADED_DATA_FILE];
    assert(data.loaded && data.data == system_state.blocks[0].address);
    assert(data.size == file_block_size(id) &&
           data.size >= int(expected.size()));
    assert(!std::memcmp(data.data, expected.data(), expected.size()));
    const auto &heap = system_state.blocks[0];
    assert(loaded_files[LOADED_TOP].data <=
           static_cast<const std::byte *>(heap.address) + heap.size);
    const auto map = map_row_file(MAP_YASIKI_00, MAP_ROW_FILE);
    assert(map != FILE_KEY_NONE && file_kind(map) == FILE_MAP);
    const auto common = loaded_files[LOADED_COMMON_MOTIONS].data;
    assert(motion_key_set_find(MOTION_COMMON_FIRST, 0) ==
           ngb::motion_key_sets(common)[0]);
    const auto bank = disc_file(disc, COMMON_BANK_FILE);
    assert(!bank.empty() && bank.size() <= sizeof common_bank &&
           !std::memcmp(common_bank, bank.data(), bank.size()));
    assert(image_banks[0].loaded && image_banks[1].loaded && texts_loaded &&
           font_map_loaded);
    std::printf("difficulty %d -> source data file %d, %zu bytes, map row 0 "
                "file %u\n",
                saved_game.difficulty, id, expected.size(), map);
}
} // namespace

// Follow the change from New Game to play, from the turn that asked for it
// until slot 1 has started the other tasks of play.
void check_play_start()
{
    assert(game_mode == MODE_PLAY && game_mode_running == MODE_PLAY &&
           game_mode_before == MODE_NEW_GAME &&
           mode_files_state == MODE_FILES_RELEASE &&
           movie_playing == MOVIE_NONE);
    const bool japanese = console_language == XC_LANGUAGE_JAPANESE;
    assert((language == LANGUAGE_JAPANESE) == japanese);
    auto *device = D3D__pDevice;
    const auto references = [](const D3DSurface &surface) {
        return surface.Common & D3DCOMMON_REFCOUNT_MASK;
    };
    const auto &color = *device->buffers[0];
    const auto &depth = *device->depth_surface;
    const auto color_before = references(color);
    const auto depth_before = references(depth);
    const auto sounds = listener_changes.size();
    // Leave a palette bound. The game's image banks must let go of it.
    D3DResource palette{D3DCOMMON_TYPE_PALETTE | 1, 0, 0};
    D3DDevice_SetPalette(0, &palette);
    assert(device->palettes[0] == &palette &&
           (palette.Common & D3DCOMMON_INTREFCOUNT_MASK));
    // The menus had the upper part of the heap for their images.
    assert(file_heap_high() - file_heap_low() < LOADED_HEAP_SIZE);
    const auto start = Clock::now();
    do {
        assert(Clock::now() - start < std::chrono::minutes(5));
        device_step({});
    } while (tasks[MAP_TASK].function != map_task ||
             !task_state(play_tasks[0].task));

    assert(task_state(0) && tasks[0].function == game_main_loop);
    assert(loaded_directory->relocated && load_step_current == LOAD_STEPS);
    assert(game_mode_before == MODE_PLAY &&
           mode_files_state == MODE_FILES_LOADED);
    assert(file_heap_high() - file_heap_low() == LOADED_HEAP_SIZE);
    assert(image_banks[PLAY_IMAGES_BANK].loaded);
    check_play_files();
    // Stop after the children have each had their first turn, before the
    // next visit to slot 1 can enter map_change.
    assert(task_state(MAP_TASK) && tasks[MAP_TASK].wait == 1);
    assert(!device->palettes[0] &&
           !(palette.Common & D3DCOMMON_INTREFCOUNT_MASK));
    assert(map_current == MAP_NONE && map_next != MAP_NONE);
    assert(scene_count == SCENES_IN_PLAY && scene_current == SCENE_NONE);
    // Loading the common sound bank resets the sound, and so does play_begin.
    assert(listener_changes.size() == sounds + 2 &&
           listener_changes[sounds] == REVERB_DEFAULT &&
           listener_changes[sounds + 1] == REVERB_DEFAULT);
    unsigned children = 0;
    for (auto &child : play_tasks) {
        if (!child.function) {
            break;
        }
        auto &task = tasks[child.task];
        assert(task_state(child.task) && task.function == child.function);
        assert(task.wait == 1);
        ++children;
    }
    assert(children == PLAY_TASKS - 1);
    auto &actions = pad_actions[0];
    assert(actions.buttons[PAD_KEY_JUMP] & PAD_A);
    assert(actions.buttons_high[PAD_KEY_ATTACK - PAD_KEYS_LOW] & PAD_X);
    assert(effect_weapon_overlay_particles && focus_shadow_texture);
    // The boot, the display's start, the draw task's start and the end of the
    // startup movie have each asked for the AV pack.
    assert(av_requests >= 4);
    assert(saved_render_target == &color && saved_depth_buffer == &depth);
    // Each start of frame_task takes a reference of both and keeps it. The map
    // behind the title had one start before this.
    assert(references(color) == color_before + 1 &&
           references(depth) == depth_before + 1);
    assert(shadow_pixel_shader && vertex_uploads.size() == RECEIVER_SHADERS);
    for (unsigned i = 0; i < RECEIVER_SHADERS; ++i) {
        assert(vertex_uploads[i] == shadow_program_slots[i]);
        assert(shadow_vertex_shaders[i] & 1);
        auto *shader =
            reinterpret_cast<VertexShader *>(shadow_vertex_shaders[i] - 1);
        assert(shader->length && shader->references == 1);
        // NV097_SET_TRANSFORM_PROGRAM, 0xb00, brings up to eight steps.
        const auto *slot = device->program[vertex_uploads[i]];
        const auto *end = slot + shader->length * std::size(device->program[0]);
        for (const auto *words = shader->commands; *words;) {
            const unsigned command = *words++, count = PUSH_COUNT(command);
            if (PUSH_METHOD(command) == 0xb00) {
                assert(!std::memcmp(slot, words, count * sizeof(*words)));
                slot += count;
            }
            words += count;
        }
        assert(slot == end);
    }
    std::printf("map_task -> play_begin -> %u play tasks, %zu shadow programs, "
                "map %u pending\n",
                children, vertex_uploads.size(), map_next);
    play_allocations = device_allocations();
    if (synthetic_starts) {
        synthetic_starts->choose();
    }
    check_writes_refused();
    if (japanese) {
        check_screen_files(*mounted_disc);
        if (saved_game.difficulty) {
            check_subtitle_bank();
        }
    }
}

namespace
{
// Isolated first dispatch after stage creation. Capture addresses, not
// copies of the world. Check the source's choices against the packed slots.
void check_pieces(int difficulty)
{
    std::unordered_map<StagePiece *, const unsigned *> raw;
    for (auto &stage : stages) {
        if (!stage.used) {
            continue;
        }
        for (unsigned i = 0; i < stage.count; ++i) {
            auto &piece = stage.pieces[i];
            if (piece.used) {
                raw.emplace(&piece, static_cast<const unsigned *>(piece.data));
            }
        }
    }
    draw_queue_reset();
    pieces_run();
    StagePiece *light = nullptr;
    unsigned flocks = 0, birds = 0, glares = 0, jets = 0, bounded = 0,
             shared = 0;
    auto base = map_file_base();
    std::unordered_map<unsigned, CameraBoxes *> bounds;
    std::unordered_map<unsigned, int *> mesh_lists;
    for (auto [p, bytes] : raw) {
        if (p->kind == PIECE_FLOCK) {
            auto *state = p->flock;
            assert(bytes && !bytes[0] && state->started && !p->shown);
            assert(FileAddress(state->flock) == base + bytes[1] &&
                   state->frames == bytes[2]);
            assert(FileAddress(state->meshes) == base + bytes[3] &&
                   state->flock->started);
            auto [it, added] = mesh_lists.emplace(bytes[3], state->meshes);
            assert(it->second == state->meshes);
            assert(ngb::bind_flock(reinterpret_cast<Pack *>(map_file), bytes) ==
                   state);
            birds += state->flock->count;
            ++flocks;
        } else if (p->kind == PIECE_GLARE) {
            auto *glare = p->glare;
            assert(bytes && !bytes[0] && glare->relocated && !p->shown);
            assert(FileAddress(glare->flares) == base + bytes[1]);
            assert(FileAddress(glare->bounds) ==
                   (bytes[2] ? base + bytes[2] : 0));
            assert(glare->reports[0] == bytes[3] &&
                   glare->reports[1] == bytes[4]);
            light = p;
            ++glares;
        } else if (p->kind == PIECE_OCP2) {
            auto &request = *p->ocp2;
            assert(bytes && !bytes[4] && request.relocated &&
                   request.count == bytes[6]);
            assert(request.index == int(bytes[7]) &&
                   request.kind == int(bytes[9]));
            if (request.kind == OCP2_JETS) {
                assert(request.jet && request.jet->period &&
                       request.jet->relocated);
                assert(request.entry && request.entry->relocated &&
                       request.entry->count >= request.count);
                assert(request.entry->draws && request.entry->jets);
                auto *source =
                    reinterpret_cast<const unsigned *>(base + bytes[10]);
                assert(FileAddress(request.jet->modes) == base + source[58]);
                ++jets;
            }
            if (bytes[12]) {
                assert(request.boxes && request.boxes->relocated);
                auto [it, added] = bounds.emplace(bytes[12], request.boxes);
                assert(it->second == request.boxes);
                shared += !added;
                ++bounded;
            } else {
                assert(!request.boxes);
            }
        }
    }
    if (difficulty) {
        assert(flocks == 3 && birds == 17 && mesh_lists.size() == 1 &&
               glares == 1);
        assert(jets == 6 && bounded == 5 && shared == 4);
    } else {
        assert(!flocks && !glares && !jets && !bounded);
    }
    std::printf(
        "Stage pieces %u flocks (%u birds, %zu mesh lists), %u glare effects, "
        "%u jets, %u bounded (%u shared)\n",
        flocks, birds, mesh_lists.size(), glares, jets, bounded, shared);
    draw_queue_reset();
    for (int i = 0; light && i < STAGES; ++i) {
        auto &stage = stages[i];
        if (light >= stage.pieces && light < stage.pieces + STAGE_PIECES) {
            check_glare(stage, i, int(light - stage.pieces));
        }
    }
}

} // namespace

// Follow the first stage of play from what map_change has built. The caller
// stands at the chapter's prompt, where play is held and no task of it has
// stepped the stage. The run ends here, so the isolated parts may leave the
// world as they please.
void check_stage_start()
{
    assert(map_state == MAP_STATE_STARTING && play_hold == PLAY_TASKS_HELD &&
           world_paused && map_current == MAP_YASIKI_00);
    const auto file = map_row_file(MAP_YASIKI_00, MAP_ROW_FILE);
    const auto bytes = disc_file(*mounted_disc, file);
    const unsigned first =
        ngb::content::PackView(bytes).bounded_entry(0).value().u32(
            MAP_SECTION_STAGE * 4);
    check_map(file);
    assert(loaded_files[LOADED_MODEL].data && effect_weapon_overlay_particles);
    const auto &player = units[0];
    std::printf("Source map %u, player family %u kind %u stage %u "
                "position %.4f %.4f %.4f\n",
                map_current, player.family, player.kind, player.stage,
                player.position[0], player.position[1], player.position[2]);
    assert(player.family == UNIT_CHARACTER && player.file &&
           player.motion_file && player.model);
    assert(uintptr_t(map_sections[MAP_SECTION_STAGE]) == first);
    assert(player.stage == first);
    auto slot = stage_find(player.stage);
    assert(slot < STAGES && stages[slot].used);
    unsigned triangles = 0, eligible = 0, reported = 0;
    unsigned placed = 0, edges = 0, loaded = 0, setups = 0, roster = 0;
    for (const auto &stage : stages) {
        if (!stage.used) {
            continue;
        }
        std::printf("resident stage %u pieces %u\n", stage.id, stage.count);
        assert(stage.model && stage.collision && stage.count <= STAGE_PIECES);
        for (unsigned i = 0; i < stage.count; ++i) {
            if (!stage.pieces[i].used) {
                continue;
            }
            auto &piece = stage.collision->pieces[i];
            assert(piece.placed && std::isfinite(piece.box.corner.y));
            auto *mesh =
                model_collision_mesh(stage.model, stage.pieces[i].mesh);
            if (mesh) {
                assert(piece.edge_first <= piece.edge_end &&
                       piece.edge_end <= STAGE_EDGES);
                reported += piece.edge_end - piece.edge_first;
                auto *group = mesh->groups;
                for (unsigned k = 0; k < mesh->group_count; ++k) {
                    triangles += group->triangle_count;
                    if (edge_block_index(group->kind) != 0xff) {
                        eligible += group->triangle_count;
                    }
                    group = reinterpret_cast<CollisionMeshGroup *>(
                        reinterpret_cast<char *>(mesh) + group->next);
                }
            } else {
                assert(piece.edge_first == EDGE_NONE &&
                       piece.edge_end == EDGE_NONE);
            }
            ++placed;
        }
        for (auto &edge : stage.collision->edges) {
            edges += bool(edge.used);
        }
    }
    for (unsigned i = 0; i < ROOMS; ++i) {
        auto &room = rooms[i];
        if (room.loaded && room.other_room == ROOM_NONE) {
            assert(!std::memcmp(
                &room.bounds,
                ngb::room_bounds(reinterpret_cast<Pack *>(map_file), i),
                sizeof(AxisBox)));
            ++loaded;
        }
    }
    for (auto &group : groups) {
        if (group.state && group.file) {
            assert(group_for_id(group.id) == &group);
            ++setups;
        }
    }
    for (auto &unit : units) {
        roster += unit.family != UNIT_NO_FAMILY;
    }
    std::printf("loaded rooms %u, placed collision boxes %u, edges %u, file "
                "groups %u, units %u\n",
                loaded, placed, edges, setups, roster);
    std::printf("collision triangles %u, in edge-producing groups %u, edges "
                "reported %u\n",
                triangles, eligible, reported);
    assert(placed && triangles && loaded && setups && roster);
    assert(edges == reported && (eligible || !edges));
    assert(!group_setup_missed);
    unsigned programs = 0;
    for (auto &pair : shader_pairs) {
        if (!pair.references || !pair.function) {
            continue;
        }
        assert(pair.vertex_shader & 1);
        auto *shader = reinterpret_cast<VertexShader *>(pair.vertex_shader - 1);
        auto size = device_allocations().at(shader);
        assert(size >= sizeof(*shader) + shader->size * sizeof(unsigned));
        assert(shader->references && shader->length == pair.function[0] >> 16);
        assert(shader->commands[shader->size] == 0);
        ++programs;
    }
    assert(programs && device_allocations().size() > play_allocations.size());
    check_pieces(saved_game.difficulty);
    check_swarm_objects();
    check_cancel_before_open();
    check_cancel();
    check_map_requests(file);
    release_reports();
    units_and_stages_reset();
    assert(device_allocations() == play_allocations);
    for (auto &unit : units) {
        assert(unit.family == UNIT_NO_FAMILY);
    }
    for (auto &stage : stages) {
        assert(!stage.used);
    }
}

void check_disc_title(BootRun run)
{
    extern void check_title(const ngb::Profile &, BootRun);
    extern void make_damaged_settings(const char *path, bool order);
    TemporaryProfile folder;
    if (run == BootRun::DamagedSettings || run == BootRun::DamagedOrder) {
        // Settings that are read or reset go to the display's brightness.
        const BootedDisplay display;
        make_damaged_settings(folder.path.c_str(),
                              run == BootRun::DamagedOrder);
    }
    if (start_profile) {
        std::filesystem::copy_file(start_profile, folder.path);
    }
    {
        ngb::Profile profile(profile_path ? profile_path : folder.path.c_str());
        ngb::FileUsage usage{};
        ngb::file_usage = &usage;
        connect_display();
        boot_game();
        check_display();
        check_title(profile, run);
        release_game();
        ngb::file_usage = nullptr;
        std::printf("Peak reads %u, blocks %u, refused %u, last file %u\n",
                    usage.most_reads, usage.most_blocks, usage.refused,
                    usage.last_file);
        assert(!usage.refused);
    }
    if (kept_profile) {
        std::filesystem::copy_file(
            folder.path, kept_profile,
            std::filesystem::copy_options::overwrite_existing);
    }
}

void check_disc_profile()
{
    const BootedDisplay display;
    check_profile_storage();
}

void check_disc_pixels()
{
    const BootedDisplay display;
    extern void check_screen_pixels();
    // The first frame sets the states that graphics_start left to its cache.
    frame_game_begin();
    check_screen_pixels();
}

void check_disc_vertices()
{
    const BootedDisplay display;
    extern void check_strip_vertices();
    // The first frame sets the states that graphics_start left to its cache.
    frame_game_begin();
    check_strip_vertices();
}

// Let game_systems_init make the pools that the models need, and bind every
// model of the disc beside the first turn of the game.
void check_booted_models()
{
    TemporaryProfile folder;
    ngb::Profile profile(folder.path.c_str());
    connect_display();
    boot_game();
    device_step({});
    assert(cloth_heap && material_fades && material_fade_capacity);
    const auto turn = system_state.frame_count;
    check_disc_models(*mounted_disc);
    system_state.frame_count = turn;
    // The game goes on from there. Once it has drawn, it can be taken down.
    const auto start = Clock::now();
    do {
        assert(Clock::now() - start < std::chrono::minutes(5));
        device_step({});
    } while (!task_state(SCREENS_TASK) || !task_state(DRAW_TASK));
    // A load cover over a captured screen asks for a clear of the copy. The
    // game never releases the surface that it clears by.
    screen_flags |= SCREEN_CAPTURED;
    screen_clear_pending = 1;
    screen_captures_queue();
    device_step({});
    assert(!screen_clear_pending);
    // A shock wave writes the colors and the points behind it into a buffer.
    const auto written = [](D3DResource *buffer) {
        return buffer && std::memcmp(vertex_buffer_data(buffer),
                                     ripple_strip_vertices,
                                     sizeof(ripple_strip_vertices));
    };
    while (!std::ranges::any_of(screen_ripples[0].buffers, written)) {
        assert(Clock::now() - start < std::chrono::minutes(5));
        ripple_start_long(&matrix_base);
        device_step({});
    }
    release_game();
}

// Play every stream of the disc between two turns of the title, through the
// library and the archives that the game itself has started.
void check_booted_streams()
{
    TemporaryProfile folder;
    ngb::Profile profile(folder.path.c_str());
    connect_display();
    boot_game();
    wait_title();
    tracks_release();
    stream_sounds_release_all(0);
    sound_stop_all();
    channels_update();
    assert(!ngb::stream_buffers_open());
    const auto table = loaded_files[LOADED_SOUND_TABLE].data;
    check_disc_streams();
    loaded_files[LOADED_SOUND_TABLE].data = table;
    device_step({});
    release_game();
}
