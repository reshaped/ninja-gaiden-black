#include "content_placements.h"
#include "disc_files.h"
#include "disc_input.h"
#include "disc_read.h"
#include "disc_starts.h"
#include "held_tasks.h"
#include "camera/view.h"
#include "content/disc.h"
#include "file/block.h"
#include "file/directory.h"
#include "file/loaded.h"
#include "file/pack.h"
#include "file/rows.h"
#include "game/play.h"
#include "map/data.h"
#include "map/file.h"
#include "map/frame.h"
#include "map/map.h"
#include "model/file.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "model_bindings.h"
#include "pack_bindings.h"
#include "render/draw_queue.h"
#include "render/frame_task.h"
#include "stage/dispatch.h"
#include "stage/piece.h"
#include "stage/piece/bubbles.h"
#include "stage/piece/fs01.h"
#include "stage/piece/levels.h"
#include "stage/piece/motion.h"
#include "stage/piece/particles.h"
#include "stage/piece/weather.h"
#include "stage/stage.h"
#include "system/main.h"
#include "system/task.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>
#include <vector>

struct BblEntry;
struct PieceGroupMember;
struct SwaySettings;

// The tables the source binds with. Their structs stay in its own files, so
// this test finds each field by its place in the packed record.
template <class T, unsigned N> using Table = const ngb::PackedRecord<T, N>;
extern Table<PieceGroup, 1> piece_group_record;
extern Table<PieceGroupMember, 1> piece_group_member_record;
extern Table<SwayState, 2> sway_state_record;
extern Table<SwaySettings, 1> sway_settings_record;
extern Table<FogChanger, 2> fog_changer_record;
extern Table<DistanceLevel, 2> distance_level_record;
extern Table<LevelPoints, 4> level_points_record;
extern Table<FlakeSet, 5> flake_set_record;
extern Table<StreakArea, 3> streak_area_record;
extern Table<CameraSway, 2> camera_sway_record;
extern Table<Fs01Request, 4> fs01_request_record;
extern Table<PieceParticleKind, 1> particle_kind_record;
extern Table<BblRequest, 3> bbl_request_record;
extern Table<BblEntry, 1> bbl_entry_record;

extern PieceParticleEntry *fs01_entry_find(Fs01Request *, Stage *);
extern BblEntry *bubbles_entry_find(BblRequest *, Stage *);

namespace
{
using Bytes = std::vector<std::byte>;
using ngb::PackedLayout;
using ngb::PackedWords;
using ngb::content::PackView;
using ngb::content::Record;

// Half-open ranges of packed offsets.
struct Range {
    unsigned first, end;
};

struct Shape {
    const char *name;
    PackedLayout layout;
    int flag; // The word the source sets once it has relocated the record.
    std::vector<Range> state; // Other words that the source writes.
};

template <class T, unsigned N> PackedLayout layout_of(Table<T, N> &table)
{
    PackedLayout layout{table.pointers, N, table.bytes, 0};
    PackedWords word(layout);
    while (!word.done()) {
        word.advance();
    }
    layout.native_bytes = (word.native + 7) & ~7U;
    return layout;
}

const Shape group{"group", layout_of(piece_group_record), 0, {}};
const Shape member{"member", layout_of(piece_group_member_record), -1, {}};
const Shape wobble{"wobble",
                   layout_of(wobble_state_record),
                   0,
                   {{32, 36}, {48, 60}, {80, 144}}};
const Shape sway{"sway", layout_of(sway_state_record), 0, {{20, 24}}};
const Shape sway_settings{
    "sway settings", layout_of(sway_settings_record), 16, {}};
const Shape fog{"fog change", layout_of(fog_changer_record), 0, {{20, 56}}};
const Shape level{"level", layout_of(distance_level_record), 0, {{20, 48}}};
const Shape points{"level points", layout_of(level_points_record), 1192, {}};
const Shape flakes{"flakes", layout_of(flake_set_record), 0, {{40, 48}}};
const Shape streaks{"streaks", layout_of(streak_area_record), 0, {}};
const Shape camera_sway{"camera sway", layout_of(camera_sway_record), 0, {}};
const Shape fs01{
    "fs01", layout_of(fs01_request_record), 16, {{0, 16}, {56, 64}}};
const Shape particle_kind{
    "particle kind", layout_of(particle_kind_record), 16, {}};
const Shape bubbles{
    "bubbles", layout_of(bbl_request_record), 16, {{0, 16}, {72, 80}}};

const Shape *shape_for(unsigned kind)
{
    // Most start handlers sit one kind before their step.
    switch (kind) {
    case PIECE_GROUP:
        return &group;
    case PIECE_WOBBLE - 1:
        return &wobble;
    case PIECE_SWAY - 1:
        return &sway;
    case PIECE_FOG_CHANGE - 1:
        return &fog;
    case PIECE_FLAKES - 1:
        return &flakes;
    case PIECE_STREAKS - 1:
        return &streaks;
    case PIECE_CAMERA_SWAY - 1:
        return &camera_sway;
    case PIECE_FS01 - 1:
        return &fs01;
    case PIECE_BUBBLES - 1:
        return &bubbles;
    // The source still relocates these in place. The disc has none.
    case PIECE_STREAK_BOX - 1:
    case PIECE_FALL_SET - 1:
    case PIECE_CAMERA_FALL - 1:
        throw std::runtime_error("unbound piece kind on the disc");
    }
    assert(kind < PIECE_KINDS);
    if (piece_handlers[kind] == piece_level_by_player_distance) {
        return &level;
    }
    return piece_handlers[kind] == piece_points_level ? &points : nullptr;
}

// One native record, read by packed offset.
struct Copy {
    const Shape *shape;
    const std::byte *data;

