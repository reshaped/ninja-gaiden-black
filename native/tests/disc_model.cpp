#include "disc_files.h"
#include "content/disc.h"
#include "content/xpr.h"
#include "file/block.h"
#include "file/directory.h"
#include "model/file.h"
#include "model/material.h"
#include "model/mesh.h"
#include "model/model.h"
#include "render/texture_animation.h"
#include "render/vertex_buffer_pool.h"
#include "movie/player.h"
#include "system/main.h"
#include <d3d8.h>
#include <cstring>
#include "model/shape.h"
#include "model_bindings.h"
#include "model_draws.h"
#include "stage/piece/particles.h"
#include "stage/piece/ocp2.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <set>
#include <stdexcept>

namespace
{
unsigned check_copies(ModelFile *file, int index, Mesh *mesh)
{
    auto *copies = mesh_vertex_copies_make(file, index);
    auto *copy = copies;
    unsigned count = 0;
    for (unsigned j = 0; j < mesh->runs->count; ++j) {
        auto &run = mesh->runs->runs[j];
        if (!run.copies_mark) {
            continue;
        }
        assert(copy && copy->source == run.copies_source);
        assert(copy->size == run.vertex_count * run.stride && copy->size);
        auto *source = vertex_buffer_data(copy->source);
        auto *a = vertex_buffer_data(&copy->copies[0]);
        auto *b = vertex_buffer_data(&copy->copies[1]);
        assert(source != a && source != b && a != b);
        assert(!std::memcmp(source, a, copy->size));
        assert(!std::memcmp(source, b, copy->size));
        auto before = source[0];
        a[0] ^= 1;
        assert(b[0] == before && source[0] == before);
        for (int frame = 0; frame < 2; ++frame) {
            system_state.frame_count = frame;
            vertex_copies_select(copies);
            assert(run.vertices == &copy->copies[frame]);
        }
        ++count;
        copy = copy->next;
    }
    assert(!copy);
    assert(vertex_copies_release(copies, vertex_buffer_pool) == bool(count));
    for (unsigned j = 0; j < mesh->runs->count; ++j) {
        auto &run = mesh->runs->runs[j];
        assert(!run.copies_mark || run.vertices == run.copies_source);
    }
    return count;
}

unsigned check_animations(ModelFile *file, int mesh)
{
    if (!model_file_info(file)
             ->section_kinds[MODEL_SECTION_TEXTURE_ANIMATIONS]) {
        return 0;
    }
    unsigned records = 0;
    for (int i = 0; i < 2; ++i) {
        auto *owner = texture_animations_make(file, mesh);
        if (!owner) {
            assert(!i);
            return 0;
        }
        auto *set = owner->set;
        assert(set->file == file && set->mesh == mesh && set->relocated == i);
        ++system_state.frame_count;
        texture_animations_tick(owner);
        records = set->count;
        texture_animation_sets_release(set, owner->set_count);
        texture_animations_owner_release(owner);
        assert(owner->free && set->free);
    }
    return records;
}

// Synthetic placement. The recorded routes never show a movie over a released
// model, so put one there and run the game's own surface setup.
void check_movie_over_model(const ngb::content::Disc &disc, size_t id)
{
    constexpr size_t surface = MOVIE_WIDTH * MOVIE_HEIGHT * 4;
    const auto bytes = disc_file(disc, id);
    assert(bytes.size() < surface);
    void *memory = nullptr;
    assert(!posix_memalign(&memory, FILE_PAGE_ALIGN, 2 * surface));
    const std::unique_ptr<void, decltype(&std::free)> heap(memory, std::free);
    const auto kept = system_state.blocks[0];
    system_state.blocks[0].address = memory;
    system_state.blocks[0].size = 2 * surface;
    auto *start = static_cast<char *>(memory);
    const auto bind = [&](size_t offset) {
        std::memcpy(start + offset, bytes.data(), bytes.size());
        auto *file = reinterpret_cast<ModelFile *>(start + offset);
        ngb::bind_model(file, int(bytes.size()));
        return file;
    };
    const auto xpr = [](ModelFile *file) {
        return static_cast<XPR_HEADER *>(
            pack_entry(&file->pack, MODEL_SECTION_XPR));
    };
    const auto gone = [](ModelFile *file, XPR_HEADER *stream) {
        try {
            ngb::model_mesh(file, 0);
            assert(false);
        } catch (const std::out_of_range &) {
        }
        try {
            ngb::model_header(stream);
            assert(false);
        } catch (const std::out_of_range &) {
        }
    };
    auto *file = bind(0);
    auto *stream = xpr(file);
    auto *mesh = ngb::model_mesh(file, 0);
    auto *header = ngb::model_header(stream);
    ngb::release_model(file);
    ngb::model_bytes_replaced(start + 1, 0);
    ngb::model_bytes_replaced(start + bytes.size(), 1);
    assert(ngb::model_mesh(file, 0) == mesh);
    assert(ngb::model_header(stream) == header);
    ngb::model_bytes_replaced(start + bytes.size() - 1, 1);
    gone(file, stream);

    // Reuse the same address and retire a second file beside it. One write
    // intersects the last byte of the first and the first byte of the next.
    file = bind(0);
    auto *other = bind(surface);
    ngb::release_model(file);
    ngb::release_model(other);
    ngb::model_bytes_replaced(start + bytes.size() - 1,
                              surface - bytes.size() + 2);
    gone(file, stream);
    gone(other, xpr(other));
    file = bind(0);
    ngb::release_model(file);
    const auto first = FileAddress(memory);
    movie_textures_init(first, first + surface);
    assert(!ngb::bound_models(nullptr, 0));
    gone(file, stream);
    system_state.blocks[0] = kept;
    std::printf("Released model %zu outlived its block, not a movie surface\n",
                id);
}
} // namespace

