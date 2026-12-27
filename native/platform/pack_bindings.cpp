#include "pack_bindings.h"
#include "bound.h"
#include "record_store.h"
#include "unit_bindings.h"
#include "camera/request.h"
#include "camera/script.h"
#include "camera/settings.h"
#include "unit/unit.h"
#include "contact/mark.h"
#include "content/map.h"
#include "file/block.h"
#include "file/pack.h"
#include "lighting/fog.h"
#include "lighting/light_group.h"
#include "map/file.h"
#include "map/mark_box.h"
#include "math/box.h"
#include "math/vector.h"
#include "scene/scene.h"
#include "object/object.h"
#include "object/drive.h"
#include "object/swarm.h"
#include "object/command.h"
#include "sound/bank.h"
#include "stage/piece/flock.h"
#include "stage/piece/ocp2.h"
#include "stage/piece/glare.h"
#include "stage/piece/shown.h"
#include "stage/piece/particles.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_map>

namespace ngb
{
std::string file_at(const void *address)
{
    const auto at = reinterpret_cast<FileAddress>(address);
    for (const auto &block : file_blocks) {
        if (!block.used || block.file == FILE_KEY_NONE || at < block.start ||
            at >= block.end) {
            continue;
        }
        auto file = "file " + std::to_string(block.file);
        if (at != block.start) {
            file += " + " + std::to_string(at - block.start);
        }
        return file;
    }
    char text[64];
    std::snprintf(text, sizeof(text), "%p, in no loaded file", address);
    return text;
}

namespace
{
using content::PackView;
using content::Record;
static_assert(sizeof(Pack) == 32 && sizeof(Fog) == 32);
static_assert(sizeof(LightingSet) == 84 && sizeof(TurnedBounds) == 32);
static_assert(sizeof(MapMarkBox) == 64 && sizeof(Vector) == 16);
static_assert(sizeof(LightCone) == 52 && sizeof(LightFadedCone) == 40);
static_assert(sizeof(LightFlickeringCone) == 68 && sizeof(LightingBox) == 136);
static_assert(offsetof(LightPoint, flicker) == 36 && sizeof(LightPoint) == 52);

// Records provide checked ranges on the writable file held by the load.
// No copy of lighting values, script data or map state survives independently.
template <class T> T *at(Record base, size_t offset, size_t count = 1)
{
    if (count > base.size() / sizeof(T)) {
        base.fail(offset, "excessive record count");
    }
    auto p = base.slice(offset, count * sizeof(T)).bytes().data();
    if (reinterpret_cast<uintptr_t>(p) % alignof(T)) {
        base.fail(offset, "misaligned data");
    }
    return reinterpret_cast<T *>(const_cast<std::byte *>(p));
}

template <class T> T *optional(Record base, uint32_t offset, size_t count = 1)
{
    return offset ? at<T>(base, offset, count) : nullptr;
}

struct BoundPack {
    explicit BoundPack(Pack *pack, int bytes, bool is_scene)
        : data(reinterpret_cast<std::byte *>(pack),
               bytes > 0 ? size_t(bytes) : 0),
          view(data), scene(is_scene)
    {
    }

    std::span<std::byte> data;
    PackView view;
    bool scene;
    std::array<unsigned int *, MAP_SECTIONS> sections{};
    FogFile fog{};
    LightingFile lighting{};
    bool has_fog = false, has_lighting = false;
    std::unordered_map<uint32_t, std::vector<LightGroup>> groups;
    std::unordered_map<uint32_t, std::vector<GroupLight>> lights;
    std::vector<MapMarkBoxList> marks;
    std::unordered_map<size_t, FlockState> flocks;
    std::unordered_map<size_t, Ocp2Request> requests;
    std::unordered_map<size_t, Glare> glares;
    std::unordered_map<size_t, JetSource> jets;
    std::unordered_map<size_t, FleckSource> flecks;
    std::unordered_map<size_t, CameraBoxes> boxes;
    RecordStore records;
    SceneStagedPrograms programs{};
    std::vector<unsigned char **> lists;
    std::unordered_map<uint32_t, std::vector<unsigned char *>> labels;

