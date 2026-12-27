// Run records that hold 32-bit offsets through the source that follows them.
// The bytes are the disc's. The test chooses the stage, the units and which
// tasks take turns, so nothing here shows that play reaches a record.
#include "disc_files.h"
#include "disc_input.h"
#include "disc_picture.h"
#include "disc_read.h"
#include "disc_starts.h"
#include "held_tasks.h"
#include "source_frame.h"
#include "camera/view.h"
#include "content/disc.h"
#include "content/pack.h"
#include "effect/water.h"
#include "file/block.h"
#include "file/directory.h"
#include "file/load.h"
#include "file/pack.h"
#include "file/rows.h"
#include "game/play.h"
#include "item/file.h"
#include "item/state.h"
#include "item/table.h"
#include "item/unit.h"
#include "map/ids.h"
#include "map/room.h"
#include "model/file.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "model_bindings.h"
#include "motion/motion.h"
#include "object/command.h"
#include "object/feature.h"
#include "object/object.h"
#include "object/state.h"
#include "object/swarm.h"
#include "pack_bindings.h"
#include "render/draw_queue.h"
#include "render/frame_task.h"
#include "render/vertex_buffer_pool.h"
#include "scene/scene.h"
#include "stage/ids.h"
#include "stage/piece.h"
#include "stage/stage.h"
#include "system/main.h"
#include "system/task.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include <d3d8.h>
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <vector>

extern void camera_view_update();
extern PtwvPoint ptwv_empty_point;
extern char ptwv_empty_group[];

