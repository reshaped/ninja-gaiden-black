#include "model_bindings.h"
#include "bound.h"
#include "model_draws.h"
#include "record_store.h"
#include "vertex_data.h"
#include "content/xpr.h"
#include "model/file.h"
#include "model/cloth.h"
#include "model/material.h"
#include "model/mesh.h"
#include "effect/water.h"
#include "stage/piece/particles.h"
#include "stage/piece/ocp2.h"
#include <xbox.h>
#include <algorithm>
#include <cstring>
#include <map>
#include <memory>
#include <stdexcept>
#include <unordered_map>
#include <vector>

namespace ngb
{
namespace
{
using content::PackView;
using content::Record;
using content::ResourceKind;
using content::XprView;
using Buffer = std::vector<std::byte>;
static_assert(sizeof(MeshLighting) == 80);
static_assert(sizeof(D3DResource) == 12 && sizeof(D3DTexture) == 20 &&
              sizeof(D3DPushBuffer) == 24);
static_assert(offsetof(Mesh, parts) - offsetof(Mesh, scale) == 144 - 24);
static_assert(offsetof(MeshPart, sphere) - offsetof(MeshPart, unk_8) == 8);
static_assert(offsetof(Material, stages) - offsetof(Material, index_bytes) ==
              96 - 24);
static_assert(sizeof(TextureStage) - offsetof(TextureStage, unk_8) == 64 - 8);

void copy(void *to, Record from, size_t offset, size_t size)
{
    std::memcpy(to, from.slice(offset, size).bytes().data(), size);
}

// The mesh's fixed part occupies 144 bytes on disc. Each 32-byte part
// has one pointer. All consumers mutate the same widened record.
Mesh *expand_mesh(Buffer &storage, Record raw)
{
    size_t count = raw.u32(8);
    raw.slice(144, 32 * count);
    storage.resize(offsetof(Mesh, parts) + count * sizeof(MeshPart));
    auto mesh = reinterpret_cast<Mesh *>(storage.data());
    copy(mesh, raw, 0, 20);
    copy(&mesh->scale, raw, 24, 144 - 24);
    for (size_t i = 0; i < count; ++i) {
        auto &part = mesh->parts[i];
        copy(&part, raw, 144 + 32 * i, 4);
        copy(part.unk_8, raw, 144 + 32 * i + 8, 24);
    }
    return mesh;
}

// Preserve the loader's variable-length walk. On disk a material starts
// with 96 bytes, optionally followed by lighting, then 64 bytes per stage.
size_t expand_material(Record raw, size_t &at, Buffer &out, size_t runs,
                       size_t textures)
{
    auto m = raw.slice(at, 96);
    size_t light = m.u32(32) ? sizeof(MeshLighting) : 0;
    size_t count = m.u32(8);
    if (count > 4 || m.u32(4) >= runs ||
        m.u32(16) > MATERIAL_DRAW_RUN_INDICES) {
        raw.fail(at, "invalid run, draw type or stage count");
    }
    auto hooks = m.slice(80, 16).bytes();
    if (std::find(hooks.begin(), hooks.end(), std::byte{}) == hooks.end()) {
        raw.fail(at + 80, "unterminated material hooks");
    }
    auto begin = out.size();
    out.resize(begin + offsetof(Material, stages) + light +
               count * sizeof(TextureStage));
    auto material = reinterpret_cast<Material *>(out.data() + begin);
    copy(material, m, 0, 4);
    material->run_index = m.u32(4);
    material->stage_count = unsigned(count);
    copy(material->unk_c, m, 12, 4);
    material->draw = m.i32(16);
    material->index_offset = m.u32(20);
    copy(&material->index_bytes, m, 24, 96 - 24);
    at += 96;
    auto body = out.data() + begin + offsetof(Material, stages);
    if (light) {
        copy(body, raw, at, light);
        at += light;
    }
    auto stages = reinterpret_cast<TextureStage *>(body + light);
    for (size_t j = 0; j < count; ++j, at += 64) {
        auto &stage = stages[j];
        stage.unk_0 = raw.i32(at);
        stage.texture_index = raw.i32(at + 4);
        if (stage.texture_index >= 0 &&
            size_t(stage.texture_index) >= textures) {
            raw.fail(at + 4, "texture outside model prefix");
        }
        copy(stage.unk_8, raw, at + 8, 64 - 8);
    }
    return m.u32(16);
}

template <typename T> T *cloth_array(Record raw, size_t slot, size_t count)
{
    size_t offset = raw.u32(slot);
    if (count > raw.size() / sizeof(T) || offset % alignof(T)) {
        raw.fail(slot, "invalid cloth array");
    }
    auto data = raw.slice(offset, count * sizeof(T)).bytes().data();
    return reinterpret_cast<T *>(const_cast<std::byte *>(data));
}

ClothMesh expand_cloth(Record raw)
{
    static_assert(sizeof(ClothAnchor) == 96 && sizeof(ClothVertex) == 16 &&
                  sizeof(StartNormal) == 16);
    ClothMesh value{};
    value.anchor_count = raw.u32(0);
    value.anchors = cloth_array<ClothAnchor>(raw, 4, value.anchor_count);
    value.chain_length = raw.u32(8);
    value.chain_count = raw.u32(12);
    value.vertex_count = raw.u32(16);
    value.vertices = cloth_array<ClothVertex>(raw, 20, value.vertex_count);
    value.start_normal_count = raw.u32(24);
    value.start_normals =
        cloth_array<StartNormal>(raw, 28, value.start_normal_count);
    value.triangle_count = raw.u32(32);
    value.triangles =
        cloth_array<unsigned short[3]>(raw, 36, value.triangle_count);
    value.sphere_scale = raw.f32(40);
    value.closed = raw.i32(44);
    value.weight = raw.f32(48);
    value.velocity_kept = raw.f32(52);
    value.stiffness = raw.f32(56);
    return value;
}

struct ParticleStorage {
    PieceParticleEntry entry{};
    std::vector<PieceParticleDraw> draws;
    unsigned stride{};
};

struct WaterStorage {
    Buffer block;
    std::vector<Buffer> groups;
};

struct ModelBinding {
    std::map<unsigned, PackView> particle_files;
    std::unordered_map<const void *, ParticleStorage> particles;
    RecordStore records;
    std::unordered_map<const void *, WaterStorage> waters;
    std::unordered_map<const void *, ClothMesh> cloths;
    std::unordered_map<uint32_t, Buffer> mesh_storage;
    std::vector<Mesh *> meshes;
    ModelXprHeader header{};
    XPR_HEADER *xpr;
    XprView view;
    std::unordered_map<const void *, Buffer> blocks;
    std::unordered_map<const void *, content::RecordedStrips> recorded;
    size_t index_budget = 1U << 24;
    size_t next = 0;
    size_t bytes = 0;
    unsigned load = 0;
    bool released = false;