    PackedWords at(unsigned packed) const
    {
        PackedWords word(shape->layout);
        while (word.packed < packed) {
            word.advance();
        }
        assert(word.packed == packed && !word.done());
        return word;
    }
    unsigned word(unsigned packed) const
    {
        auto place = at(packed);
        assert(!place.pointer());
        unsigned value;
        std::memcpy(&value, data + place.native, sizeof(value));
        return value;
    }
    float real(unsigned packed) const
    {
        auto value = word(packed);
        float result;
        std::memcpy(&result, &value, sizeof(result));
        return result;
    }
    FileAddress pointer(unsigned packed) const
    {
        auto place = at(packed);
        assert(place.pointer());
        FileAddress value;
        std::memcpy(&value, data + place.native, sizeof(value));
        return value;
    }
};

// Follows the records of one map from its unchanged bytes and compares them
// with the copies the game uses.
class Records
{
  public:
    struct Found {
        const Shape *shape;
        unsigned count;
        const std::byte *copy;
        unsigned uses;
    };

    // The game has run the handlers of these records if started is set.
    Records(Record base, Pack *pack, FileAddress live, bool started)
        : base_(base), pack_(pack), live_(live), started_(started)
    {
    }

    const std::byte *visit(const Shape &shape, unsigned offset,
                           unsigned count = 1)
    {
        assert(offset && count);
        auto *copy = widen(shape, live_ + offset, count);
        auto [entry, fresh] = found.try_emplace(offset, &shape, count, copy, 0);
        ++entry->second.uses;
        assert(entry->second.shape == &shape && entry->second.count == count &&
               entry->second.copy == copy);
        if (fresh) {
            assert(FileAddress(copy) > UINT32_MAX);
            // The copy answers to its own address and nothing else does.
            assert(widen(shape, FileAddress(copy), count) == copy);
            assert(copies_.insert(copy).second);
            for (unsigned i = 0; i < count; ++i) {
                auto at = offset + shape.layout.bytes * i;
                compare({&shape, copy + size_t(shape.layout.native_bytes) * i},
                        base_.slice(at, shape.layout.bytes), at);
            }
        }
        return copy;
    }

    // Nothing else may point into a record that the game now keeps elsewhere,
    // except into an array that stays in the file.
    void check_apart() const
    {
        for (auto [first, end] : plain) {
            for (auto &[offset, record] : found) {
                auto &layout = record.shape->layout;
                auto moved = offset;
                if (layout.pointers[0].kept) {
                    moved += layout.pointers[0].size;
                }
                assert(end <= moved ||
                       first >= offset + layout.bytes * record.count);
            }
        }
    }

    std::map<unsigned, Found> found; // By packed offset.
    std::vector<Range> plain; // What the game still reads in place.

  private:
    std::byte *widen(const Shape &shape, FileAddress data, unsigned count) const
    {
        return static_cast<std::byte *>(ngb::widen_record(
            pack_, reinterpret_cast<void *>(data), shape.layout, count));
    }