void check_disc_models(const ngb::content::Disc &disc)
{
    unsigned copies = 0, animations = 0, strips = 0, textured = 0;
    unsigned particle_lists = 0, small = 0, large = 0;
    unsigned long long indices = 0, recorded_indices = 0;
    unsigned recorded = 0, buffers = 0;
    unsigned files = 0, meshes = 0, parts = 0, cloths = 0, shapes = 0,
             vertices = 0;
    std::set<size_t> three_bones;
    const auto &entries = disc.directory().files;
    for (size_t id = 0; id < entries.size(); ++id) {
        if (entries[id].kind != FILE_MODEL || !entries[id].size) {
            continue;
        }
        try {
            auto bytes = disc_file(disc, id);
            ngb::content::PackView base(bytes);
            ngb::content::XprView graphics(
                base.bounded_entry(MODEL_SECTION_XPR)->bytes());
            auto *file = reinterpret_cast<ModelFile *>(bytes.data());
            ngb::bind_model(file, int(bytes.size()));
            // Cross-check each directory before the loader marks the nested
            // pack relocated. Re-open the same entry after model_file_load.
            struct Sample {
                unsigned kind, index, stride;
                PieceParticleEntry *entry;
            };
            std::vector<Sample> samples;
            if (base.count() > MODEL_SECTION_EXTRAS &&
                base.bounded_entry(MODEL_SECTION_EXTRAS)) {
                ngb::content::PackView extras(
                    base.bounded_entry(MODEL_SECTION_EXTRAS)->bytes());
                for (unsigned kind : {MODEL_EXTRA_FS01, MODEL_EXTRA_OCP2}) {
                    if (extras.count() <= kind || !extras.bounded_entry(kind)) {
                        continue;
                    }
                    ngb::content::PackView list(
                        extras.bounded_entry(kind)->bytes());
                    for (unsigned i = 0; i < list.count(); ++i) {
                        auto row = list.bounded_entry(i);
                        if (!row) {
                            continue;
                        }
                        auto count = row->u32(4);
                        assert(count && row->u32(12) > row->u32(8));
                        auto stride = (row->u32(12) - row->u32(8)) / count;
                        assert(stride == sizeof(Jet) ||
                               stride == sizeof(Fleck));
                        auto *entry =
                            ngb::particle_entry(file, kind, i, stride);
                        assert(entry && entry->relocated &&
                               entry->count == count && !entry->draw_count);
                        assert(reinterpret_cast<const std::byte *>(
                                   entry->particles) ==
                               row->bytes().data() + row->u32(8));
                        assert(entry->draws &&
                               !entry->draws[count - 1].particle);
                        samples.push_back({kind, i, stride, entry});
                        ++particle_lists;
                        small += stride == sizeof(Jet);
                        large += stride == sizeof(Fleck);
                    }
                }
            }
            auto n = model_file_load(file);
            assert(n >= 0 && size_t(n) + 1 == graphics.blocks.size());
            assert(model_file_load(file) == n);
            for (auto s : samples) {
                assert(ngb::particle_entry(file, s.kind, s.index, s.stride) ==
                       s.entry);
            }
            auto *xpr = static_cast<XPR_HEADER *>(
                pack_entry(&file->pack, MODEL_SECTION_XPR));
            assert(xpr->dwMagic == XPR_MAGIC_REGISTERED);
            auto header = ngb::model_header(xpr);
            for (size_t j = 0; j < header->texture_count; ++j) {
                auto texture = model_file_texture(file, int(j));
                assert(texture == model_file_texture_inline(file, j));
                assert(ngb::resource_data(texture) ==
                       graphics.resources[j].data.bytes().data());
            }
            auto *model = model_acquire(file, 0);
            assert(model && model->file == file);
            auto cloth = pack_child(&file->pack, MODEL_SECTION_CLOTHS);
            auto shape = pack_child(&file->pack, MODEL_SECTION_SHAPES);
            for (int i = 0; i < n; ++i) {
                auto *mesh = model_file_mesh(file, i);
                auto raw = graphics.blocks.at(i + 1);
                assert(mesh->runs->count == raw.u32(0));
                assert(mesh->part_count == raw.u32(4));
                for (unsigned j = 0; j < mesh->runs->count; ++j) {
                    const auto &run = mesh->runs->runs[j];
                    assert(run.vertex_count == raw.u32(8 + 32 * j + 12));
                    assert(run.stride == raw.u32(8 + 32 * j + 16));
                    assert(run.vertices && ngb::resource_data(run.vertices));
                    assert(bool(run.indices) == !raw.u32(8 + 32 * j + 24));
                    ++vertices;
                }
                for (unsigned j = 0; j < mesh->part_count; ++j) {
                    auto *m = mesh->parts[j].material;
                    assert(m && m->run >= mesh->runs->runs &&
                           m->run < mesh->runs->runs + mesh->runs->count);
                    // The chip blends in mode 1 by one weight and in 3 by two.
                    const auto format =
                        m->run->vertex_shader & D3DFVF_POSITION_MASK;
                    assert(format == D3DFVF_XYZ     ? m->vertex_blend == 0
                           : format == D3DFVF_XYZB1 ? m->vertex_blend == 1
                                                    : format == D3DFVF_XYZB2 &&
                                                          m->vertex_blend == 3);
                    if (format == D3DFVF_XYZB2) {
                        three_bones.insert(id);
                    }
                    if (m->draw != MATERIAL_DRAW_RUN_INDICES) {
                        assert(ngb::resource_data(m->push_buffer));
                    } else {
                        assert(m->run->indices);
                    }
                    for (unsigned k = 0; k < m->stage_count; ++k) {
                        auto texture = material_stage_inline(m, k)->texture;
                        textured += texture != nullptr;
                        assert(!texture ||
                               (texture >= header->textures &&
                                texture <
                                    header->textures + header->texture_count));
                    }
                    if (m->draw == MATERIAL_DRAW_PUSH_BUFFER) {
                        ++buffers;
                        const auto &commands =
                            ngb::model_strips(m->push_buffer);
                        assert(!commands.empty());
                        for (const auto &strip : commands) {
                            ++recorded;
                            recorded_indices += strip.size();
                            assert(strip.size() >= 3);
                            for (auto vertex : strip) {
                                assert(vertex < m->run->vertex_count);
                            }
                        }
                    } else {
                        auto *source = m->draw == MATERIAL_DRAW_RUN_INDICES
                                           ? m->run->indices
                                           : m->push_buffer;
                        unsigned offset = m->draw == MATERIAL_DRAW_RUN_INDICES
                                              ? m->index_offset
                                              : PUSH_BUFFER_INDICES_OFFSET;
                        auto *strip = ngb::resource_indices(source, offset,
                                                            m->index_bytes);
                        assert(reinterpret_cast<const unsigned char *>(strip) ==
                               static_cast<unsigned char *>(
                                   ngb::resource_data(source)) +
                                   offset);
                        if (!strips) {
                            auto reject = [](D3DResource *buffer, unsigned at,
                                             unsigned size) {
                                try {
                                    ngb::resource_indices(buffer, at, size);
                                    assert(false);
                                } catch (const std::runtime_error &) {
                                }
                            };
                            reject(source, offset, 1);
                            reject(source, offset + 1, 2);
                            reject(source, ~1U, 4);
                            reject(m->run->vertices, 0, 2);
                        }
                        ++strips;
                        indices += m->index_bytes / 2;
                        for (unsigned k = 0; k < m->index_bytes / 2; ++k) {
                            assert(strip[k] < m->run->vertex_count);
                        }
                    }
                    ++parts;
                }
                if (cloth && pack_child(cloth, i)) {
                    assert(mesh->keeps_inverse);
                    ++cloths;
                }
                if (shape && pack_child(shape, i) &&
                    (model_file_shape(file, i)->flags &
                     MODEL_SHAPE_BLOCKS_CLOTH)) {
                    assert(mesh->keeps_inverse);
                    ++shapes;
                }
                assert(mesh == model_mesh(model, i));
                copies += check_copies(file, i, mesh);
                animations += check_animations(file, i);
                ++meshes;
            }
            model_release(model);
            xpr_data_cache(xpr);
            ngb::release_model(file);
            // The buffer is about to go back to the allocator.
            ngb::model_bytes_replaced(file, bytes.size());
            ++files;
        } catch (const std::exception &error) {
            throw std::runtime_error("model file " + std::to_string(id) + " " +
                                     error.what());
        }
    }
    assert(copies && animations && strips && indices && textured);
    assert(!ngb::bound_models(nullptr, 0));
    const auto model =
        std::find_if(entries.begin(), entries.end(), [](const auto &entry) {
            return entry.kind == FILE_MODEL && entry.size &&
                   entry.size < MOVIE_WIDTH * MOVIE_HEIGHT * 4;
        });
    assert(model != entries.end());
    check_movie_over_model(disc, size_t(model - entries.begin()));
    assert(buffers && recorded >= buffers && recorded_indices >= 3 * recorded);
    std::printf("%u recorded buffers, %u strips, %llu bounded indices\n",
                buffers, recorded, recorded_indices);
    assert(!three_bones.empty());
    std::printf("Model files with vertices on three bones:");
    for (const auto id : three_bones) {
        std::printf(" %zu", id);
    }
    std::puts("");
    assert(small && large);
    std::printf("%u particle lists, %u short and %u long records by stride\n",
                particle_lists, small, large);
    std::printf("%u indexed strips, %llu bounded indices\n", strips, indices);
    std::printf("%u writable vertex pairs, %u texture animations reopened\n",
                copies, animations);
    assert(files && meshes && vertices && parts && shapes && cloths);
    std::printf("Source loaded %u models, %u meshes, %u runs, %u parts, %u "
                "cloth meshes, %u cloth blockers\n",
                files, meshes, vertices, parts, cloths, shapes);
}