    void expect(Record source, ResourceKind kind)
    {
        if (next >= view.resources.size() ||
            view.resources[next].kind != kind) {
            source.fail(0, "mismatched XPR resource " + std::to_string(next));
        }
        ++next;
    }

    void expand_block(Record raw, const Mesh &mesh)
    {
        size_t count = raw.u32(0);
        size_t parts = raw.u32(4);
        if (parts != mesh.part_count) {
            raw.fail(4, "mesh part count differs from material count");
        }
        raw.slice(8, 32 * count);
        auto &out = blocks[raw.bytes().data() - 8];
        out.resize(offsetof(MeshRuns, runs) + count * sizeof(VertexRun));
        auto runs = reinterpret_cast<MeshRuns *>(out.data());
        std::memcpy(runs->block_head, raw.bytes().data() - 8, 8);
        runs->count = unsigned(count);
        runs->material_count = unsigned(parts);
        size_t at = 8;
        for (size_t i = 0; i < count; ++i, at += 32) {
            auto &run = runs->runs[i];
            run.vertex_shader = raw.u32(at);
            run.copies_mark = raw.i32(at + 4);
            run.vertex_count = raw.u32(at + 12);
            run.stride = raw.u32(at + 16);
            run.resource_count = raw.u32(at + 20);
            run.indices_marker = raw.u32(at + 24);
            if (!run.resource_count ||
                run.resource_count > view.resources.size() - next) {
                raw.fail(at + 20, "invalid vertex resource count");
            }
            expect(raw, ResourceKind::vertex);
            if (run.copies_mark &&
                (!run.stride || !run.vertex_count || run.stride > UINT16_MAX ||
                 run.vertex_count > UINT16_MAX ||
                 run.vertex_count >
                     view.resources[next - 1].data.size() / run.stride)) {
                raw.fail(at + 12, "writable vertices exceed the source buffer");
            }
            next += run.resource_count - 1;
            if (!run.indices_marker) {
                expect(raw, ResourceKind::index);
            }
        }
        for (size_t i = 0; i < parts; ++i) {
            auto run = raw.u32(at + 4);
            auto draw =
                expand_material(raw, at, out, count, header.texture_count);
            if (draw != MATERIAL_DRAW_RUN_INDICES) {
                expect(raw, ResourceKind::push);
                if (draw == MATERIAL_DRAW_PUSH_BUFFER) {
                    const auto &push = view.resources[next - 1];
                    auto vertices = raw.u32(8 + size_t(run) * 32 + 12);
                    recorded.emplace(push.header.bytes().data(),
                                     content::recorded_strips(
                                         push.data, vertices, index_budget));
                }
            }
        }
        if (at != raw.size()) {
            raw.fail(at, "material block has trailing data");
        }
    }