    FileAddress target(const Shape &shape, unsigned packed, Record row,
                       unsigned count)
    {
        auto offset = row.u32(packed);
        auto linked = [&](const Shape &to, unsigned many = 1) {
            return FileAddress(visit(to, offset, many));
        };
        if (&shape == &group) {
            return linked(member, count);
        }
        if (&shape == &member) {
            auto kind = row.u8(0);
            if (auto *to = shape_for(kind)) {
                return linked(*to);
            }
            if (started_ && kind == PIECE_BOXES - 1) {
                return FileAddress(ngb::bind_boxes(
                    pack_, reinterpret_cast<void *>(live_ + offset)));
            }
        }
        if (&shape == &sway && packed == 4) {
            return linked(sway_settings);
        }
        if (&shape == &sway_settings) {
            return linked(wobble);
        }
        if (&shape == &level || (&shape == &points && packed != 1196)) {
            return linked(level);
        }
        if (&shape == &fs01) {
            return linked(particle_kind, 2);
        }
        return live_ + offset;
    }

    void compare(Copy copy, Record row, unsigned offset)
    {
        const auto &shape = *copy.shape;
        for (PackedWords word(shape.layout); !word.done(); word.advance()) {
            auto raw = row.u32(word.packed);
            if (auto *pointer = word.pointer()) {
                auto value = copy.pointer(word.packed);
                if (pointer->kept) {
                    assert(word.packed == 0 && value == live_ + offset);
                    continue;
                }
                if (!pointer->size) {
                    // The game fills these in. The caller checks them.
                    assert(!raw && (started_ || !value));
                    continue;
                }
                auto count = pointer->count ? row.u32(pointer->count) : 1;
                if (!raw || !count) {
                    assert(value == raw);
                    continue;
                }
                auto expected = target(shape, word.packed, row, count);
                assert(value == (started_ ? expected : raw));
                if (expected == live_ + raw) {
                    plain.push_back({raw, raw + pointer->size * count});
                }
                continue;
            }
            auto value = copy.word(word.packed);
            if (started_) {
                if (int(word.packed) == shape.flag) {
                    assert(!raw && value == 1);
                    continue;
                }
                if (&shape == &member) {
                    // Each kind here is a start that hands over to its step.
                    assert((value & 0xff) == (raw & 0xff) + 1);
                    continue;
                }
                if (std::any_of(shape.state.begin(), shape.state.end(),
                                [&](Range r) {
                                    return word.packed >= r.first &&
                                           word.packed < r.end;
                                })) {
                    continue;
                }
            }
            assert(value == raw);
        }
    }

