// Run the swarms of the disc's object files through their own features.
#include "disc_input.h"
#include "held_tasks.h"
#include "camera/view.h"
#include "content/pack.h"
#include "file/load.h"
#include "file/list.h"
#include "file/rows.h"
#include "game/frame.h"
#include "game/play.h"
#include "game/world.h"
#include "map/map.h"
#include "model/file.h"
#include "model/material.h"
#include "model/mesh.h"
#include "model/model.h"
#include "object/command.h"
#include "object/feature.h"
#include "object/object.h"
#include "object/state.h"
#include "object/swarm.h"
#include "pack_bindings.h"
#include "render/draw_queue.h"
#include "render/state_cache.h"
#include "system/main.h"
#include "system/task.h"
#include "unit/remove.h"
#include "unit/unit.h"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <set>
#include <vector>

extern PhaseHandlers feature_handlers[FEATURE_KINDS];
extern void begin_draw_frame();

namespace
{
using ngb::content::PackView;
constexpr int swarm_reset = 50, swarm_run = 51, swarm_emit = 52;

// Everything but the particles must stay as the disc has it. Only the loader's
// mark on the pack may differ.
void check_file(const PackView &source, std::span<const std::byte> disc,
                const ModelFile *file, const std::set<int> &swarms)
{
    auto live = std::vector<std::byte>(disc.size());
    std::memcpy(live.data(), file, live.size());
    std::copy_n(disc.begin() + offsetof(Pack, relocated), sizeof(int),
                live.begin() + offsetof(Pack, relocated));
    auto moves = source.bounded_entry(1).value();
    for (int offset : swarms) {
        const unsigned part = moves.u32(offset + 24);
        const size_t size = moves.u32(offset + 20) * sizeof(SwarmParticle);
        assert(size <= source.bounded_entry(part).value().size());
        std::copy_n(disc.begin() + source.offset(part), size,
                    live.begin() + source.offset(part));
    }
    assert(std::equal(disc.begin(), disc.end(), live.begin()));
}

// The step has listed each particle that is still in use, in order.
void check_shown(const Swarm &swarm)
{
    assert(swarm.shown_count <= swarm.particle_count);
    const SwarmParticle *last = nullptr;
    for (unsigned i = 0; i < swarm.shown_count; ++i) {
        auto *particle = swarm.shown[i];
        assert(particle >= swarm.particles &&
               particle < swarm.particles + swarm.particle_count &&
               particle > last && particle->start_life);
        last = particle;
    }
    for (unsigned i = 0; i < swarm.particle_count; ++i) {
        assert(!swarm.particles[i].life ||
               std::binary_search(swarm.shown, swarm.shown + swarm.shown_count,
                                  &swarm.particles[i]));
    }
}

int *features_of(const Unit &unit)
{
    const auto &state = object_states[unit.record];
    if (state.features[0] != FEATURES_LIST) {
        return nullptr;
    }
    return reinterpret_cast<int *>(
        model_file_section_1_at(unit.file, state.features[1]));
}
} // namespace

// Find the swarms in every move of one object file. Emit and step each on a
// slot of its own, held on every step of the longest emitter.
unsigned check_swarm_records(std::span<const std::byte> disc, ModelFile *file)
{
    PackView source(disc);
    auto moves = source.bounded_entry(1).value();
    auto &slot = units[0];
    auto &state = object_states[0];
    unit_reset(&slot);
    state = {};
    slot.record = 0;
    slot.file = file;
    std::set<int> swarms;
    // Other data can follow the last move's offset.
    for (unsigned move = 1; move * 4 < moves.size(); ++move) {
        const auto at = moves.u32(move * 4);
        if (!at) {
            continue;
        }
        if (at % 4 || at < move * 4 || size_t(at) + 64 >= moves.size()) {
            break;
        }
        slot.move = move;
        object_state_bind_move(&slot);
        auto *feature = features_of(slot);
        for (; feature && *feature != COMMANDS_END; feature += FEATURE_WORDS) {
            if (*feature >= swarm_reset && *feature <= swarm_emit) {
                swarms.insert(feature[1]);
            }
        }
    }
    if (!swarms.empty()) {
        assert(feature_handlers[swarm_reset].step == swarm_feature_reset &&
               feature_handlers[swarm_run].step == swarm_feature_step &&
               feature_handlers[swarm_emit].step == swarm_feature_emit);
        const auto paused = world_paused;
        world_paused = 0;
        unsigned end = 0;
        for (int offset : swarms) {
            int feature[FEATURE_WORDS] = {swarm_reset, offset};
            feature_handlers[swarm_reset].step(0, feature);
            const auto &swarm = *ngb::object_swarm(&file->pack, offset);
            for (unsigned i = 0; i < swarm.emitter_count; ++i) {
                end = (std::max)(end, swarm.emitters[i].end);
            }
        }
        check_file(source, disc, file, {});
        unsigned most = 0;
        for (state.move_steps = 0; state.move_steps <= end;
             ++state.move_steps) {
            for (int kind : {swarm_emit, swarm_run}) {
                for (int offset : swarms) {
                    int feature[FEATURE_WORDS] = {kind, offset};
                    feature_handlers[kind].step(0, feature);
                }
            }
            for (int offset : swarms) {
                const auto &swarm = *ngb::object_swarm(&file->pack, offset);
                check_shown(swarm);
                most = (std::max)(most, swarm.shown_count);
            }
        }
        assert(most);
        check_file(source, disc, file, swarms);
        std::printf("Object file with %zu swarms, %u steps, at most %u "
                    "particles drawn\n",
                    swarms.size(), end + 1, most);
        world_paused = paused;
    }
    state = {};
    slot.file = nullptr;
    unit_reset(&slot);
    return unsigned(swarms.size());
}