    ModelBinding(const PackView &file, Record section)
        : xpr(reinterpret_cast<XPR_HEADER *>(
              const_cast<std::byte *>(section.bytes().data()))),
          view(section.bytes())
    {
        auto info = file.second_table();
        if (!info || view.blocks.empty() || file.count() > MODEL_SECTIONS) {
            section.fail(0, "missing model header or invalid section table");
        }
        // Save checked directories before the source marks the nested
        // packs as relocated. Their offset tables stay relative on arm64.
        if (file.count() > MODEL_SECTION_EXTRAS) {
            if (auto section = file.bounded_entry(MODEL_SECTION_EXTRAS)) {
                PackView extras(section->bytes());
                for (unsigned kind : {MODEL_EXTRA_PTWV, MODEL_EXTRA_FS01,
                                      MODEL_EXTRA_OCP2, MODEL_EXTRA_BUBBLES}) {
                    if (extras.count() > kind) {
                        if (auto entries = extras.bounded_entry(kind)) {
                            particle_files.try_emplace(kind, entries->bytes());
                        }
                    }
                }
            }
        }
        auto head = view.blocks.front();
        std::memcpy(header.block_head, head.bytes().data() - 8, 8);
        header.version = head.u32(0);
        header.texture_count = head.u32(4);
        copy(header.unk_10, head, 8, 8);
        header.data_offset = head.u32(20);
        header.data_size = head.u32(24);
        if (header.data_offset) {
            section.slice(0, xpr->dwTotalSize)
                .slice(header.data_offset, header.data_size);
        }
        for (unsigned i = 0; i < header.texture_count; ++i) {
            expect(head, ResourceKind::texture);
        }
        auto directory = file.bounded_entry(MODEL_SECTION_MESHES);
        if (!directory) {
            head.fail(0, "missing model meshes");
        }
        PackView source(directory->bytes());
        if (source.count() != info->u16(2) ||
            source.count() + 1 != view.blocks.size()) {
            head.fail(0, "inconsistent mesh directory");
        }
        for (size_t i = 0; i < source.count(); ++i) {
            auto raw = source.bounded_entry(i);
            if (!raw) {
                directory->fail(i, "missing mesh");
            }
            auto [item, fresh] = mesh_storage.try_emplace(source.offset(i));
            auto mesh = fresh ? expand_mesh(item->second, *raw)
                              : reinterpret_cast<Mesh *>(item->second.data());
            meshes.push_back(mesh);
            expand_block(view.blocks[i + 1], *mesh);
        }
        if (file.count() > MODEL_SECTION_CLOTHS) {
            if (auto first = file.bounded_entry(MODEL_SECTION_CLOTHS)) {
                PackView section(first->bytes());
                for (size_t mesh = 0; mesh < section.count(); ++mesh) {
                    auto second = section.bounded_entry(mesh);
                    if (!second) {
                        continue;
                    }
                    PackView list(second->bytes());
                    for (size_t j = 0; j < list.count(); ++j) {
                        auto raw = list.bounded_entry(j).value();
                        cloths.try_emplace(raw.bytes().data(),
                                           expand_cloth(raw));
                    }
                }
            }
        }
        if (next != view.resources.size()) {
            head.fail(0, "unclaimed model resource");
        }
    }
};

thread_local std::unordered_map<ModelFile *, std::unique_ptr<ModelBinding>>
    models;
thread_local std::map<uintptr_t, ModelBinding *> streams;
thread_local unsigned loads;
ModelBinding &stream(XPR_HEADER *header)
{
    return *find_bound(streams, header, "model");
}
} // namespace

void bind_model(ModelFile *file, int bytes)
{
    PackView pack(
        {reinterpret_cast<std::byte *>(file), bytes > 0 ? size_t(bytes) : 0});
    auto xpr = pack.bounded_entry(MODEL_SECTION_XPR);
    if (!xpr) {
        throw std::runtime_error("model lacks XPR");
    }
    auto view = std::make_unique<ModelBinding>(pack, *xpr);
    view->bytes = size_t(bytes);
    auto address = uintptr_t(view->xpr);
    if (models.contains(file) || streams.contains(address)) {
        throw std::runtime_error("model file is still bound");
    }
    view->load = ++loads;
    auto [it, added] = models.try_emplace(file, std::move(view));
    streams.emplace(address, it->second.get());
}

Mesh *model_mesh(ModelFile *file, int index)
{
    return find_entry(find_bound(models, file, "model")->meshes, index, "mesh",
                      file);
}

ClothMesh *model_cloth(ModelFile *file, void *entry)
{
    return &find_bound(find_bound(models, file, "model")->cloths, entry,
                       "cloth");
}

ModelXprHeader *model_header(XPR_HEADER *xpr)
{
    return &stream(xpr).header;
}

MeshRuns *model_runs(XPR_HEADER *xpr, unsigned int *block)
{
    if (!block) {
        return nullptr;
    }
    return reinterpret_cast<MeshRuns *>(
        find_bound(stream(xpr).blocks, block, "run of strips").data());
}

static ModelBinding &model_owner(D3DResource *resource)
{
    auto owner = streams.upper_bound(uintptr_t(resource));
    if (owner == streams.begin()) {
        throw std::runtime_error("resource outside an active XPR");
    }
    return *(--owner)->second;
}
const content::RecordedStrips &model_strips(D3DPushBuffer *commands)
{
    auto &recorded = model_owner(commands).recorded;
    auto found = recorded.find(commands);
    if (found == recorded.end()) {
        throw std::runtime_error("unknown recorded model commands");
    }
    return found->second;
}
const content::XprResource &model_resource(D3DResource *resource)
{
    const auto &resources = model_owner(resource).view.resources;
    auto found = std::lower_bound(
        resources.begin(), resources.end(), uintptr_t(resource),
        [](const auto &entry, uintptr_t address) {
            return uintptr_t(entry.header.bytes().data()) < address;
        });
    if (found == resources.end() ||
        found->header.bytes().data() != static_cast<void *>(resource)) {
        throw std::runtime_error("unknown model resource");
    }
    return *found;
}

unsigned models_loaded()
{
    return loads;
}

unsigned model_load(const D3DResource *resource)
{
    auto owner = streams.upper_bound(uintptr_t(resource));
    if (owner == streams.begin()) {
        return 0;
    }
    const auto &model = *(--owner)->second;
    const auto end = uintptr_t(model.xpr) + model.xpr->dwTotalSize;
    return uintptr_t(resource) < end ? model.load : 0;
}

unsigned char *model_vertices(D3DResource *buffer, unsigned bytes)
{
    const auto &entry = model_resource(buffer);
    if (entry.kind != ResourceKind::vertex) {
        entry.header.fail(0, "stream is not a vertex buffer");
    }
    auto range = entry.data.slice(0, bytes).bytes();
    return reinterpret_cast<unsigned char *>(
        const_cast<std::byte *>(range.data()));
}

void *resource_data(D3DResource *resource)
{
    return const_cast<std::byte *>(
        model_resource(resource).data.bytes().data());
}

const unsigned short *resource_indices(D3DResource *resource, unsigned offset,
                                       unsigned bytes)
{
    const auto &entry = model_resource(resource);
    auto strip = entry.data.slice(offset, bytes);
    auto data = strip.bytes().data();
    if ((entry.kind != ResourceKind::index &&
         entry.kind != ResourceKind::push) ||
        (uintptr_t(data) | bytes) % sizeof(unsigned short)) {
        entry.data.fail(offset, "invalid triangle strip source or alignment");
    }
    return reinterpret_cast<const unsigned short *>(data);
}

void model_buffer_access(XPR_HEADER *xpr, void *data, unsigned long bytes,
                         unsigned long mode)
{
    // Both Xbox cache policies require writable CPU memory. The Mac owns
    // writable storage throughout and publishes GPU data separately.
    const auto &loaded = stream(xpr);
    auto offset = uintptr_t(data) - uintptr_t(loaded.xpr);
    auto length = loaded.xpr->dwTotalSize;
    if (offset > length || bytes > length - offset ||
        (mode != PAGE_READWRITE &&
         mode != (PAGE_READWRITE | PAGE_WRITECOMBINE))) {
        throw std::runtime_error("invalid XPR access range or protection");
    }
}

PieceParticleEntry *particle_entry(ModelFile *file, unsigned section,
                                   unsigned index, unsigned stride)
{
    static_assert(sizeof(Jet) == 64 && sizeof(Fleck) == 80 &&
                  sizeof(PieceParticle) == 64);
    auto &model = *find_bound(models, file, "model");
    auto record =
        find_entry(model.particle_files, section, "extra section", file)
            .bounded_entry(index);
    if (!record) {
        return nullptr;
    }
    auto row = *record;
    auto *key = row.bytes().data();
    auto found = model.particles.find(key);
    if (found != model.particles.end()) {
        if (found->second.stride != stride) {
            row.fail(0, "particle stride changed");
        }
        return &found->second.entry;
    }
    auto count = row.u32(4);
    auto data = row.u32(8);
    auto draws = row.u32(12);
    if (row.u32(0) || !count || row.u32(20) || data < 32 || draws < data ||
        (stride != sizeof(Jet) && stride != sizeof(Fleck)) ||
        count > (draws - data) / stride) {
        row.fail(0, "invalid particle entry");
    }
    auto *live = const_cast<std::byte *>(
        row.slice(data, size_t(count) * stride).bytes().data());
    if (uintptr_t(live) % alignof(PieceParticle)) {
        row.fail(data, "misaligned particles");
    }
    // The empty draw list is scratch space for pointers into the particles.
    // Grow the slots only. All pieces share the same writable particle bytes.
    row.slice(draws, size_t(count) * 8);
    ParticleStorage storage;
    storage.stride = stride;
    storage.draws.resize(count);
    storage.entry.count = count;
    storage.entry.particles = reinterpret_cast<PieceParticle *>(live);
    storage.entry.draws = storage.draws.data();
    storage.entry.frame = row.i32(16);
    storage.entry.relocated = 1;
    return &model.particles.emplace(key, std::move(storage))
                .first->second.entry;
}

void *widen_extra(ModelFile *file, unsigned section, unsigned index,
                  const PackedLayout &layout)
{
    auto &model = *find_bound(models, file, "model");
    auto entry =
        find_entry(model.particle_files, section, "extra section", file)
            .bounded_entry(index);
    return entry ? model.records.bind(*entry, 0, layout, 1) : nullptr;
}

// A water block leads to its groups, and each group to its points, by 4-byte
// offsets with the next record right behind them. Widen both lists here. The
// points stay in the file.
PtwvBlock *water_block(ModelFile *file, unsigned index, PtwvGroup *no_group,
                       PtwvPoint *no_point)
{
    static_assert(offsetof(PtwvBlock, groups) == 32 &&
                  offsetof(PtwvGroup, points) == 16 &&
                  offsetof(PtwvPoint, vertex_offsets) == 20);
    auto &model = *find_bound(models, file, "model");
    auto item = find_entry(model.particle_files, MODEL_EXTRA_PTWV,
                           "extra section", file)
                    .bounded_entry(index);
    if (!item) {
        return nullptr;
    }
    auto *key = item->bytes().data();
    auto found = model.waters.find(key);
    if (found == model.waters.end()) {
        if (item->u32(8)) {
            item->fail(8, "relocated water block");
        }
        auto block = item->tail(item->u32(16));
        size_t group_count = block.u32(28);
        block.slice(32, group_count * 4);
        WaterStorage storage;
        storage.block.resize(32 + group_count * sizeof(PtwvGroup *));
        copy(storage.block.data(), block, 0, 32);
        auto **groups =
            reinterpret_cast<PtwvBlock *>(storage.block.data())->groups;
        for (size_t i = 0; i < group_count; ++i) {
            if (block.i32(32 + 4 * i) == PTWV_NONE) {
                groups[i] = no_group;
                continue;
            }
            auto group = block.tail(block.u32(32 + 4 * i));
            size_t point_count = group.u32(12);
            group.slice(16, point_count * 4);
            auto &wide = storage.groups.emplace_back(
                16 + point_count * sizeof(PtwvPoint *));
            copy(wide.data(), group, 0, 16);
            groups[i] = reinterpret_cast<PtwvGroup *>(wide.data());
            for (size_t j = 0; j < point_count; ++j) {
                if (group.i32(16 + 4 * j) == PTWV_NONE) {
                    groups[i]->points[j] = no_point;
                    continue;
                }
                auto point = group.tail(group.u32(16 + 4 * j));
                auto data = point.slice(0, 20 + size_t(point.u32(16)) * 4)
                                .bytes()
                                .data();
                if (uintptr_t(data) % alignof(PtwvPoint)) {
                    point.fail(0, "misaligned water point");
                }
                groups[i]->points[j] = reinterpret_cast<PtwvPoint *>(
                    const_cast<std::byte *>(data));
            }
        }
        found = model.waters.emplace(key, std::move(storage)).first;
    }
    return reinterpret_cast<PtwvBlock *>(found->second.block.data());
}

void release_model(ModelFile *file)
{
    auto &model = *find_bound(models, file, "model");
    if (model.released) {
        throw std::runtime_error("releasing an unbound model file");
    }
    model.released = true;
}

void model_bytes_replaced(const void *start, size_t bytes)
{
    if (!bytes) {
        return;
    }
    const auto from = uintptr_t(start);
    std::erase_if(models, [&](const auto &entry) {
        const auto at = uintptr_t(entry.first);
        const auto &model = *entry.second;
        const bool overlaps =
            from < at ? at - from < bytes : from - at < model.bytes;
        if (!model.released || !overlaps) {
            return false;
        }
        streams.erase(uintptr_t(model.xpr));
        return true;
    });
}

size_t bound_models(BoundModel *out, size_t limit)
{
    size_t count = 0;
    for (const auto &[file, model] : models) {
        if (count < limit) {
            out[count] = {file, model->bytes, model->released};
        }
        ++count;
    }
    return count;
}
} // namespace ngb