    Record base_;
    Pack *pack_;
    FileAddress live_;
    bool started_;
    std::set<const std::byte *> copies_;
};

struct Placed {
    unsigned stage, kind, data;
};

std::vector<Placed> placed_pieces(Record base)
{
    std::vector<Placed> list;
    size_t at = base.u32(MAP_SECTION_SPACE * 4);
    assert(at);
    for (;;) {
        auto command = ngb::content::space_command(base, at);
        switch (command.code) {
        case SPACE_COMMAND_PIECE:
        case SPACE_COMMAND_ROOM_STAND_IN_PIECE:
        case SPACE_COMMAND_KEPT_PIECE:
            list.push_back({command.operands.u16(0), PIECE_STORE, 0});
            break;
        case SPACE_COMMAND_PIECE_KIND:
            list.back().kind = command.operands.u8(0);
            break;
        case SPACE_COMMAND_PIECE_DATA:
            list.back().data = command.operands.u32(0);
            break;
        case SPACE_COMMAND_END:
            return list;
        }
    }
}

// Bind every affected record that a map's pieces name, in a fresh copy of the
// map, without running any handler.
Records survey(const Bytes &original)
{
    auto bytes = original;
    auto *pack = reinterpret_cast<Pack *>(bytes.data());
    assert(map_file_relocate(pack, int(bytes.size())));
    const auto before = bytes;
    const auto base = PackView(original).bounded_entry(0).value();
    Records found(base, pack, FileAddress(pack_entry(pack, 0)), false);
    for (auto [stage, kind, data] : placed_pieces(base)) {
        auto *shape = shape_for(kind);
        if (!data) {
            continue;
        }
        if (shape) {
            found.visit(*shape, data);
        } else {
            found.plain.push_back({data, data + 4});
        }
    }
    found.check_apart();
    assert(bytes == before);
    ngb::release_pack(pack);
    return found;
}

void check_maps(const ngb::content::Disc &disc)
{
    std::map<const Shape *, unsigned> records, uses;
    unsigned maps = 0;
    const auto &files = disc.directory().files;
    for (size_t i = 0; i < files.size(); ++i) {
        if (files[i].kind != FILE_MAP || !files[i].size) {
            continue;
        }
        try {
            const auto found = survey(disc_file(disc, i));
            for (auto &[offset, record] : found.found) {
                records[record.shape] += record.count;
                uses[record.shape] += record.count * record.uses;
            }
        } catch (const std::exception &error) {
            throw std::runtime_error("map file " + std::to_string(i) + " " +
                                     error.what());
        }
        ++maps;
    }
    std::printf("Bound the piece records of %u maps without running them\n",
                maps);
    for (auto *shape : {&group, &member, &wobble, &sway, &sway_settings, &fog,
                        &level, &points, &flakes, &streaks, &camera_sway, &fs01,
                        &particle_kind, &bubbles}) {
        std::printf("  %-14s %4u records named %4u times, %4u bytes in %4u\n",
                    shape->name, records[shape], uses[shape],
                    shape->layout.bytes, shape->layout.native_bytes);
        assert(records[shape] && uses[shape] >= records[shape]);
    }
}

// The entries of a bubble file count their pointers from themselves.
void check_bubble_files(const ngb::content::Disc &disc)
{
    const Shape entry{"bubble entry", layout_of(bbl_entry_record), 0, {}};
    unsigned models = 0, entries = 0;
    const auto &files = disc.directory().files;
    for (size_t i = 0; i < files.size(); ++i) {
        if (files[i].kind != FILE_MODEL || !files[i].size) {
            continue;
        }
        const auto original = disc_file(disc, i);
        PackView model(original);
        if (model.count() <= MODEL_SECTION_EXTRAS ||
            !model.bounded_entry(MODEL_SECTION_EXTRAS)) {
            continue;
        }
        PackView extras(model.bounded_entry(MODEL_SECTION_EXTRAS)->bytes());
        if (extras.count() <= MODEL_EXTRA_BUBBLES ||
            !extras.bounded_entry(MODEL_EXTRA_BUBBLES)) {
            continue;
        }
        PackView list(extras.bounded_entry(MODEL_EXTRA_BUBBLES)->bytes());
        auto bytes = original;
        auto *file = reinterpret_cast<ModelFile *>(bytes.data());
        ngb::bind_model(file, int(bytes.size()));
        const auto before = bytes;
        for (unsigned k = 0; k < list.count(); ++k) {
            auto row = list.bounded_entry(k);
            auto *data = static_cast<std::byte *>(
                ngb::widen_extra(file, MODEL_EXTRA_BUBBLES, k, entry.layout));
            assert(bool(data) == bool(row));
            if (!row) {
                continue;
            }
            assert(ngb::widen_extra(file, MODEL_EXTRA_BUBBLES, k,
                                    entry.layout) == data);
            Copy copy{&entry, data};
            for (PackedWords word(entry.layout); !word.done(); word.advance()) {
                assert((word.pointer()
                            ? copy.pointer(word.packed)
                            : copy.word(word.packed)) == row->u32(word.packed));
            }
            ++entries;
        }
        assert(bytes == before);
        ngb::release_model(file);
        ngb::model_bytes_replaced(bytes.data(), bytes.size());
        ++models;
    }
    std::printf("Bound %u bubble entries of %u models\n", entries, models);
    assert(entries);
}

// Let the game's own frame_task place, step and draw the stage for one turn,
// and hold every other task as the chapter's prompt holds play.
void step_pieces()
{
    const auto frame = std::find_if(
        std::begin(play_tasks), std::end(play_tasks),
        [](const auto &task) { return task.function == frame_task; });
    assert(frame != std::end(play_tasks));
    const OnlyTasks stepping{frame->task, DRAW_TASK};
    device_step({});
}

struct Forced {
    StagePiece *piece;
    unsigned kind, offset;
    const Shape *shape;
};

const std::byte *copy_of(const Forced &forced)
{
    return static_cast<const std::byte *>(forced.piece->data);
}

// The source reads the tables of the stage model again on every step.
void check_tables(Stage &stage, Copy copy, unsigned ints, unsigned floats)
{
    RandomTables tables{};
    if (!model_file_random_tables(&tables, stage.model->file)) {
        assert(!copy.pointer(ints) && !copy.pointer(floats));
        return;
    }
    auto expected = [](auto *table, unsigned mask) {
        return mask == RANDOM_TABLE_MASK ? FileAddress(table) : 0;
    };
    assert(copy.pointer(ints) == expected(tables.ints, tables.ints_mask));
    assert(copy.pointer(floats) == expected(tables.floats, tables.floats_mask));
}

void check_scale(Stage &stage, const StagePiece &piece, float radius)
{
    auto *mesh = model_file_mesh(stage.model->file, piece.mesh);
    assert(mesh && piece.node->scale == radius / mesh->sphere.w);
}

// Sprites and bubbles step only in view.
void look_at(const StagePiece &piece)
{
    camera.target = piece.position;
    camera.position = piece.position;
    camera.position.z -= 5.0F;
    camera.position.y += 1.0F;
    camera_projection_update();
    matrix_look_at(&camera_matrices.view, &camera.position, &camera.target,
                   0.0F);
}

void check_particles(Stage &stage, const Forced &forced, Record base)
{
    auto &piece = *forced.piece;
    auto raw = base.slice(forced.offset, forced.shape->layout.bytes);
    Copy copy{forced.shape, copy_of(forced)};
    look_at(piece);
    step_pieces();
    check_scale(stage, piece, raw.f32(32));
    if (forced.shape == &fs01) {
        check_tables(stage, copy, 48, 52);
        auto *entry = fs01_entry_find(piece.fs01, &stage);
        assert(entry && copy.pointer(44) == FileAddress(entry));
        assert(entry->relocated && entry->count >= raw.u32(24));
        assert(entry->frame == system_state.frame_count);
        return;
    }
    check_tables(stage, copy, 64, 68);
    const Shape shape{"bubble entry", layout_of(bbl_entry_record), 0, {}};
    auto index = raw.i32(28);
    assert(index >= 0);
    auto *entry = bubbles_entry_find(piece.bubbles, &stage);
    assert(entry && copy.pointer(60) == FileAddress(entry));
    assert(ngb::widen_extra(stage.model->file, MODEL_EXTRA_BUBBLES, index,
                            shape.layout) == entry);
    auto *extras = pack_child(&stage.model->file->pack, MODEL_SECTION_EXTRAS);
    auto *packed = reinterpret_cast<const unsigned *>(
        pack_child_at(pack_child(extras, MODEL_EXTRA_BUBBLES), index));
    Copy native{&shape, reinterpret_cast<const std::byte *>(entry)};
    assert(!packed[0] && native.word(0) == 1);
    assert(native.word(4) == packed[1] && packed[1] >= raw.u32(24));
    assert(native.pointer(8) == FileAddress(packed) + packed[2]);
    assert(native.word(16) == unsigned(system_state.frame_count));
}

// Raise the first signal that a fog piece waits for and follow its change.
void check_fog(const Forced &forced, Record base)
{
    Copy copy{&fog, copy_of(forced)};
    auto raw = base.slice(forced.offset, fog.layout.bytes);
    auto change = base.slice(raw.u32(12), 16);
    auto id = short(change.u16(0)), key = short(change.u16(2));
    assert(!copy.pointer(16));
    assert(stage_signal_raise(id, key));
    step_pieces();
    auto began = copy.pointer(16);
    assert(began == map_file_base() + raw.u32(12) && !copy.word(20));
    auto steps = change.u32(4);
    assert(steps);
    for (unsigned i = 1; i < steps; ++i) {
        step_pieces();
        assert(copy.pointer(16) == began && copy.word(20) == i);
    }
    step_pieces();
    assert(!copy.pointer(16) && !stage_signal_find(id, key));
}

// The height lists on the disc end two points early, inside the points of the
// first piece that uses them. The game rewrites those points on each step, so
// every piece must read the new values there.
unsigned check_heights(const Forced &forced, Record base, const Records &found)
{
    Copy copy{&points, copy_of(forced)};
    auto heights = base.u32(forced.offset + 1196);
    unsigned reached = 0;
    for (auto &[offset, record] : found.found) {
        if (record.shape != &points || offset < heights ||
            offset >= heights + points.layout.pointers[0].size) {
            continue;
        }
        auto first = Copy{&points, record.copy}.pointer(0);
        assert(copy.pointer(1196) + (offset - heights) == first);
        float now;
        std::memcpy(&now, reinterpret_cast<const float *>(first) + 1,
                    sizeof(now));
        assert(now != base.f32(offset + 4));
        ++reached;
    }
    return reached;
}

// The game may write to the map only outside the records that it now keeps
// elsewhere. A write past the end of one counts against that record.
void check_writes(const Bytes &before, const std::byte *after, size_t low,
                  Record base, const Records &all)
{
    std::set<unsigned> starts{0};
    for (unsigned i = 0; i < MAP_SECTIONS; ++i) {
        starts.insert(base.u32(i * 4));
    }
    for (auto &range : all.plain) {
        starts.insert(range.first);
    }
    for (auto &[offset, record] : all.found) {
        starts.insert(offset);
    }
    for (size_t i = 0; i < before.size(); i += 4) {
        if (!std::memcmp(&before[i], after + i, 4)) {
            continue;
        }
        assert(i >= low);
        auto at = unsigned(i - low);
        auto start = *std::prev(starts.upper_bound(at));
        auto record = all.found.find(start);
        if (record != all.found.end()) {
            auto &first = record->second.shape->layout.pointers[0];
            assert(first.kept && at - start < first.size);
        }
    }
}

// No map has these kinds, so hand their starts another kind's piece. Each must
// stop before it writes to the piece or its record.
void check_refused_kinds(Stage &stage, int slot, int index)
{
    const auto before = stage.pieces[index];
    for (auto [start, kind] : {std::pair{piece_streak_box_start, "streak box"},
                               {piece_fall_set_start, "fall set"},
                               {piece_camera_fall_start, "camera fall"}}) {
        bool refused = false;
        try {
            start(&stage, slot, index);
        } catch (const std::runtime_error &error) {
            refused = std::strstr(error.what(), kind);
        }
        assert(refused);
        assert(!std::memcmp(&before, &stage.pieces[index], sizeof before));
    }
}

// A place to start play for the records that its stage's pieces name.
struct PieceStart {
    unsigned short map, stage;
    unsigned file;
};

// Force the pieces of the stage that map_change has just built. The caller
// stands at the chapter's prompt, where no handler has run yet.
void check_stage(const PieceStart &at)
{
    const auto file = at.file;
    assert(map_current == at.map && play_hold == PLAY_TASKS_HELD &&
           map_row_file(at.map, MAP_ROW_FILE) == int(file));
    const auto original = disc_file(*mounted_disc, file);
    const auto base = PackView(original).bounded_entry(0).value();
    const auto all = survey(original);
    auto *pack = reinterpret_cast<Pack *>(map_file);
    auto *bytes = reinterpret_cast<const std::byte *>(map_file);
    const auto live = map_file_base();
    assert(live > UINT32_MAX);

    auto slot = stage_find(at.stage);
    assert(slot < STAGES && stages[slot].used);
    auto &stage = stages[slot];
    std::vector<Forced> list;
    unsigned forced = 0;
    for (unsigned i = 0; i < stage.count; ++i) {
        auto &piece = stage.pieces[i];
        auto *shape = shape_for(piece.kind);
        if (!shape || !piece.data) {
            continue;
        }
        auto offset = piece.data_address - live;
        assert(offset < base.size());
        // Not reached in play. The room or the player would show it there.
        if (!piece.used) {
            stage_piece_use(&stage, i, true);
            ++forced;
        }
        assert(piece.node);
        list.push_back({&piece, piece.kind, unsigned(offset), shape});
    }
    // The game has built every piece that the file places in the stage.
    const auto placed = placed_pieces(base);
    assert(!list.empty() &&
           list.size() == size_t(std::count_if(
                              placed.begin(), placed.end(), [&](auto &piece) {
                                  auto [stage, kind, data] = piece;
                                  return stage == at.stage && data &&
                                         shape_for(kind);
                              })));
    const Bytes before(bytes, bytes + original.size());
    check_refused_kinds(stage, slot, int(list.front().piece - stage.pieces));
    assert(!std::memcmp(before.data(), bytes, before.size()));

    world_paused = 0;
    constexpr unsigned steps = 3;
    for (unsigned i = 0; i < steps; ++i) {
        step_pieces();
    }

    Records found(base, pack, live, true);
    std::map<const Shape *, unsigned> ran;
    std::map<int, FileAddress> flake_sets;
    for (auto &entry : list) {
        auto &piece = *entry.piece;
        auto raw = base.slice(entry.offset, entry.shape->layout.bytes);
        assert(piece.data == found.visit(*entry.shape, entry.offset));
        bool stays = entry.shape == &group || entry.shape == &level ||
                     entry.shape == &points;
        assert(piece.kind == entry.kind + !stays);
        Copy copy{entry.shape, copy_of(entry)};
        if (entry.shape == &sway) {
            // Its start takes the first step.
            assert(copy.word(20) == steps);
        }
        if (entry.shape == &level) {
            assert(copy.word(44) == unsigned(system_state.frame_count));
        }
        if (entry.shape == &flakes) {
            check_tables(stage, copy, 32, 36);
            check_scale(stage, piece, raw.f32(16));
            auto [set, fresh] =
                flake_sets.emplace(raw.i32(12), copy.pointer(52));
            assert(set->second && set->second == copy.pointer(52));
        }
        ++ran[entry.shape];
    }
    found.check_apart();
    unsigned reached = 0;
    for (auto &entry : list) {
        if (entry.shape == &points) {
            // The disc has one such list in each map that has any.
            assert(check_heights(entry, base, found) == 1);
            ++reached;
        }
    }
    for (auto &entry : list) {
        if (entry.shape == &fs01 || entry.shape == &bubbles) {
            check_particles(stage, entry, base);
        }
    }
    auto changer = std::find_if(list.begin(), list.end(), [](auto &entry) {
        return entry.shape == &fog;
    });
    if (changer != list.end()) {
        check_fog(*changer, base);
    }
    check_writes(before, bytes, live - FileAddress(bytes), base, all);
    std::printf("map %u file %u stage %u, forced %u of %zu pieces:", at.map,
                file, at.stage, forced, list.size());
    for (auto &[shape, count] : ran) {
        std::printf(" %u %s", count, shape->name);
    }
    std::puts(reached ? ", heights running into a record" : "");
    world_paused = 1;
}

// One stage for each kind of record, among the maps that the loaded data file
// names.
std::vector<PieceStart> find_starts()
{
    std::vector<PieceStart> starts;
    std::set<unsigned> covered;
    for (unsigned map = 0; map < MAP_IDS; ++map) {
        row_choices_reset();
        auto file = map_row_file(map, MAP_ROW_FILE);
        if (file == FILE_KEY_NONE || file_kind(file) != FILE_MAP) {
            continue;
        }
        const auto bytes = disc_file(*mounted_disc, file);
        const auto base = PackView(bytes).bounded_entry(0).value();
        std::map<unsigned, std::set<unsigned>> kinds;
        for (auto [stage, kind, data] : placed_pieces(base)) {
            if (!data || !shape_for(kind)) {
                continue;
            }
            kinds[stage].insert(kind);
            if (kind == PIECE_GROUP) {
                for (unsigned i = 0; i < base.u32(data + 4); ++i) {
                    kinds[stage].insert(base.u8(base.u32(data + 8) + 8 * i));
                }
            }
        }
        for (auto &[stage, present] : kinds) {
            if (std::includes(covered.begin(), covered.end(), present.begin(),
                              present.end())) {
                continue;
            }
            starts.push_back({static_cast<unsigned short>(map),
                              static_cast<unsigned short>(stage), file});
            covered.insert(present.begin(), present.end());
        }
    }
    std::printf("%zu kinds in %zu stages\n", covered.size(), starts.size());
    return starts;
}

std::vector<PieceStart> starts;
} // namespace

void check_piece_records(const ngb::content::Disc &disc)
{
    check_maps(disc);
    check_bubble_files(disc);
}

// Synthetic. Run the source handlers on one stage for each kind of record. The
// game shows few of these pieces when a map starts, so the test marks them
// used.
void choose_piece_start()
{
    starts = find_starts();
    write_start(starts.at(0).map, starts.at(0).stage);
}

void check_forced_pieces()
{
    for (const auto &start : starts) {
        if (&start != &starts.front()) {
            start_again(start.map, start.stage);
        }
        check_stage(start);
    }
}