    GroupLight *bind_lights(Record base, uint32_t offset,
                            const std::vector<content::GroupLight> &checked)
    {
        if (!offset) {
            return nullptr;
        }
        auto [entry, fresh] = lights.try_emplace(offset);
        auto &list = entry->second;
        if (fresh) {
            list.resize(checked.size() + 1);
            list.back().kind = LIGHT_END;
            for (size_t i = 0; i < checked.size(); ++i) {
                auto raw = base.slice(checked[i].offset, 16);
                auto &light = list[i];
                // The checked light tree has validated the complete value
                // record for this kind, including any writable flicker state.
                light.values = at<float>(base, raw.u32(0));
                light.kind = raw.u8(4);
                light.on = raw.u8(5);
                light.relocated = true;
                light.reach = raw.f32(8);
                light.children =
                    bind_lights(base, raw.u32(12), checked[i].children);
            }
        }
        return list.data();
    }

    LightGroup *bind_groups(Record base, uint32_t offset,
                            const std::vector<content::LightGroup> &checked)
    {
        if (!offset) {
            return nullptr;
        }
        auto [entry, fresh] = groups.try_emplace(offset);
        auto &list = entry->second;
        if (fresh) {
            // Ten maps and three scenes link a stage group past the table. The
            // Xbox takes numbers of the lighting sets there for the address of
            // the lights, and none of them has memory. An object in the box of
            // that group follows the links. Give it groups with no lights.
            size_t reached = checked.size();
            for (const auto &group : checked) {
                for (const size_t link : group.linked) {
                    reached = (std::max)(reached, link);
                }
            }
            list.resize(reached + 1);
            for (size_t i = 0; i < checked.size(); ++i) {
                auto raw = base.slice(offset + i * 44, 44);
                auto &group = list[i];
                std::memcpy(&group.bounds, raw.bytes().data(),
                            sizeof(group.bounds));
                group.lights =
                    bind_lights(base, raw.u32(32), checked[i].lights);
                group.linked = optional<signed char>(base, raw.u32(36));
                group.rooms = optional<signed char>(base, raw.u32(40));
            }
        }
        return list.data();
    }

    void bind_lighting(Record base, size_t offset,
                       const content::MapLighting &checked)
    {
        auto raw = base.slice(offset, 24);
        lighting.sets = optional<LightingSet>(base, raw.u32(0));
        lighting.sets_second_half = optional<LightingSet>(base, raw.u32(4));
        lighting.unit_sets = optional<LightingSet>(base, raw.u32(8));
        lighting.unit_sets_second_half =
            optional<LightingSet>(base, raw.u32(12));
        lighting.groups = bind_groups(base, raw.u32(16), checked.groups);
        lighting.unit_groups =
            bind_groups(base, raw.u32(20), checked.unit_groups);
        has_lighting = true;
    }

    void bind_fog(Record base, size_t offset)
    {
        auto raw = base.slice(offset, 8);
        fog.fogs = optional<Fog>(base, raw.u32(0));
        fog.fogs_second_half = optional<Fog>(base, raw.u32(4));
        has_fog = true;
    }

    void bind_marks(Record base, size_t offset)
    {
        for (size_t i = offset; auto boxes = base.u32(i); i += 8) {
            auto count = base.u16(i + 4);
            marks.push_back({at<MapMarkBox>(base, boxes, count), count, {}});
        }
        marks.emplace_back();
    }

    void bind_programs(Record base)
    {
        programs.points = optional<Vector>(base, base.u32(4));
        if (auto first = base.u32(0)) {
            for (size_t i = first; auto offset = base.u32(i); i += 4) {
                auto [entry, fresh] = labels.try_emplace(offset);
                auto &list = entry->second;
                if (fresh) {
                    for (size_t j = offset; auto label = base.u32(j); j += 4) {
                        list.push_back(at<unsigned char>(base, label));
                    }
                    list.push_back(nullptr);
                }
                lists.push_back(list.data());
            }
            lists.push_back(nullptr);
            programs.labels = lists.data();
        }
    }
};

// The camera header, label lists and track lists all use offsets from
// the beginning of the file. The command streams keep their word layout.
struct BoundCamera {
    Record data;
    CameraScriptProgram program{};
    std::unordered_map<uint32_t, std::vector<int *>> lists;
    std::vector<uint32_t> paths;
    ModelCameraSection unit{};
    std::vector<int *> request_scripts;
    std::vector<ModelCameraSettings *> settings;
    bool present;