// Load the two kinds that have swarms through the data file's own rows, make
// each by object_make and draw it. The fixture, not a map, chooses the place,
// the move that emits and the camera.
void check_swarm_objects()
{
    constexpr unsigned short kinds[] = {0xca, 0xcb};
    constexpr unsigned char emitting_move = 2;
    using Clock = std::chrono::steady_clock;
    const auto paused = world_paused;
    world_paused = 0;
    for (auto kind : kinds) {
        const auto files = *kind_row(ROW_CHOSEN, UNIT_OBJECT, kind);
        file_list_clear(&load_list);
        file_list_add_kind_row(&load_list, UNIT_OBJECT, kind, ROW_CHOSEN);
        assert(load_list.count >= 2);
        // Units only bind blocks that are kept.
        assert(
            load_queue_kept_list(FILE_KEY_NONE, map_current, units[0].stage));
        const auto start = Clock::now();
        while (load_queue_busy()) {
            assert(Clock::now() - start < std::chrono::seconds(15));
            device_step({});
        }
        const OnlyTasks drawing{DRAW_TASK};
        ObjectPlacement placement;
        object_placement_reset(&placement);
        placement.kind = kind;
        placement.move = emitting_move;
        placement.stage = units[0].stage;
        placement.room = units[0].room;
        std::copy_n(units[0].position, 3, placement.position_floats);
        const int index = object_make(&placement);
        assert(index < UNITS);
        auto &unit = units[index];
        std::set<int> swarms;
        for (auto *f = features_of(unit); *f != COMMANDS_END;
             f += FEATURE_WORDS) {
            assert(*f == swarm_emit || *f == swarm_run);
            swarms.insert(f[1]);
        }
        // Each part of each of a swarm's meshes draws every particle.
        struct Drawn {
            const Swarm *swarm;
            unsigned parts;
        };
        std::vector<Drawn> drawn;
        for (int offset : swarms) {
            auto *swarm = ngb::object_swarm(&unit.file->pack, offset);
            unsigned parts = 0;
            for (unsigned i = 0; i < swarm->mesh_count; ++i) {
                if (swarm->meshes[i] != -1) {
                    auto *mesh = model_mesh(unit.model, swarm->meshes[i]);
                    assert(mesh->sphere.w == 100.0F);
                    parts += mesh->part_count;
                }
            }
            assert(parts);
            drawn.push_back({swarm, parts});
        }
        unsigned most = 0, strips = 0, frames = 0;
        // File 1107 stops emitting after step 100.
        for (unsigned step = 0; step <= 100; ++step) {
            ++system_state.frame_count;
            begin_draw_frame();
            camera.target = camera.position = placement.position;
            camera.position.z += 10;
            camera.angle_x = camera.angle_y = 0;
            matrix_look_at(&camera_matrices.view, &camera.position,
                           &camera.target, 0);
            camera_projection_update();
            view_set_cached(&camera_matrices.view);
            object_features_step(index);
            object_state_step(index);
            object_features_queue(index);
            const auto before = submitted_strips();
            tasks_run();
            unsigned expected = 0;
            for (auto [swarm, parts] : drawn) {
                check_shown(*swarm);
                expected += swarm->shown_count * parts;
                most = (std::max)(most, swarm->shown_count);
            }
            assert(submitted_strips() - before == expected);
            strips += expected;
            frames += expected != 0;
        }
        assert(frames);
        std::printf("Object kind %#x file %u, %zu swarms, %u frames drew %u "
                    "strips, at most %u particles\n",
                    kind, files.files[UNIT_ROW_FILE], drawn.size(), frames,
                    strips, most);
        unit_remove_object(index, &unit);
        assert(unit.family == UNIT_NO_FAMILY);
    }
    world_paused = paused;
}