namespace
{
using Bytes = std::vector<std::byte>;
using ngb::content::Disc;
using ngb::content::PackView;
using ngb::content::Record;

// The tasks of play that a check runs. Every other one stays held.
int slot_of(void (*function)())
{
    const auto task = std::find_if(
        std::begin(play_tasks), std::end(play_tasks),
        [&](const auto &task) { return task.function == function; });
    assert(task != std::end(play_tasks) && task_state(task->task));
    return task->task;
}

// The stage that map_change has built. The caller stands at the prompt.
Stage &started_stage(unsigned short map, unsigned short stage)
{
    assert(map_current == map && play_hold == PLAY_TASKS_HELD);
    const auto slot = stage_find(stage);
    assert(slot < STAGES && stages[slot].used);
    return stages[slot];
}

// The features of an object's moves name its swarms. A move table has no
// length, so stop at its first move or at a word that cannot be one.
std::set<unsigned> swarms_of(Record section)
{
    std::set<unsigned> found;
    size_t end = section.size();
    for (size_t at = 0; at < end; at += 4) {
        const size_t move = section.u32(at);
        if (!move) {
            continue;
        }
        if (move % 4 || move + 56 > section.size()) {
            break;
        }
        end = (std::min)(end, move);
        const auto entry =
            move + (section.u32(move) & OBJECT_MOVE_RULES ? 8 : 0);
        if (section.u32(entry + 32) != FEATURES_LIST) {
            continue;
        }
        for (size_t list = section.u32(entry + 36);
             section.u32(list) != COMMANDS_END; list += FEATURE_WORDS * 4) {
            const auto kind = section.u32(list);
            assert(kind < FEATURE_KINDS);
            if (kind >= 50 && kind <= 52) {
                found.insert(section.u32(list + 4));
            }
        }
    }
    return found;
}

// The game points a swarm at its tables when it makes the object.
void compare(const Swarm &swarm, const Bytes &original, const std::byte *live,
             unsigned offset, bool placed)
{
    const PackView view(original);
    const auto section = view.bounded_entry(1).value();
    const auto row = section.slice(offset, 60);
    const auto base = live + view.offset(1);
    const auto at = [](const void *pointer) {
        return static_cast<const std::byte *>(pointer);
    };
    assert(FileAddress(live) > UINT32_MAX);
    assert(!std::memcmp(&swarm, row.bytes().data(), 32));
    if (placed) {
        assert(at(swarm.kind) == base + row.u32(0));
        assert(at(swarm.emitters) == base + row.u32(8));
        assert(at(swarm.meshes) == base + row.u32(16));
        assert(at(swarm.particles) == live + view.offset(row.u32(24)));
    } else {
        assert(!swarm.kind && !swarm.emitters && !swarm.meshes &&
               !swarm.particles);
    }
    // The file has a slot of 4 bytes for each pointer.
    const auto slots = view.bounded_entry(row.u32(28)).value();
    assert(slots.size() >= swarm.particle_count * 4 &&
           slots.size() < swarm.particle_count * sizeof(SwarmParticle *));
    const auto list = at(swarm.shown);
    assert(list && (list >= live + original.size() || list < live));
}

// Only the pack's mark and the particles may change in the file.
void check_object_bytes(const Bytes &original, const std::byte *live,
                        const std::set<unsigned> &offsets)
{
    const PackView view(original);
    const auto section = view.bounded_entry(1).value();
    std::vector<bool> written(original.size());
    std::fill_n(written.begin() + 8, 4, true);
    for (auto offset : offsets) {
        const auto entry = section.u32(offset + 24);
        std::fill_n(written.begin() + view.offset(entry),
                    view.bounded_entry(entry).value().size(), true);
    }
    for (size_t i = 0; i < original.size(); ++i) {
        assert(written[i] || live[i] == original[i]);
    }
}

// Bind every swarm on the disc, and tell which object kinds have one.
std::map<unsigned, std::set<unsigned>> check_swarm_files(const Disc &disc)
{
    std::map<unsigned, std::set<unsigned>> found;
    unsigned objects = 0, records = 0;
    const auto &files = disc.directory().files;
    for (size_t id = 0; id < files.size(); ++id) {
        if (files[id].kind != FILE_PACK_14 || !files[id].size) {
            continue;
        }
        ++objects;
        const auto original = disc_file(disc, id);
        const auto section = PackView(original).bounded_entry(1).value();
        const auto offsets = swarms_of(section);
        if (offsets.empty()) {
            continue;
        }
        auto bytes = original;
        auto *pack = reinterpret_cast<Pack *>(bytes.data());
        ngb::bind_object(pack, int(bytes.size()));
        pack_relocate(pack);
        for (auto offset : offsets) {
            auto *swarm = ngb::object_swarm(pack, int(offset));
            assert(ngb::object_swarm(pack, int(offset)) == swarm);
            compare(*swarm, original, bytes.data(), offset, false);
            assert(!swarm->running && !swarm->shown_count);
            ++records;
        }
        check_object_bytes(original, bytes.data(), offsets);
        ngb::release_object(pack);
        found.emplace(id, offsets);
    }
    std::printf("Bound %u swarms in %zu of %u object files\n", records,
                found.size(), objects);
    assert(records == 4 && found.size() == 2);
    return found;
}

// What the last step left to draw. Every live particle is on the list once.
void check_shown(const Swarm &swarm)
{
    const SwarmParticle *last = nullptr;
    for (unsigned i = 0; i < swarm.shown_count; ++i) {
        const auto *particle = swarm.shown[i];
        assert(particle >= swarm.particles &&
               particle < swarm.particles + swarm.particle_count);
        assert((reinterpret_cast<const char *>(particle) -
                reinterpret_cast<const char *>(swarm.particles)) %
                   sizeof(*particle) ==
               0);
        assert(particle > last && particle->scale == particle->scale);
        last = particle;
    }
    // The step also draws a particle whose life it just ended.
    for (unsigned i = 0; i < swarm.particle_count; ++i) {
        assert(!swarm.particles[i].life ||
               std::binary_search(swarm.shown, swarm.shown + swarm.shown_count,
                                  &swarm.particles[i]));
    }
}

// The camera's own task is held. This one takes the slot of the scenes, which
// have not started, and gives each turn the view that the test chose.
void keep_view()
{
    for (;;) {
        camera_view_update();
        task_leave(1);
    }
}

// Make one object that has swarms, and run its own moves through objects_task
// and motions_task. The test makes the object and asks for its move 4, which
// plays its motion and hands over to move 2. That move starts the particles.
void check_swarm_object(const Disc &disc, Stage &stage, unsigned kind,
                        unsigned id, const std::set<unsigned> &offsets)
{
    const auto original = disc_file(disc, id);
    ObjectPlacement placement;
    object_placement_reset(&placement);
    placement.kind = static_cast<unsigned short>(kind);
    placement.stage = stage.id;
    placement.position = stage.pieces[0].position;
    for (unsigned i = 0; i < ROOMS && placement.room == ROOM_NONE; ++i) {
        if (rooms[i].loaded && rooms[i].stage == stage.id) {
            placement.room = static_cast<unsigned char>(i);
        }
    }
    assert(placement.room != ROOM_NONE);
    const auto index = object_make(&placement);
    assert(index < UNITS && units[index].file && units[index].model);
    auto &unit = units[index];
    const auto *live = reinterpret_cast<const std::byte *>(unit.file);
    std::vector<Swarm *> swarms;
    for (auto offset : offsets) {
        swarms.push_back(ngb::object_swarm(&unit.file->pack, int(offset)));
        compare(*swarms.back(), original, live, offset, true);
    }
    unsigned parts = 0;
    for (auto *swarm : swarms) {
        for (unsigned i = 0; i < swarm->mesh_count; ++i) {
            if (swarm->meshes[i] >= 0) {
                auto *mesh = model_mesh(unit.model, swarm->meshes[i]);
                assert(mesh->sphere.w == 100.0F);
                parts += mesh->part_count;
            }
        }
    }
    assert(parts);

    // Stand off the object with its swarms in the middle of the view.
    camera.target = placement.position;
    camera.position = placement.position;
    camera.position.z += 10;
    camera.angle_x = camera.angle_y = camera.roll = 0;

    // The turns of play that these moves need. A move counts its steps from the
    // shift of the histories in slot 0, and ends with its motion.
    assert(!task_state(SCENE_TASK));
    task_start(SCENE_TASK, keep_view);
    const OnlyTasks moving{0, SCENE_TASK, slot_of(objects_task),
                           slot_of(motions_task), DRAW_TASK};
    const auto turn = [] {
        const auto before = submitted_strips();
        device_step({});
        return submitted_strips() - before;
    };
    world_paused = world_paused_before = 0;
    assert(!turn());
    for (auto *swarm : swarms) {
        assert(!swarm->running && !swarm->shown_count);
    }

    assert(object_move_request(static_cast<unsigned char>(index), 4));
    std::vector<unsigned> most(swarms.size());
    unsigned steps = 0, strips = 0;
    bool started = false;
    do {
        ++steps;
        const bool picture = steps == 60;
        if (picture) {
            picture_screen("swarm", 0);
        }
        const auto drawn = turn();
        unsigned expected = 0;
        bool shows = false;
        for (size_t i = 0; i < swarms.size(); ++i) {
            auto &swarm = *swarms[i];
            check_shown(swarm);
            most[i] = (std::max)(most[i], swarm.shown_count);
            shows |= swarm.shown_count != 0;
            for (unsigned j = 0; j < swarm.mesh_count; ++j) {
                if (swarm.meshes[j] >= 0) {
                    expected +=
                        model_mesh(unit.model, swarm.meshes[j])->part_count *
                        swarm.shown_count;
                }
            }
        }
        // One strip for each particle in each part of the swarm's meshes.
        assert(drawn == expected);
        if (picture) {
            assert(unit.move == 2);
            strips = drawn;
            assert(picture_take().draws().size() == strips);
        }
        started |= shows;
        if (started && !shows) {
            break;
        }
        assert(steps < 1000);
    } while (true);
    assert(started && strips);
    // The swarm stops itself once a turn finds nothing to draw.
    for (size_t i = 0; i < swarms.size(); ++i) {
        assert(most[i] && !swarms[i]->running);
        compare(*swarms[i], original, live, *std::next(offsets.begin(), i),
                true);
    }
    check_object_bytes(original, live, offsets);
    std::printf("object kind %#x file %u: %zu swarms ran %u steps and showed "
                "%u and %u particles at most, %u strips at step 60\n",
                kind, id, swarms.size(), steps, most.at(0), most.at(1), strips);
    if (kind == 0xcb) {
        // As native pointers these would have left the file's section.
        assert(most[0] * sizeof(SwarmParticle *) >
               PackView(original).bounded_entry(5).value().size());
    }
    object_release(&unit);
    task_end(SCENE_TASK);
}

void check_swarms(const Disc &disc)
{
    const auto found = check_swarm_files(disc);
    auto &stage = started_stage(MAP_SSATO_00, STG_SSATO_03);
    std::set<unsigned> covered;
    for (unsigned kind = 0; kind < OBJECT_NO_KIND; ++kind) {
        auto *row = kind_row(0, UNIT_OBJECT, static_cast<unsigned short>(kind));
        if (!row) {
            break;
        }
        const auto id = row->files[UNIT_ROW_FILE];
        if (found.contains(id)) {
            check_swarm_object(disc, stage, kind, id, found.at(id));
            covered.insert(id);
        }
    }
    assert(covered.size() == found.size());
}

struct WaterCounts {
    unsigned groups = 0, points = 0, vertices = 0, empty = 0;
};

// Follow the block's packed offsets beside the pointers the game uses.
template <class Visit>
void each_point(const PtwvBlock &block, Record item, Visit visit)
{
    const auto raw = item.tail(item.u32(16));
    assert(!std::memcmp(&block, raw.bytes().data(), 32));
    for (unsigned i = 0; i < block.group_count; ++i) {
        const auto *group = (&block.groups[0])[i];
        assert(raw.i32(32 + 4 * i) != PTWV_NONE);
        const auto packed = raw.tail(raw.u32(32 + 4 * i));
        assert(group->point_count == packed.u32(12));
        for (unsigned j = 0; j < group->point_count; ++j) {
            const auto *point = (&group->points[0])[j];
            if (packed.i32(16 + 4 * j) == PTWV_NONE) {
                assert(point == &ptwv_empty_point && !point->vertex_count);
                visit(point, nullptr);
            } else {
                const auto data = packed.tail(packed.u32(16 + 4 * j));
                visit(point, &data);
            }
        }
    }
}

std::optional<PackView> water_items(const Bytes &model)
{
    const PackView view(model);
    if (view.count() <= MODEL_SECTION_EXTRAS) {
        return {};
    }
    const auto extras = view.bounded_entry(MODEL_SECTION_EXTRAS);
    if (!extras) {
        return {};
    }
    const PackView list(extras->bytes());
    const auto items = list.count() > MODEL_EXTRA_PTWV
                           ? list.bounded_entry(MODEL_EXTRA_PTWV)
                           : std::nullopt;
    return items ? std::optional<PackView>(items->bytes()) : std::nullopt;
}

// Take a surface for every water block on the disc.
void check_water_files(const Disc &disc)
{
    const auto &files = disc.directory().files;
    WaterCounts seen;
    unsigned models = 0, blocks = 0;
    for (size_t id = 0; id < files.size(); ++id) {
        if (files[id].kind != FILE_MODEL || !files[id].size) {
            continue;
        }
        const auto original = disc_file(disc, id);
        const auto items = water_items(original);
        if (!items) {
            continue;
        }
        auto bytes = original;
        auto *file = reinterpret_cast<ModelFile *>(bytes.data());
        ngb::bind_model(file, int(bytes.size()));
        Model model{};
        model.file = file;
        const auto stage = std::make_unique<Stage>();
        stage->model = &model;
        for (unsigned i = 0; i < items->count(); ++i) {
            WaterSurfaceDesc desc{};
            desc.key = int(i);
            desc.grid = desc.mirror_id = desc.reflector_id = WATER_NONE;
            desc.ptwv = int(i);
            auto *surface = water_surface_take(stage.get(), &desc, 0);
            assert(surface && surface->block);
            const auto *block = surface->block;
            each_point(*block, items->bounded_entry(i).value(),
                       [&](const PtwvPoint *point, const Record *raw) {
                           if (!raw) {
                               ++seen.empty;
                               return;
                           }
                           const auto at =
                               raw->bytes().data() - original.data();
                           assert(reinterpret_cast<const std::byte *>(point) ==
                                  bytes.data() + at);
                           ++seen.points;
                           seen.vertices += unsigned(point->vertex_count);
                       });
            seen.groups += block->group_count;
            water_surface_drop(file, desc.key);
            // The game takes the same block again when the stage restarts.
            surface = water_surface_take(stage.get(), &desc, 0);
            assert(surface && surface->block == block);
            water_surface_drop(file, desc.key);
            ++blocks;
        }
        assert(bytes == original);
        ngb::release_model(file);
        ngb::model_bytes_replaced(bytes.data(), bytes.size());
        ++models;
    }
    std::printf("Bound %u water blocks of %u models, %u groups, %u points and "
                "%u empty, %u vertices\n",
                blocks, models, seen.groups, seen.points, seen.empty,
                seen.vertices);
    assert(blocks == 6 && models == 5 && seen.empty);
}

// Let the pieces of a stage with water move the surface for a while.
// map_change starts STG_SUIRO_05 beside it, which brings the ripple grid that
// the surfaces of STG_SUIRO_01 and _02 follow.
void check_water_stage(const Disc &disc, unsigned short id)
{
    auto &stage = started_stage(MAP_SUIRO_00, id);
    auto *file = stage.model->file;
    const auto original =
        disc_file(disc, stage_row(id)->files[STAGE_ROW_MODEL]);
    const auto items = water_items(original).value();
    unsigned surfaces = 0, forced = 0, moved = 0;
    std::vector<std::pair<WaterSurface *, unsigned>> placed;
    for (auto &surface : water_surfaces) {
        if (surface.used != 1 || surface.file != file || !surface.block) {
            continue;
        }
        ++surfaces;
        assert(ripple_grid_find(surface.grid));
        for (unsigned i = 0; i < stage.count; ++i) {
            auto &piece = stage.pieces[i];
            if (piece.kind != PIECE_WATER - 1 || !piece.data ||
                *piece.water_key != surface.key) {
                continue;
            }
            if (!piece.used) {
                stage_piece_use(&stage, static_cast<unsigned char>(i), true);
                ++forced;
            }
            placed.emplace_back(&surface, i);
        }
    }
    assert(surfaces && !placed.empty());
    const OnlyTasks stepping{slot_of(frame_task), DRAW_TASK};
    world_paused = 0;
    for (unsigned i = 0; i < 40; ++i) {
        device_step({});
    }
    // Two surfaces of one stage share their heights. Pause the wave so that
    // both meshes show the same one.
    world_paused = 1;
    device_step({});
    for (auto [surface, index] : placed) {
        auto &piece = stage.pieces[index];
        assert(piece.kind == PIECE_WATER);
        const auto *copies = piece.node->vertex_copies;
        assert(copies);
        auto *vertices = vertex_buffer_data(const_cast<D3DResource *>(
            &copies->copies[system_state.frame_count & 1]));
        const auto *heights = ripple_grid_find(surface->grid)->heights;
        // The descriptor's block is the item with the same head.
        bool matched = false;
        for (unsigned i = 0; i < items.count(); ++i) {
            const auto item = items.bounded_entry(i).value();
            if (std::memcmp(surface->block,
                            item.tail(item.u32(16)).bytes().data(), 32)) {
                continue;
            }
            matched = true;
            each_point(*surface->block, item,
                       [&](const PtwvPoint *, const Record *raw) {
                           for (unsigned k = 0; raw && k < raw->u32(16); ++k) {
                               const auto at = raw->u32(20 + 4 * k);
                               assert(at + 24 <= copies->size);
                               float y;
                               std::memcpy(&y, vertices + at + 4, sizeof(y));
                               const auto wave = heights[raw->u32(8)];
                               assert(y == raw->f32(0) + wave);
                               moved += wave != 0;
                           }
                       });
        }
        assert(matched);
    }
    std::printf("stage %#x: %u surfaces with a block, %zu pieces of them, %u "
                "forced, %u vertices off their rest height\n",
                id, surfaces, placed.size(), forced, moved);
    assert(moved);
}

// Mount each item's own file the way the load queue does, and ask the source
// about units that the test puts in play.
void check_disc_items(const Disc &disc)
{
    const std::vector<Unit> saved(units, units + UNITS);
    const std::vector<FileBlock> blocks(file_blocks, file_blocks + FILE_BLOCKS);
    std::set<unsigned> files, worded_kinds;
    unsigned items = 0, limited = 0, worded = 0;
    for (int id = 0; id < item_count; ++id) {
        const auto item = static_cast<unsigned short>(id);
        auto *row = kind_row(0, UNIT_ITEM, item);
        if (!row) {
            continue;
        }
        const auto file = row_file_resolve(
            UNIT_ITEM, item, row->files[UNIT_ROW_FILE], UNIT_ROW_FILE);
        if (file >= FILE_ID_LIMIT || !disc.directory().files[file].size) {
            continue;
        }
        const auto original = disc_file(disc, file);
        auto bytes = original;
        const auto section = PackView(original).bounded_entry(1).value();
        Load load;
        load_reset(&load);
        load.file = file;
        load.start = FileAddress(bytes.data());
        load.end = load.start + bytes.size();
        load.size = int(bytes.size());
        load.active = load.kept = load.unrecorded = 1;
        load_relocate(&load);
        assert(file_block_add(&load));
        const auto slot = file_block_find(load.start, load.end, FILE_KEY_ANY,
                                          FILE_KEY_ANY, file, 1);
        assert(slot != FILE_BLOCK_NONE &&
               file_blocks[slot].start == load.start);
        ++items;
        files.insert(file);

        auto &player = units[0];
        player.family = UNIT_CHARACTER;
        player.kind = 0;
        if (auto *entry = item_for(id);
            entry && entry->flags & ITEM_OWNER_LIMITED) {
            const auto parameters = section.u32(4 * ITEM_FILE_PARAMETERS);
            assert(parameters);
            const unsigned limit =
                section.u8(parameters + offsetof(ItemParameters, owner_limit));
            // The source compares after it counts a unit, so a limit of zero
            // stops at the first one like a limit of one.
            const unsigned stop = (std::max)(limit, 1U);
            assert(stop < ITEM_RECORDS);
            for (unsigned out = 0; out <= stop; ++out) {
                if (out) {
                    auto &unit = units[out];
                    unit.family = UNIT_ITEM;
                    unit.kind = item;
                    unit.record = static_cast<unsigned char>(out);
                    unit.carrier = UNIT_NONE;
                    item_states[out].owner = 0;
                }
                assert(item_units_at_limit(&player, item) == (out == stop));
                assert(item_file_last ==
                       reinterpret_cast<const void *>(
                           bytes.data() + PackView(original).offset(1)));
            }
            for (unsigned out = 1; out <= stop; ++out) {
                units[out] = saved[out];
            }
            ++limited;
        }

        // The first pair of a unit kind gives its word. FFFF ends the list.
        std::map<unsigned, size_t> pairs;
        if (const size_t list = section.u32(4 * ITEM_FILE_KIND_WORDS)) {
            for (size_t at = list; section.u16(at) != 0xffff; at += 4) {
                pairs.emplace(section.u16(at), at + 2);
            }
            ++worded;
        }
        for (auto [kind, at] : pairs) {
            player.kind = static_cast<unsigned short>(kind);
            const auto word = section.u16(at);
            assert(item_word_for_unit(0, item) == word);
            // The disc's words are all 0. Put another in the mounted copy, so
            // that an answer of 0 for every kind on the list cannot pass.
            const auto other = static_cast<unsigned short>(word + 0x1234 + id);
            std::memcpy(bytes.data() + PackView(original).offset(1) + at,
                        &other, sizeof(other));
            assert(item_word_for_unit(0, item) == other);
            worded_kinds.insert(kind);
        }
        player.kind = 0xfffe;
        assert(item_word_for_unit(0, item) == ITEM_WORD_NONE);
        player = saved[0];
        file_block_release(&file_blocks[slot]);
    }
    std::printf("Mounted %zu files of %u items. %u items stopped at their "
                "owner's limit. %u have words, for %zu unit kinds in all\n",
                files.size(), items, limited, worded, worded_kinds.size());
    assert(limited && !worded_kinds.empty());
    // The game's own files must still be the only ones mounted.
    for (int i = 0; i < FILE_BLOCKS; ++i) {
        assert(file_blocks[i].used == blocks[i].used &&
               file_blocks[i].start == blocks[i].start);
    }
}
} // namespace

// The swarms and the water of every file on the disc, without a game.
void check_disc_records(const Disc &disc)
{
    check_swarm_files(disc);
    check_water_files(disc);
}

// Synthetic. The items need the rows of the data file and an empty world, which
// play_begin has just left. The swarms and the water need a stage each.
void choose_record_start()
{
    check_disc_items(*mounted_disc);
    write_start(MAP_SSATO_00, STG_SSATO_03);
}

void check_forced_records()
{
    const auto &disc = *mounted_disc;
    check_swarms(disc);
    for (unsigned short stage : {0xf, 0x10, 0x11, 0x19}) {
        start_again(MAP_SUIRO_00, stage);
        check_water_stage(disc, stage);
    }
}