    explicit BoundCamera(Record block, bool is_unit = false)
        : data(block), present(block.u32(0) != 0)
    {
        auto offset = block.u32(0);
        if (offset) {
            auto header = block.slice(offset, 40);
            auto bind = [&](size_t field, int &count, int **&out) {
                count = header.i32(field);
                auto start = header.u32(field + 4);
                auto words = at<uint32_t>(block, start, count);
                auto [entry, fresh] = lists.try_emplace(start);
                auto &list = entry->second;
                if (fresh) {
                    for (int i = 0; i < count; ++i) {
                        list.push_back(at<int>(block, words[i]));
                    }
                } else if (list.size() != size_t(count)) {
                    block.fail(start, "conflicting camera list lengths");
                }
                out = list.data();
            };
            bind(0, program.label_count, program.labels);
            bind(8, program.target_program_count, program.target_programs);
            bind(16, program.eye_program_count, program.eye_programs);
            bind(24, program.roll_program_count, program.roll_programs);
            bind(32, program.fov_program_count, program.fov_programs);
        }
        if (is_unit) {
            static_assert(sizeof(ModelCameraSettings) == 124);
            unit.script_program = present ? &program : nullptr;
            if (auto table = block.u32(4)) {
                for (size_t i = table; auto start = block.u32(i); i += 4) {
                    request_scripts.push_back(at<int>(block, start));
                }
                request_scripts.push_back(nullptr);
                unit.request_scripts = request_scripts.data();
            }
            if (auto table = block.u32(8)) {
                for (size_t i = table; auto start = block.u32(i); i += 4) {
                    settings.push_back(at<ModelCameraSettings>(block, start));
                }
                settings.push_back(nullptr);
                unit.settings = settings.data();
            }
            return;
        }
        if (auto table = block.u32(4)) {
            for (size_t i = table; block.u32(i) != UINT32_MAX; i += 4) {
                auto start = block.u32(i);
                at<CameraPathPoint>(block, start);
                paths.push_back(start);
            }
        }
    }
};

thread_local std::unordered_map<void *, std::unique_ptr<BoundCamera>> cameras;
thread_local std::unordered_map<Pack *, std::unique_ptr<BoundCamera>>
    unit_cameras;
thread_local std::unordered_map<Pack *, std::unique_ptr<BoundPack>> active;

void publish(Pack *pack, std::unique_ptr<BoundPack> bound)
{
    if (!active.try_emplace(pack, std::move(bound)).second) {
        throw std::runtime_error("replacing a file before block release");
    }
}

BoundPack &lookup(Pack *pack, bool scene)
{
    auto it = active.find(pack);
    if (it == active.end() || it->second->scene != scene) {
        throw std::runtime_error(
            (scene ? "no scene is bound for " : "no map is bound for ") +
            file_at(pack));
    }
    return *it->second;
}
} // namespace

FlockState *bind_flock(Pack *file, const void *data)
{
    // A map can build the same stage again. Its four-word directory and
    // the shared mesh lists must stay addressable until the map unloads.
    static_assert(sizeof(Flock) == 84 && offsetof(Flock, wait) == 80);
    auto &map = lookup(file, false);
    auto base = map.view.bounded_entry(0).value();
    auto offset = uintptr_t(data) - uintptr_t(base.bytes().data());
    auto row = base.slice(offset, 16);
    auto it = map.flocks.find(offset);
    if (it != map.flocks.end()) {
        return &it->second;
    }
    if (row.u32(0) || !row.u32(4) || !row.u32(8) || !row.u32(12)) {
        row.fail(0, "invalid flock directory");
    }
    FlockState state{};
    state.flock = at<Flock>(base, row.u32(4));
    state.frames = row.u32(8);
    state.meshes = at<int>(base, row.u32(12), state.frames);
    return &map.flocks.emplace(offset, state).first->second;
}

Glare *bind_glare(Pack *file, const void *data)
{
    auto &map = lookup(file, false);
    auto base = map.view.bounded_entry(0).value();
    auto offset = uintptr_t(data) - uintptr_t(base.bytes().data());
    auto found = map.glares.find(offset);
    if (found != map.glares.end()) {
        return &found->second;
    }
    static_assert(sizeof(GlareBounds) == 12 && sizeof(GlareFlare) == 24);
    auto row = base.slice(offset, 24);
    if (row.u32(0) || !row.u32(4)) {
        row.fail(0, "invalid glare directory");
    }
    Glare state{};
    state.flares = at<GlareFlare>(base, row.u32(4));
    for (size_t pos = row.u32(4); base.i32(pos) != FLARE_END;
         pos += sizeof(GlareFlare)) {
        base.slice(pos, sizeof(GlareFlare));
    }
    state.bounds = optional<GlareBounds>(base, row.u32(8));
    for (unsigned i = 0; i < 2; ++i) {
        state.reports[i] = row.u32(12 + i * 4);
        if (state.reports[i] >= GLARE_REPORTS) {
            row.fail(12 + i * 4, "invalid glare report");
        }
    }
    state.scale = row.f32(20);
    return &map.glares.emplace(offset, state).first->second;
}

CameraBoxes *bind_boxes(Pack *file, const void *data)
{
    auto &map = lookup(file, false);
    auto base = map.view.bounded_entry(0).value();
    auto offset = uintptr_t(data) - uintptr_t(base.bytes().data());
    auto it = map.boxes.find(offset);
    if (it != map.boxes.end()) {
        return &it->second;
    }
    auto row = base.slice(offset, 24);
    if (row.u32(0)) {
        row.fail(0, "unexpected relocated camera boxes");
    }
    CameraBoxes state{};
    state.kind = row.i32(4);
    state.count = row.u32(8);
    state.boxes = at<CameraBox>(base, row.u32(12), state.count);
    state.frame = row.i32(16);
    state.shows = row.i32(20);
    state.relocated = 1;
    return &map.boxes.emplace(offset, state).first->second;
}

Ocp2Request *bind_ocp2(Pack *file, const void *data)
{
    auto &map = lookup(file, false);
    auto base = map.view.bounded_entry(0).value();
    auto offset = uintptr_t(data) - uintptr_t(base.bytes().data());
    auto found = map.requests.find(offset);
    if (found != map.requests.end()) {
        return &found->second;
    }
    auto row = base.slice(offset, 68);
    static_assert(offsetof(Ocp2Request, source_address) == 40);
    Ocp2Request state{};
    std::memcpy(&state, row.bytes().data(), 40);
    auto source = row.u32(40);
    if (state.relocated || !source || row.u32(44) || row.u32(52) ||
        row.u32(56)) {
        row.fail(16, "unexpected initial particle request");
    }
    state.int_index = row.i32(60);
    state.float_index = row.i32(64);
    // Select the packed source layout only. The recovered handlers still
    // select modes, own the particles and queue all draws.
    if (state.kind == OCP2_JETS) {
        static_assert(offsetof(JetSource, modes) == 232);
        auto [it, inserted] = map.jets.try_emplace(source);
        if (inserted) {
            auto data = base.slice(source, 240);
            auto &jet = it->second;
            std::memcpy(&jet, data.bytes().data(), 232);
            if (jet.relocated || !jet.period) {
                data.fail(0, "invalid jet source");
            }
            // The original adds the map base even when this offset is zero.
            jet.modes = at<JetModes>(base, data.u32(232));
            jet.frames = data.u32(236);
            jet.relocated = 1;
        }
        state.jet = &it->second;
    } else if (state.kind == OCP2_FLECKS || state.kind == OCP2_SWIRLS) {
        static_assert(offsetof(FleckSource, spans) == 104);
        auto [it, inserted] = map.flecks.try_emplace(source);
        if (inserted) {
            auto data = base.slice(source, 112);
            auto &fleck = it->second;
            std::memcpy(&fleck, data.bytes().data(), 104);
            if (fleck.relocated) {
                data.fail(0, "unexpected relocated flecks");
            }
            size_t spans = data.u32(104);
            if (spans) {
                for (size_t at = spans; base.i32(at) != -1;
                     at += sizeof(SceneSpan)) {
                    base.slice(at, sizeof(SceneSpan));
                }
                fleck.spans = at<SceneSpan>(base, spans);
            }
            fleck.relocated = 1;
        }
        state.source = &it->second;
    } else {
        row.fail(36, "unsupported particle source layout");
    }
    if (row.u32(48)) {
        state.boxes =
            bind_boxes(file, base.slice(row.u32(48), 24).bytes().data());
    }
    state.relocated = 1;
    return &map.requests.emplace(offset, state).first->second;
}

void *widen_record(Pack *file, const void *data, const PackedLayout &layout,
                   unsigned count)
{
    // Some handlers have no start, so they ask again on every step. By then
    // the game may be reading another map.
    for (auto &[pack, bound] : active) {
        if (bound->records.holds(data, layout, count)) {
            return const_cast<void *>(data);
        }
    }
    auto &map = lookup(file, false);
    auto base = map.view.bounded_entry(0).value();
    auto offset = uintptr_t(data) - uintptr_t(base.bytes().data());
    if (!offset) {
        // The source adds the base to a missing offset too.
        base.fail(0, "null record");
    }
    return map.records.bind(base, offset, layout, count);
}

void refuse_record(Pack *file, const void *data, const char *kind)
{
    auto base = lookup(file, false).view.bounded_entry(0).value();
    base.fail(uintptr_t(data) - uintptr_t(base.bytes().data()),
              std::string("no native copy of a ") + kind);
}

// Sound banks use offsets, so the game can consume the checked bytes in
// place. The two rates in WAVEFORMATEX are packed 32-bit words even on Mac.
void validate_sound_bank(const void *file, int bytes)
{
    static_assert(sizeof(WAVEFORMATEX) == 18 && sizeof(SoundHeader) == 32 &&
                  sizeof(SoundExtra) == 16);
    Record bank(
        {static_cast<const std::byte *>(file), bytes > 0 ? size_t(bytes) : 0},
        "sound bank");
    size_t count = bank.u32(0);
    auto table = bank.slice(0, (count + 1) * 4);
    for (size_t i = 1; i <= count; ++i) {
        auto key = table.u32(i * 4);
        if (!key) {
            continue;
        }
        auto offset = key & ~SOUND_HAS_EXTRA;
        if (offset < table.size() || offset % alignof(SoundHeader)) {
            bank.fail(i * 4, "invalid sound offset");
        }
        auto row = bank.slice(offset, sizeof(SoundHeader));
        SoundHeader s;
        std::memcpy(&s, row.bytes().data(), sizeof(s));
        auto &f = s.format;
        // All mounted banks use Xbox ADPCM, with 64 samples per channel
        // per block. Do not apply these cursor rules to a different codec.
        if (f.wFormatTag != WAVE_FORMAT_XBOX_ADPCM || !f.nSamplesPerSec ||
            (f.nChannels != 1 && f.nChannels != 2) || f.cbSize != 2 ||
            f.wBitsPerSample != 4 || f.nBlockAlign != f.nChannels * 36 ||
            s.samples_per_block != 64 || !s.size || s.size % f.nBlockAlign) {
            row.fail(0, "invalid or unsupported sound format");
        }
        size_t prefix =
            sizeof(s) + (key & SOUND_HAS_EXTRA ? sizeof(SoundExtra) : 0);
        bank.slice(offset, prefix + s.size);
        if (s.loop_start &&
            (s.loop_start >= s.loop_end || s.loop_start % s.samples_per_block ||
             s.loop_end % s.samples_per_block ||
             s.loop_end / s.samples_per_block > s.size / f.nBlockAlign)) {
            row.fail(24, "invalid sample loop");
        }
    }
}

namespace
{
struct ObjectFile {
    PackView view;
    Record moves;
    std::unordered_map<size_t, ObjectRulesHead> heads;
    std::unordered_map<size_t, Swarm> swarms;
    // Native lists of the particles to draw, by the section that holds each
    // list on the Xbox.
    std::unordered_map<unsigned, std::vector<SwarmParticle *>> shown;
};
thread_local std::unordered_map<Pack *, ObjectFile> objects;
constexpr size_t move_bytes =
    sizeof(DriveBlock) + 2 * sizeof(ObjectCommand) + sizeof(int);
static_assert(sizeof(ObjectRule) == 16 && sizeof(DriveBlock) == 16 &&
              sizeof(ObjectCommand) == 16);
} // namespace

void bind_object(Pack *file, int bytes)
{
    PackView pack(
        {reinterpret_cast<std::byte *>(file), bytes > 0 ? size_t(bytes) : 0});
    auto moves = pack.bounded_entry(1);
    if (!moves ||
        !objects.try_emplace(file, ObjectFile{pack, *moves, {}, {}, {}})
             .second) {
        throw std::runtime_error(
            "missing or already bound object move section");
    }
}

void release_object(Pack *file)
{
    if (!objects.erase(file)) {
        throw std::runtime_error("releasing an unbound object move section");
    }
}

char *object_move(Pack *file, unsigned short move)
{
    auto section = find_bound(objects, file, "object").moves;
    auto at = section.u32(size_t(move) * sizeof(int));
    section.slice(at, move_bytes);
    if (at % alignof(int)) {
        section.fail(at, "misaligned object move");
    }
    return reinterpret_cast<char *>(
        const_cast<std::byte *>(section.bytes().data()) + at);
}

ObjectRulesHead *object_rules(Pack *file, char *&entry)
{
    auto &binding = find_bound(objects, file, "object");
    auto moves = binding.moves;
    auto at = uintptr_t(entry) - uintptr_t(moves.bytes().data());
    // Only the two 32-bit words are stored. Keep the source's native
    // direct-address alternative out of the packed cursor calculation.
    constexpr size_t bytes = 8;
    auto record = moves.slice(at, bytes + move_bytes);
    auto found = binding.heads.find(at);
    if (found == binding.heads.end()) {
        auto offset = record.u32(4);
        if (offset % alignof(ObjectRule)) {
            moves.fail(at + 4, "misaligned object rule");
        }
        for (size_t pos = offset; moves.u32(pos) != COMMANDS_END;
             pos += sizeof(ObjectRule)) {
            moves.slice(pos, sizeof(ObjectRule));
        }
        ObjectRulesHead head{};
        head.flags = record.i32(0);
        head.offset = record.i32(4);
        found = binding.heads.emplace(at, head).first;
    }
    entry += bytes;
    return &found->second;
}

Swarm *object_swarm(Pack *file, int offset)
{
    // The packed record has 60 bytes, and other tables follow it directly.
    // Keep the native record outside the file. The game still points it at the
    // kind, emitters, meshes and particles in the file.
    static_assert(offsetof(Swarm, kind) == 40 && sizeof(SwarmKind) == 76 &&
                  sizeof(SwarmEmitter) == 88 && sizeof(SwarmParticle) == 80);
    auto &binding = find_bound(objects, file, "object");
    auto found = binding.swarms.find(offset);
    if (found != binding.swarms.end()) {
        return &found->second;
    }
    auto section = binding.moves;
    auto row = section.slice(unsigned(offset), 60);
    for (size_t field = 32; field < row.size(); field += 4) {
        if (row.u32(field)) {
            row.fail(field, "swarm is already in use");
        }
    }
    Swarm swarm{};
    std::memcpy(&swarm, row.bytes().data(), 32);
    at<SwarmKind>(section, row.u32(0));
    at<SwarmEmitter>(section, row.u32(8), swarm.emitter_count);
    at<int>(section, row.u32(16), swarm.mesh_count);
    auto part = [&](size_t field) {
        auto data = binding.view.bounded_entry(row.u32(field));
        if (!data) {
            row.fail(field, "swarm lacks a section");
        }
        return *data;
    };
    at<SwarmParticle>(part(24), 0, swarm.particle_count);
    // The Xbox lists the drawn particles in this section, four bytes each.
    part(28).slice(0, size_t(swarm.particle_count) * 4);
    auto [list, fresh] =
        binding.shown.try_emplace(row.u32(28), swarm.particle_count);
    if (!fresh) {
        row.fail(28, "two swarms draw from one list");
    }
    swarm.shown = list->second.data();
    return &binding.swarms.emplace(offset, swarm).first->second;
}

void bind_unit(Pack *file, int bytes)
{
    PackView view(
        {reinterpret_cast<std::byte *>(file), bytes > 0 ? size_t(bytes) : 0});
    static_assert(sizeof(ContactSection) == 8);
    if (auto contacts = view.bounded_entry(UNIT_OWN_FILE_CONTACTS)) {
        auto *header = at<ContactSection>(*contacts, 0);
        if (header->lists_offset) {
            auto *lists =
                at<unsigned>(*contacts, header->lists_offset, CONTACT_LISTS);
            for (unsigned i = 0; i < CONTACT_LISTS; ++i) {
                if (lists[i]) {
                    at<int>(*contacts, lists[i]);
                }
            }
        }
    }
    std::unique_ptr<BoundCamera> camera;
    if (auto data = view.bounded_entry(UNIT_OWN_FILE_CAMERA)) {
        camera = std::make_unique<BoundCamera>(*data, true);
    }
    auto [entry, fresh] = unit_cameras.try_emplace(file, std::move(camera));
    if (!fresh) {
        throw std::runtime_error("unit file is still bound");
    }
    try {
        bind_character(file, view);
    } catch (...) {
        unit_cameras.erase(entry);
        throw;
    }
}

ModelCameraSection *unit_camera(Pack *file)
{
    auto &binding = find_bound(unit_cameras, file, "unit");
    return binding ? &binding->unit : nullptr;
}

void release_unit(Pack *file)
{
    release_character(file);
    if (!unit_cameras.erase(file)) {
        throw std::runtime_error("releasing an unbound unit file");
    }
}

void bind_camera(void *block, int bytes)
{
    Record data(
        {static_cast<std::byte *>(block), bytes > 0 ? size_t(bytes) : 0},
        "camera file");
    auto view = std::make_unique<BoundCamera>(data);
    if (!cameras.try_emplace(block, std::move(view)).second) {
        throw std::runtime_error("camera file is still bound");
    }
}

CameraScriptProgram *camera_program(void *block)
{
    auto &view = *find_bound(cameras, block, "camera");
    return view.present ? &view.program : nullptr;
}

CameraPathPoint *camera_path(void *block, unsigned index, unsigned count)
{
    auto &view = *find_bound(cameras, block, "camera");
    return at<CameraPathPoint>(
        view.data, find_entry(view.paths, index, "camera path", block), count);
}

void release_camera(void *block)
{
    if (!cameras.erase(block)) {
        throw std::runtime_error("releasing an unbound camera file");
    }
}

void bind_map(Pack *pack, int bytes)
{
    auto bound = std::make_unique<BoundPack>(pack, bytes, false);
    auto checked = content::map_lighting(bound->data);
    auto base = bound->view.entry(0).value();
    base.slice(0, MAP_SECTIONS * 4);
    for (size_t i = 0; i < MAP_SECTIONS; ++i) {
        auto offset = base.u32(i * 4);
        if (!offset) {
            continue;
        }
        void *section;
        switch (i) {
        case MAP_SECTION_STAGE:
            section = reinterpret_cast<void *>(uintptr_t(offset));
            break;
        case MAP_SECTION_LIGHTING:
            bound->bind_lighting(base, offset, checked);
            section = &bound->lighting;
            break;
        case MAP_SECTION_FOG:
            bound->bind_fog(base, offset);
            section = &bound->fog;
            break;
        case MAP_SECTION_MARK_BOXES:
            bound->bind_marks(base, offset);
            section = bound->marks.data();
            break;
        case MAP_SECTION_ROOMS:
            section = at<unsigned char>(base, offset);
            break;
        default:
            section = at<unsigned int>(base, offset);
            break;
        }
        bound->sections[i] = static_cast<unsigned int *>(section);
    }
    publish(pack, std::move(bound));
}

unsigned int *map_event_word(Pack *pack, unsigned int event, unsigned int *word)
{
    const auto &map = lookup(pack, false);
    if (reinterpret_cast<std::byte *>(word + 1) >
        map.data.data() + map.data.size()) {
        const auto start = reinterpret_cast<FileAddress>(pack);
        auto *block = std::find_if(
            file_blocks, file_blocks + FILE_BLOCKS,
            [&](const auto &b) { return b.used && b.start == start; });
        auto file = block == file_blocks + FILE_BLOCKS
                        ? std::string("a map file")
                        : "map file " + std::to_string(block->file);
        map.view.entry(0)->fail(event,
                                "an event reaches the end of " + file +
                                    " without its conditions or its actions");
    }
    return word;
}

int *map_event_list(Pack *pack, std::size_t offset, int words, int stride)
{
    // The event carries a byte offset inside entry zero, but the count is
    // in words. Clear and pick both edit the flags in this same allocation.
    auto base = lookup(pack, false).view.bounded_entry(0).value();
    if (words < 0 || stride <= 0 || words % stride) {
        base.fail(offset, "invalid map event list length");
    }
    return at<int>(base, offset, size_t(words));
}

AxisBox *room_bounds(Pack *pack, unsigned short room)
{
    static_assert(sizeof(AxisBox) == 32);
    auto &bound = lookup(pack, false);
    auto boxes = bound.view.bounded_entry(1);
    if (!boxes) {
        throw std::runtime_error("map lacks room bounds");
    }
    return at<AxisBox>(*boxes, size_t(room) * sizeof(AxisBox));
}

void resolve_sections(Pack *pack, unsigned int **out)
{
    const auto &sections = lookup(pack, false).sections;
    std::copy(sections.begin(), sections.end(), out);
}

void bind_scene(Pack *pack, int bytes)
{
    auto bound = std::make_unique<BoundPack>(pack, bytes, true);
    const auto &view = bound->view;
    auto commands = view.find(SCENE_BLOCK_COMMANDS);
    if (!commands) {
        throw std::runtime_error("scene lacks a command block");
    }
    at<unsigned short>(*commands, 0);
    if (auto base = view.find(SCENE_BLOCK_LIGHTING)) {
        bound->bind_lighting(*base, 0, content::scene_lighting(bound->data));
    }
    if (auto base = view.find(SCENE_BLOCK_FOG)) {
        bound->bind_fog(*base, 0);
    }
    if (auto base = view.find(SCENE_BLOCK_STAGED_PROGRAMS)) {
        bound->bind_programs(*base);
    }
    publish(pack, std::move(bound));
}

void *scene_part(Pack *pack, unsigned short key)
{
    auto &bound = lookup(pack, true);
    if (key == SCENE_BLOCK_LIGHTING) {
        return bound.has_lighting ? &bound.lighting : nullptr;
    }
    if (key == SCENE_BLOCK_FOG) {
        return bound.has_fog ? &bound.fog : nullptr;
    }
    auto data = bound.view.find(key);
    if (!data) {
        return nullptr;
    }
    if (key == SCENE_BLOCK_STAGED_PROGRAMS) {
        return &bound.programs;
    }
    return at<std::byte>(*data, 0);
}

void release_pack(Pack *pack)
{
    if (!active.erase(pack)) {
        throw std::runtime_error("releasing an unbound pack");
    }
}
} // namespace ngb
