#include "app/arguments.h"
#include "disc_files.h"
#include "app/console.h"
#include "app/session.h"
#include "disc_input.h"
#include "disc_sound.h"
#include "disc_link.h"
#include "disc_picture.h"
#include "frame_copies.h"
#include "source_frame.h"
#include "skips.h"
#include "stop.h"
#include "render/graphics.h"
#include "render/state_cache.h"
#include "render/stencil.h"
#include "model/mesh.h"
#include "mac/player_profile.h"
#include "mac/window.h"
#include "content/disc.h"
#include "disc_read.h"
#include "disc_starts.h"
#include "app/utility_drive.h"
#include "flash_step/flash_step.h"
#include "observed.h"
#include "test_clock.h"
#include "d3d8/device.h"
#include <memory>
#include <optional>
#include <string_view>
RouteEnd route_end = RouteEnd::Entry;
const char *profile_path{};
bool entry_seen, trail_seen, skip_startup_movie;
const char *start_profile, *kept_profile;
std::optional<unsigned char> synthetic_difficulty;
#include "archive_device.h"
#include "save/saved_game.h"
#include "camera/request.h"
#include "camera/script.h"
#include "content/map.h"
#include "file/directory.h"
#include "file/read.h"
#include "file/root.h"
#include "file/pack.h"
#include "lighting/fog.h"
#include "lighting/light_group.h"
#include "map/file.h"
#include "map/ids.h"
#include "map/mark_box.h"
#include "pack_bindings.h"
#include "scene/commands.h"
#include "scene/scene.h"
#include "scene/command_codes.h"
#include "scene/list.h"
#include <algorithm>
#include <cassert>
#include <charconv>
#include <climits>
#include <cstring>
#include <stdexcept>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <malloc/malloc.h>
#include <thread>

extern void protect_unused_devices();
extern void check_disc_effect_rows();
extern void check_device_math();
extern int check_archive_pieces(const char *root);
extern void check_disc_banks(const ngb::content::Disc &);
extern void check_disc_motion(const ngb::content::Disc &);
extern void check_disc_groups(const ngb::content::Disc &);
extern void check_disc_events(const ngb::content::Disc &);
extern void check_borrowed_maps(const ngb::content::Disc &);
extern unsigned event_stop_index, flash_search_index;
// Whether this run is about where Flash Step lands.
bool flash_search;
extern void choose_event_start();
extern void check_event_stop();
extern void choose_search_start();
extern void check_flash_search();
extern void check_piece_records(const ngb::content::Disc &);
extern void choose_piece_start();
extern void check_forced_pieces();
extern void check_disc_records(const ngb::content::Disc &);
extern void choose_record_start();
extern void check_forced_records();
extern bool choose_synthetic_start(char **words);
extern void list_synthetic_starts(const ngb::content::Disc &, int difficulty);
extern void force_disc_stop(const ngb::content::Disc &, std::string_view kind);

namespace
{
void check_tables(const ngb::content::Disc &disc)
{
    const DiscTables reference(disc);
    const auto &name = disc.bindings().directory_name;
    auto bytes = disc.read_named(name, ngb::directory_capacity);
    auto *live = loaded_directory->directory;
    assert(live && ngb::bind_directory(bytes.data(), bytes.size()) == live);
    // A well-formed directory with one different file length still
    // invalidates the mount's checked archive extents.
    auto first = ngb::content::Record(bytes, name).u32(0);
    bytes.at(first) ^= std::byte{1};
    auto changed = ngb::content::decode_directory(bytes);
    assert(changed.files[0].size != disc.directory().files[0].size);
    try {
        ngb::bind_directory(bytes.data(), bytes.size());
        std::abort();
    } catch (const std::runtime_error &) {
        assert(loaded_directory->directory == live &&
               loaded_directory->relocated);
        assert(live->files[0].size == int(disc.directory().files[0].size));
    }
    assert(scene_count > 0 && scene_count <= SCENE_LISTS);
    unsigned scripts = 0;
    for (int i = 0; i < scene_count; ++i) {
        auto file = scene_script_file(i);
        assert(file == reference.scene_script_files.at(i));
        scripts += file != FILE_KEY_NONE;
    }
    assert(scripts && scene_script_file(scene_count) == FILE_KEY_NONE);
    for (int i = 0; i < SCENE_COMMAND_CODES; ++i) {
        assert(scene_command_sizes[i].code == i);
        assert(scene_command_sizes[i].size ==
               reference.scene_command_sizes.at(i));
    }
    assert(scene_command_sizes[SCENE_COMMAND_CODES].code == UINT16_MAX);
    std::printf("Source startup scene limit %d, %u scripts, %d command sizes\n",
                scene_count, scripts, SCENE_COMMAND_CODES);
}
void compare(const LightingSet &live, const ngb::content::LightingSet &expected)
{
    assert(std::equal(expected.ambient.begin(), expected.ambient.end(),
                      live.ambient));
    for (size_t i = 0; i < expected.lights.size(); ++i) {
        const auto &a = live.lights[i];
        const auto &b = expected.lights[i];
        assert(bool(a.on) == b.on && a.tilt == b.tilt && a.turn == b.turn);
        assert(std::equal(b.color.begin(), b.color.end(), a.color));
    }
}

void compare(const Fog &live, const ngb::content::Fog &expected)
{
    assert(
        std::equal(expected.color.begin(), expected.color.end(), live.color));
    assert(live.mode == expected.mode && live.start == expected.start &&
           live.end == expected.end && live.density == expected.density);
}

void compare(GroupLight *live,
             const std::vector<ngb::content::GroupLight> &expected)
{
    for (const auto &light : expected) {
        assert(live && live->values && live->relocated);
        assert(live->kind == int(light.kind) && live->reach == light.reach &&
               bool(live->on) == light.on);
        compare(live->children, light.children);
        ++live;
    }
    assert(!live || live->kind == LIGHT_END);
}

// How many links lead past the table of their group.
unsigned links_past_table;

void compare(LightGroup *live,
             const std::vector<ngb::content::LightGroup> &expected)
{
    auto *const first = live;
    for (const auto &group : expected) {
        assert(live && live->lights);
        assert(live->bounds.angle_x == group.angle_x &&
               live->bounds.angle_y == group.angle_y);
        compare(live->lights, group.lights);
        for (const size_t link : group.linked) {
            if (link > expected.size()) {
                ++links_past_table;
            }
            assert(malloc_size(first) >= (link + 1) * sizeof(LightGroup));
            assert(!first[link].lights == (link >= expected.size()));
        }
        ++live;
    }
    assert(!live || !live->lights);
}

struct Observations {
    unsigned cameras = 0, labels = 0, paths = 0;
    unsigned maps = 0, defaults = 0, marks = 0, scenes = 0, staged = 0,
             lighting_commands = 0, fog_commands = 0;
};

void check_map(std::vector<std::byte> &bytes, Observations &seen)
{
    const auto reference = ngb::content::map_lighting(bytes);
    auto pack = reinterpret_cast<Pack *>(bytes.data());
    assert(map_file_relocate(pack, int(bytes.size())));
    map_file = reinterpret_cast<MapFile *>(pack);
    map_file_sections_resolve(map_sections, map_file);
    auto file = lighting_file();
    lighting_reset();
    if (file) {
        assert(file->sets && file->unit_sets);
        compare(lighting.current, reference.stage.value());
        compare(lighting.unit_current, reference.unit.value());
        compare(*file->sets, reference.stage.value());
        compare(*file->unit_sets, reference.unit.value());
        compare(file->groups, reference.groups);
        compare(file->unit_groups, reference.unit_groups);
    } else {
        assert(!reference.stage && !reference.unit);
    }
    auto fog = reinterpret_cast<FogFile *>(map_sections[MAP_SECTION_FOG]);
    if (fog && fog->fogs) {
        compare(*fog->fogs, reference.fog.value());
        compare(fog_state.current, reference.fog.value());
    } else {
        assert(!reference.fog && !fog_state.file_in_use);
        assert(fog_state.current.mode == D3DFOG_LINEAR &&
               fog_state.current.start == 0 && fog_state.current.end == 100);
        ++seen.defaults;
    }
    auto marks = reinterpret_cast<MapMarkBoxList *>(
        map_sections[MAP_SECTION_MARK_BOXES]);
    if (marks) {
        for (; marks->boxes; ++marks) {
            seen.marks += marks->count;
        }
    }
    ++seen.maps;
    lighting = {};
    fog_state = {};
    map_file = nullptr;
    std::fill_n(map_sections, MAP_SECTIONS, nullptr);
    ngb::release_pack(pack);
}

void check_scene(std::vector<std::byte> &bytes, unsigned selector,
                 Observations &seen)
{
    const auto reference = ngb::content::scene_lighting(bytes);
    auto pack = reinterpret_cast<Pack *>(bytes.data());
    scene_file_relocate(pack, int(bytes.size()));
    auto staged = static_cast<SceneStagedPrograms *>(
        ngb::scene_part(pack, SCENE_BLOCK_STAGED_PROGRAMS));
    if (staged) {
        ++seen.staged;
        assert(staged->labels || staged->points);
    }
    auto file = static_cast<LightingFile *>(
        ngb::scene_part(pack, SCENE_BLOCK_LIGHTING));
    auto fog = static_cast<FogFile *>(ngb::scene_part(pack, SCENE_BLOCK_FOG));
    assert(bool(file) == reference.stage.has_value() &&
           bool(file) == reference.unit.has_value() &&
           bool(fog) == reference.fog.has_value());
    if (file) {
        compare(*file->sets, reference.stage.value());
        compare(*file->unit_sets, reference.unit.value());
        compare(file->groups, reference.groups);
        compare(file->unit_groups, reference.unit_groups);
    }
    if (fog) {
        compare(*fog->fogs, reference.fog.value());
    }
    // Isolated command fixture. Only inspect commands present in the script.
    // The startup limit is left exactly as selected by the executable.
    if (selector < unsigned(scene_count)) {
        scene_index = selector;
        Load load{};
        load.file = scene_script_file(selector);
        load.start = reinterpret_cast<FileAddress>(pack);
        load.end = load.start + bytes.size();
        load.size = int(bytes.size());
        load.active = load.kept = 1;
        assert(file_block_add(&load));
        assert(scene_block(SCENE_BLOCK_FOG) == fog);
        assert(scene_block(SCENE_BLOCK_LIGHTING) == file);
        assert(scene_block(SCENE_BLOCK_STAGED_PROGRAMS) == staged);
        auto commands =
            static_cast<unsigned short *>(scene_block(SCENE_BLOCK_COMMANDS));
        auto data =
            ngb::content::PackView(bytes).find(SCENE_BLOCK_COMMANDS).value();
        assert(static_cast<const void *>(commands) == data.bytes().data());
        for (size_t at = 0;;) {
            auto code = data.u16(at);
            assert(code < SCENE_COMMAND_CODES);
            auto size = scene_command_sizes[code].size;
            assert(size >= 2 && size % 2 == 0);
            auto raw = data.slice(at, size);
            if (code == SCENE_COMMAND_END) {
                break;
            }
            auto cursor = commands + at / 2;
            if (code == SCENE_COMMAND_LIGHTING && file && raw.u16(2) == 0) {
                scene_command_lighting(&cursor);
                assert(scene_lighting_loaded &&
                       cursor == commands + (at + size) / 2);
                compare(lighting.current, reference.stage.value());
                compare(lighting.unit_current, reference.unit.value());
                lighting = lighting_saved;
                scene_lighting_loaded = 0;
                ++seen.lighting_commands;
            }
            if (code == SCENE_COMMAND_FOG && fog && raw.u16(2) == 0) {
                scene_command_fog(&cursor);
                assert(scene_fog_loaded &&
                       cursor == commands + (at + size) / 2);
                compare(fog_state.current, reference.fog.value());
                fog_state = fog_state_saved;
                scene_fog_loaded = 0;
                ++seen.fog_commands;
            }
            at += size;
        }
        scene_index = SCENE_NONE;
        assert(file_blocks[0].start == load.start);
        file_block_reset(&file_blocks[0]);
    }
    ++seen.scenes;
    ngb::release_pack(pack);
}

void check_camera(std::vector<std::byte> &bytes, Observations &seen)
{
    auto base = bytes.data();
    ngb::content::Record file(bytes, "camera fixture");
    ngb::bind_camera(base, int(bytes.size()));
    auto *program = ngb::camera_program(base);
    auto offset = file.u32(0);
    assert(bool(program) == bool(offset));
    if (program) {
        assert(program->label_count == file.i32(offset));
        for (int i = 0; i < program->label_count; ++i) {
            auto label = file.u32(file.u32(offset + 4) + i * 4);
            assert((void *)program->labels[i] == base + label);
            ++seen.labels;
        }
    }
    if (auto table = file.u32(4)) {
        for (unsigned i = 0; file.u32(table + 4 * i) != UINT32_MAX; ++i) {
            assert((void *)ngb::camera_path(base, i, 1) ==
                   base + file.u32(table + 4 * i));
            ++seen.paths;
        }
    }
    ++seen.cameras;
    ngb::release_camera(base);
}

void check_texture_operands()
{
    using ngb::frame::Combine;
    assert(!D3D__pDevice);
    auto device = std::make_unique<D3DDevice>();
    D3D__pDevice = device.get();
    begin_device_frame();
    ngb::SourceImages images;
    D3DResource unregistered{};
    device->textures[1] = &unregistered;
    auto &zero = D3D__TextureState[0];
    zero[D3DTSS_COLOROP] = zero[D3DTSS_ALPHAOP] = D3DTOP_SELECTARG1;
    zero[D3DTSS_COLORARG1] = zero[D3DTSS_ALPHAARG1] = D3DTA_DIFFUSE;
    auto &fade = D3D__TextureState[1];
    fade[D3DTSS_COLOROP] = D3DTOP_SELECTARG2;
    fade[D3DTSS_COLORARG1] = D3DTA_TEXTURE;
    fade[D3DTSS_COLORARG2] = D3DTA_CURRENT;
    fade[D3DTSS_ALPHAOP] = D3DTOP_MODULATE;
    fade[D3DTSS_ALPHAARG1] = D3DTA_TFACTOR;
    fade[D3DTSS_ALPHAARG2] = D3DTA_CURRENT;
    D3D__TextureState[2][D3DTSS_COLOROP] = D3DTOP_DISABLE;
    ngb::frame::State draw;
    images.material(draw);
    assert(draw.stage_count == 2 && !draw.layers[0] &&
           draw.stages[1].rgb == Combine::current &&
           draw.stages[1].alpha == Combine::modulate_factor);

    // Either channel can demand the resource, even if the other passes
    // through. A bound but invalid resource must fail in both cases.
    for (bool rgb : {true, false}) {
        fade[D3DTSS_COLOROP] = rgb ? D3DTOP_SELECTARG1 : D3DTOP_SELECTARG2;
        fade[D3DTSS_ALPHAARG1] = rgb ? D3DTA_TFACTOR : D3DTA_TEXTURE;
        bool rejected = false;
        try {
            ngb::frame::State bad;
            images.material(bad);
        } catch (const std::runtime_error &) {
            rejected = true;
        }
        assert(rejected);
    }

    // model_node_color_queue gives a mesh one color of its own. The color
    // stands in for the vertex color, and the stage still samples its image.
    fade[D3DTSS_ALPHAARG1] = D3DTA_TFACTOR;
    zero[D3DTSS_COLOROP] = D3DTOP_MODULATE;
    zero[D3DTSS_COLORARG1] = D3DTA_TEXTURE;
    zero[D3DTSS_COLORARG2] = D3DTA_TFACTOR;
    device->textures[0] = &unregistered;
    ngb::frame::State colored;
    bool sampled = false;
    try {
        images.material(colored);
    } catch (const std::runtime_error &) {
        sampled = true;
    }
    assert(sampled && colored.stages[0].rgb == Combine::texture_factor);
    zero[D3DTSS_COLOROP] = D3DTOP_SELECTARG1;
    zero[D3DTSS_COLORARG1] = D3DTA_DIFFUSE;
    device->textures[0] = nullptr;

    // tint_crossfade_set shows a stage part's second image over its first by
    // the factor's alpha. Opacity is the second image's alpha times the vertex
    // alpha. The second pass checks that opacity alone needs the image.
    fade[D3DTSS_ALPHAOP] = D3DTOP_MODULATE;
    fade[D3DTSS_ALPHAARG1] = D3DTA_TEXTURE;
    fade[D3DTSS_ALPHAARG2] = D3DTA_DIFFUSE;
    for (const auto op : {D3DTOP_BLENDFACTORALPHA, D3DTOP_SELECTARG2}) {
        fade[D3DTSS_COLOROP] = op;
        ngb::frame::State shown;
        sampled = false;
        try {
            images.material(shown);
        } catch (const std::runtime_error &) {
            sampled = true;
        }
        assert(sampled && shown.stages[1].alpha == Combine::texture_diffuse);
        assert(shown.stages[1].rgb == (op == D3DTOP_SELECTARG2
                                           ? Combine::current
                                           : Combine::blend_factor_alpha));
    }
    device->textures[1] = nullptr;
    fade[D3DTSS_COLOROP] = D3DTOP_SELECTARG2;
    fade[D3DTSS_COLORARG2] = D3DTA_DIFFUSE;
    ngb::frame::State bare;
    images.material(bare);
    assert(bare.stages[1].rgb == Combine::diffuse &&
           bare.stages[1].alpha == Combine::current);
    D3D__pDevice = nullptr;
    std::puts("Material fade ignored stale binding, RGB and alpha each "
              "required it, a mesh color multiplied its image, a second "
              "image faded in by the factor, unbound alpha passed through");
}

void check_blend_presets()
{
    using ngb::frame::Blend;
    using ngb::frame::BlendOperation;
    constexpr Blend expected[] = {Blend::opaque,  Blend::alpha,
                                  Blend::one_add, Blend::constant_add,
                                  Blend::add,     Blend::premultiplied,
                                  Blend::invert};
    static_assert(std::size(expected) == BLEND_MODES && BLEND_OPS == 2);
    assert(!D3D__pDevice);
    auto device = std::make_unique<D3DDevice>();
    D3D__pDevice = device.get();
    begin_device_frame();
    state_cache_read(&state_cache);
    render_state_set_cached_inline(D3DRS_BLENDCOLOR, 0x20305090);
    for (int op = 0; op < BLEND_OPS; ++op) {
        blend_op_set(op);
        for (int i = 0; i < BLEND_MODES; ++i) {
            blend_mode_set(i);
            ngb::frame::State draw;
            ngb::source_blend(draw);
            assert(draw.blend == expected[i]);
            if (i != BLEND_MODE_NONE) {
                assert(draw.blend_operation ==
                       (op == BLEND_OP_ADD ? BlendOperation::add
                                           : BlendOperation::reverse_subtract));
            }
            if (i == BLEND_MODE_ADD_CONSTANT) {
                assert((draw.blend_color ==
                        ngb::frame::Color{48 / 255.F, 80 / 255.F, 144 / 255.F,
                                          32 / 255.F}));
            }
        }
    }
    // The shadow receivers choose a pair of their own.
    render_state_set_cached_inline(D3DRS_SRCBLEND, D3DBLEND_INVSRCCOLOR);
    render_state_set_cached_inline(D3DRS_DESTBLEND, D3DBLEND_SRCCOLOR);
    ngb::frame::State shade;
    ngb::source_blend(shade);
    assert(shade.blend == Blend::shade);
    render_state_set_cached_inline(D3DRS_DESTBLEND, D3DBLEND_ZERO);
    bool rejected = false;
    try {
        ngb::frame::State draw;
        ngb::source_blend(draw);
    } catch (const std::runtime_error &) {
        rejected = true;
    }
    assert(rejected);
    D3D__pDevice = nullptr;
    std::puts("All source blend presets and both operations mapped, "
              "unrecognized pair rejected");
}

void check_stencil_states()
{
    using ngb::frame::Stencil;
    assert(!D3D__pDevice);
    auto device = std::make_unique<D3DDevice>();
    D3D__pDevice = device.get();
    begin_device_frame();
    state_cache_read(&state_cache);
    // material_draw sets these two for the part it draws.
    auto material = [](int reference) {
        render_state_set_cached_inline(D3DRS_STENCILENABLE, 1);
        render_state_set_cached_inline(D3DRS_STENCILREF, reference);
        ngb::frame::State draw;
        ngb::source_stencil(draw);
        assert(draw.stencil_ref == reference);
        return draw.stencil;
    };
    // The order shadow_step and shadow_volume_passes_queue give one frame,
    // which starts from the states the last one kept. The volume has no parts
    // here. Its draw still leaves its states behind.
    stencil_states_keep();
    stencil_states_replace();
    assert(material(2) == Stencil::replace);
    stencil_masks_reset();
    assert(material(0xfe) == Stencil::replace_all);
    stencil_masks_low_set();
    Mesh volume{};
    const Matrix world{};
    mesh_stencil_draw(&volume, &world, 0);
    assert(material(2) == Stencil::equal_zero);
    stencil_masks_reset();
    assert(material(0xfe) == Stencil::equal_zero_all);
    assert(material(0) == Stencil::equal);
    // The picture has no state for a match that zeroes some of the bits.
    render_state_set_cached_inline(D3DRS_STENCILWRITEMASK, 0x7f);
    bool rejected = false;
    try {
        material(0xfe);
    } catch (const std::runtime_error &) {
        rejected = true;
    }
    assert(rejected);
    stencil_states_keep();
    assert(material(0xfe) == Stencil::keep);
    // The pair of pieces that piece_stencil_mark and piece_stencil_masked
    // queue. Each names all of its states, and the mark leaves no color.
    auto piece = [&](unsigned color, unsigned func, unsigned pass) {
        render_state_set_cached_inline(D3DRS_COLORWRITEENABLE, color);
        render_state_set_cached_inline(D3DRS_STENCILMASK, 0x80);
        render_state_set_cached_inline(D3DRS_STENCILWRITEMASK, 0x80);
        render_state_set_cached_inline(D3DRS_STENCILFUNC, func);
        render_state_set_cached_inline(D3DRS_STENCILPASS, pass);
        return material(0x80);
    };
    assert(piece(0, D3DCMP_ALWAYS, D3DSTENCILOP_REPLACE) == Stencil::mark);
    assert(piece(D3DCOLORWRITEENABLE_ALL, D3DCMP_NOTEQUAL, D3DSTENCILOP_KEEP) ==
           Stencil::unmarked);
    D3D__pDevice = nullptr;
    std::puts("Stencil states of a frame with a shadow volume mapped in "
              "order, a partial write mask rejected");
}

void check_packs(const ngb::content::Disc &disc)
{
    // fog_reset and the scene fog command both publish to the SDK.
    assert(!D3D__pDevice);
    auto device = std::make_unique<D3DDevice>();
    D3D__pDevice = device.get();
    begin_device_frame();
    auto *first = device->put;
    Observations seen;
    const auto scripts = DiscTables(disc).scene_script_files;
    const auto &files = disc.directory().files;
    for (size_t i = 0; i < files.size(); ++i) {
        if (!files[i].size) {
            continue;
        }
        try {
            if (files[i].kind == FILE_CAMERA_SCRIPT) {
                auto bytes = disc_file(disc, i);
                check_camera(bytes, seen);
            }
            if (files[i].kind == FILE_MAP) {
                auto bytes = disc_file(disc, i);
                check_map(bytes, seen);
            }
            auto script = std::find(scripts.begin(), scripts.end(), i);
            if (script != scripts.end()) {
                assert(files[i].kind == FILE_SCENE);
                auto bytes = disc_file(disc, i);
                check_scene(bytes, unsigned(script - scripts.begin()), seen);
            }
        } catch (const std::exception &e) {
            throw std::runtime_error("file " + std::to_string(i) + " " +
                                     e.what());
        }
    }
    std::printf(
        "Bound %u maps, %u using default fog, %u mark boxes, %u scripts, %u "
        "staged tables. "
        "Isolated source commands lighting=%u fog=%u\n",
        seen.maps, seen.defaults, seen.marks, seen.scenes, seen.staged,
        seen.lighting_commands, seen.fog_commands);
    std::printf("%u links of light groups past their table light nothing\n",
                links_past_table);
    assert(links_past_table == 52);
    std::printf("Bound %u camera files, %u labels, %u paths\n", seen.cameras,
                seen.labels, seen.paths);
    assert(device->put > first && device->put < device->limit);
    D3D__pDevice = nullptr;
    assert(seen.cameras && seen.labels);
    assert(seen.maps && seen.marks && seen.scenes && seen.staged &&
           seen.lighting_commands && seen.fog_commands);
}

// The game finds each file of the directory in the archive and at the member
// that the disc's own reader finds, and no archive for a file that is absent.
void check_places(const ngb::content::Disc &disc)
{
    const auto &directory = disc.directory();
    assert(archive_count() == int(disc.archives().size()));
    for (size_t i = 0; i < directory.files.size(); ++i) {
        const auto place = disc_place(directory, uint16_t(i));
        int archive, member;
        archive_file_find(int(i), &archive, &member);
        assert(archive == (place ? int(place->partition) : -1) &&
               member == int(place ? place->member : i));
    }
}

// The short routes. Each skips the startup movie and starts on a console set to
// Japanese, while the connected route and the others are English.
struct ShortRoute {
    const char *name;
    RouteEnd end;
    bool starts; // from a profile that an earlier run kept
    bool keeps; // its own profile for later runs
    bool trail_seen;
};
constexpr ShortRoute short_routes[] = {
    {"--watch-entry", RouteEnd::Entry, false, true, false},
    {"--watch-trail", RouteEnd::Trail, true, true, false},
    {"--skip-entry", RouteEnd::Entry, true, false, false},
    {"--skip-unseen", RouteEnd::Entry, false, false, false},
    {"--menus", RouteEnd::Menus, true, false, false},
    {"--controls", RouteEnd::Controls, true, false, true},
    {"--flash-step-start", RouteEnd::FlashStart, true, false, true},
    {"--one-press", RouteEnd::OnePress, true, false, true},
    {"--combo", RouteEnd::Combo, true, false, true},
    {"--play-window-check", RouteEnd::Combo, true, false, true},
    {"--support", RouteEnd::Support, true, false, true},
    {"--fortress", RouteEnd::Fortress, true, false, true},
    {"--synthetic-difficulty-0", RouteEnd::Entry, false, false, false},
    {"--flash-step-fight", RouteEnd::FlashStep, true, false, true},
    {"--flash-step-unused", RouteEnd::FlashUnused, true, false, true},
    {"--flash-step-air", RouteEnd::FlashAir, true, false, true},
    {"--flash-step-charge", RouteEnd::FlashCharge, true, false, true},
    {"--flash-step-jump", RouteEnd::FlashJump, true, false, true},
    {"--flash-step-camera", RouteEnd::FlashCamera, true, false, true},
    {"--flash-step-ink", RouteEnd::FlashInk, true, false, true},
    {"--flash-step-video", RouteEnd::FlashVideo, true, false, true},
};

// Take a short route's profiles and its optional folder for pictures. Return
// false for another mode or for arguments that do not fit.
bool take_short_route(int argc, char **argv)
{
    const auto route = std::find_if(
        std::begin(short_routes), std::end(short_routes), [&](auto &route) {
            return argc >= 3 && !std::strcmp(argv[2], route.name);
        });
    const int folder = route == std::end(short_routes)
                           ? argc
                           : 3 + route->starts + route->keeps;
    if (route == std::end(short_routes) || argc < folder || argc > folder + 1) {
        return false;
    }
    start_profile = route->starts ? argv[3] : nullptr;
    kept_profile = route->keeps ? argv[folder - 1] : nullptr;
    picture_path = argc > folder ? argv[folder] : nullptr;
    route_end = route->end;
    ngb::skips_unseen = !std::strcmp(route->name, "--skip-unseen");
    entry_seen = route->starts || ngb::skips_unseen;
    trail_seen = route->trail_seen;
    skip_startup_movie = true;
    console_language = XC_LANGUAGE_JAPANESE;
    if (!std::strcmp(route->name, "--synthetic-difficulty-0")) {
        declare_synthetic(Synthetic::Difficulty);
        synthetic_difficulty = 0;
    }
    return true;
}

// Read a whole number up to a limit, or nothing if the text is another.
std::optional<unsigned> whole_number(const char *text, unsigned most)
{
    const char *end = text + std::strlen(text);
    unsigned number = 0;
    const auto parsed = std::from_chars(text, end, number);
    if (parsed.ec != std::errc{} || parsed.ptr != end || number > most) {
        return {};
    }
    return number;
}

struct StartRun {
    const char *name;
    SyntheticStarts starts;
};
constexpr StartRun start_runs[] = {
    {"--synthetic-pieces", {choose_piece_start, check_forced_pieces}},
    {"--synthetic-records", {choose_record_start, check_forced_records}},
    {"--synthetic-events", {choose_event_start, check_event_stop}},
    {"--synthetic-search", {choose_search_start, check_flash_search}},
};

// Take a run that ends where the game has built a stage, before play goes on.
// It starts from the profile of an entry that was watched. It is at a given
// difficulty, or at a start or more that the test chooses.
bool take_stage_run(int argc, char **argv)
{
    if (argc != 4 && argc != 5) {
        return false;
    }
    const auto number =
        argc == 5 ? whole_number(argv[3], MAP_IDS) : std::optional<unsigned>{};
    if (!std::strcmp(argv[2], "--stage")) {
        if (!number || *number >= DIFFICULTIES) {
            return false;
        }
        if (*number != new_game_difficulty) {
            declare_synthetic(Synthetic::Difficulty);
            synthetic_difficulty = static_cast<unsigned char>(*number);
        }
    } else {
        const auto run = std::find_if(
            std::begin(start_runs), std::end(start_runs),
            [&](const auto &run) { return !std::strcmp(argv[2], run.name); });
        // Each of the maps with a bad event stops a run of its own, and each
        // that Flash Step searches takes a while.
        flash_search = !std::strcmp(argv[2], "--synthetic-search");
        const bool numbered =
            flash_search || !std::strcmp(argv[2], "--synthetic-events");
        if (run == std::end(start_runs) || numbered != number.has_value()) {
            return false;
        }
        event_stop_index = flash_search_index = number.value_or(0);
        declare_synthetic(Synthetic::Start);
        synthetic_starts = &run->starts;
    }
    start_profile = argv[argc - 1];
    route_end = RouteEnd::Stage;
    entry_seen = skip_startup_movie = true;
    console_language = XC_LANGUAGE_JAPANESE;
    return true;
}

// Read a whole number up to a limit from the environment, if it is there.
std::optional<unsigned> test_number(const char *name, unsigned most)
{
    const char *text = std::getenv(name);
    if (!text) {
        return {};
    }
    const auto number = whole_number(text, most);
    if (!number) {
        std::fprintf(stderr, "%s=%s is not a number from 0 to %u\n", name, text,
                     most);
        std::exit(2);
    }
    return number;
}

// Reads normally complete when the disc does. NGB_TEST_READ_POLLS=n makes each
// one busy for n polls so that a run can be repeated. NGB_TEST_READ_SEED=m
// draws the length of each from 0 to n instead, in an order m decides.
std::optional<ngb::ReadPace> test_read_pace()
{
    const auto polls = test_number("NGB_TEST_READ_POLLS", 1000);
    const auto seed = test_number("NGB_TEST_READ_SEED", UINT_MAX);
    if (!polls) {
        if (seed) {
            std::fprintf(stderr,
                         "NGB_TEST_READ_SEED needs NGB_TEST_READ_POLLS for the "
                         "longest read\n");
            std::exit(2);
        }
        return {};
    }
    std::fprintf(stderr, "Test reads NGB_TEST_READ_POLLS=%u", *polls);
    if (seed) {
        std::fprintf(stderr, " NGB_TEST_READ_SEED=%u", *seed);
    }
    std::fputc('\n', stderr);
    return ngb::ReadPace{*polls, seed};
}

// What the words after a window's mode ask for.
struct WindowOptions {
    bool from_fight;
    PlayOptions play;
};
// Take those words off the end. Another word stays, and then no mode fits.
WindowOptions take_window_options(int &argc, char **argv)
{
    WindowOptions options{};
    if (argc < 4 || (std::strcmp(argv[2], "--window") &&
                     std::strcmp(argv[2], "--unshown-window"))) {
        return options;
    }
    for (; argc > 3; --argc) {
        const std::string_view word(argv[argc - 1]);
        if (word == "--from-fight") {
            options.from_fight = true;
        } else if (!ngb::app::read_option(options.play, word)) {
            break;
        }
    }
    return options;
}
} // namespace

const ngb::content::Disc *mounted_disc;

// The session that the app plays, with the Mac's calendar and the player's own
// saves. Nothing of a test takes part.
static int play(const char *root, const PlayOptions &options)
{
    if (!picture_device()) {
        return 77;
    }
    const ngb::content::Disc disc(root);
    const auto saves = ngb::mac::player_profile();
    std::fprintf(stderr, "Saves are kept in %s\n", saves.c_str());
    return ngb::mac::run_window(
        NGB_SHADER_DIRECTORY, true, options.quality,
        [&](ngb::mac::Window &window) {
            try {
                const auto unsaved =
                    play_session(disc, saves.c_str(), window, options);
                if (!unsaved.empty()) {
                    std::fprintf(stderr, "Settings were not saved. %s\n",
                                 unsaved.c_str());
                    return 1;
                }
            } catch (const LaunchError &error) {
                std::fprintf(stderr, "%s\n", error.what());
                return 1;
            }
            if (game_left()) {
                std::fputs("The game requested a different program.\n", stderr);
            }
            return 0;
        });
}

int main(int argc, char **argv)
{
    ngb::report_stops();
    const auto options = take_window_options(argc, argv);
    const bool from_fight = options.from_fight;
    if (argc == 3 && !std::strcmp(argv[2], "--window") && !from_fight) {
        try {
            return play(argv[1], options.play);
        } catch (const ngb::mac::PresentationError &error) {
            std::fprintf(stderr, "%s\n", error.what());
            return 1;
        }
    }
    start_test_clock();
    watch_session();
    auto pace = test_read_pace();
    if (from_fight && !pace) {
        // The same fight each time.
        pace = ngb::ReadPace{2, {}};
    }
    const auto pictures_asked = test_number("NGB_TEST_PICTURES", 3);
    pictures_per_turn = (std::max)(pictures_asked.value_or(0), 1U);
    draw_pictures = std::getenv("NGB_TEST_DRAWN");
    if (draw_pictures && !picture_device()) {
        return 77;
    }
    if (std::getenv("NGB_TEST_PLAYED_COPY")) {
        play_copy();
    }
    if (argc == 2 && !std::strcmp(argv[1], "--texture-operands")) {
        check_texture_operands();
        return 0;
    }
    if (argc == 3 && !std::strcmp(argv[2], "--archive-pieces")) {
        return check_archive_pieces(argv[1]);
    }
    if (argc == 2 && !std::strcmp(argv[1], "--blend-presets")) {
        check_blend_presets();
        return 0;
    }
    if (argc == 2 && !std::strcmp(argv[1], "--stencil-states")) {
        check_stencil_states();
        return 0;
    }
    if (argc == 2 && !std::strcmp(argv[1], "--image-reuse")) {
        check_image_reuse();
        check_image_surface();
        return 0;
    }
    if (argc == 2 && !std::strcmp(argv[1], "--screen-pixels")) {
        if (!picture_device()) {
            return 77;
        }
        check_disc_pixels();
        return 0;
    }
    if (argc == 2 && !std::strcmp(argv[1], "--strip-vertices")) {
        check_disc_vertices();
        return 0;
    }
    if (argc == 2 && !std::strcmp(argv[1], "--effect-rows")) {
        check_disc_effect_rows();
        return 0;
    }
    if (argc == 2 && !std::strcmp(argv[1], "--device-math")) {
        check_device_math();
        return 0;
    }
    auto boot = BootRun::Title;
    const bool window_smoke =
        argc == 3 && !std::strcmp(argv[2], "--window-smoke");
    if (window_smoke || (argc == 3 && !std::strcmp(argv[2], "--smoke"))) {
        boot = BootRun::Stream;
    }
    const bool unshown = argc == 3 && !std::strcmp(argv[2], "--unshown-window");
    if (unshown) {
        boot = BootRun::Unshown;
    }
    if (from_fight) {
        boot = BootRun::Connected;
        route_end = RouteEnd::Session;
        skip_startup_movie = true;
        std::fputs("Playing to the first fight. The window stays empty until "
                   "then, and nothing of this session is kept.\n",
                   stderr);
    }
    if (argc == 3 && !std::strcmp(argv[2], "--options")) {
        boot = BootRun::Options;
    }
    if (argc == 3 && !std::strcmp(argv[2], "--damaged-settings")) {
        boot = BootRun::DamagedSettings;
    }
    if (argc == 3 && !std::strcmp(argv[2], "--damaged-order")) {
        boot = BootRun::DamagedOrder;
    }
    if (argc == 3 && !std::strcmp(argv[2], "--failed-read")) {
        boot = BootRun::FailedRead;
    }
    if (argc == 3 && !std::strcmp(argv[2], "--dead-drive")) {
        boot = BootRun::DeadDrive;
    }
    if (argc == 3 && !std::strcmp(argv[2], "--slow-drive")) {
        boot = BootRun::SlowDrive;
    }
    // The attract loop alone, or with a picture built on every turn.
    if ((argc == 3 || argc == 4) && !std::strcmp(argv[2], "--attract")) {
        boot = BootRun::Attract;
    }
    if (argc == 3 && !std::strcmp(argv[2], "--attract-start")) {
        boot = BootRun::Attract;
        attract_start_in_wait = true;
    }
    // One map at a stage the test chooses. This is not play.
    if ((argc == 8 || argc == 9) &&
        !std::strcmp(argv[2], "--synthetic-start")) {
        if (!choose_synthetic_start(argv + 3)) {
            return 2;
        }
        declare_synthetic(Synthetic::Start);
        boot = BootRun::SyntheticStart;
    }
    bool show_route = argc == 3 && !std::strcmp(argv[2], "--connected-window");
    bool show_title = window_smoke || show_route || (from_fight && !unshown) ||
                      (argc == 3 && !std::strcmp(argv[2], "--window-check"));
    const bool short_route =
        take_short_route(argc, argv) || take_stage_run(argc, argv);
    const bool show_play =
        short_route && !std::strcmp(argv[2], "--play-window-check");
    if (short_route) {
        if (picture_path && !picture_device()) {
            return 77;
        }
        boot = BootRun::Connected;
    }
    if (show_route ||
        ((argc == 3 || argc == 4) && !std::strcmp(argv[2], "--connected"))) {
        boot = BootRun::Connected;
        route_end = RouteEnd::Fortress;
    }
    if ((argc == 3 || argc == 4) && !std::strcmp(argv[2], "--save-point")) {
        boot = BootRun::Connected;
        route_end = RouteEnd::SavePoint;
    }
    // These share a profile, each in a process of its own.
    if (argc == 4 || argc == 5) {
        const std::string_view mode(argv[2]);
        if (mode == "--save") {
            boot = BootRun::Connected;
            route_end = RouteEnd::Save;
            profile_path = argv[3];
        } else if (mode == "--continue") {
            boot = BootRun::Continue;
            profile_path = argv[3];
        } else if (mode == "--stale-continue") {
            boot = BootRun::StaleContinue;
            profile_path = argv[3];
        } else if (mode == "--refused-save") {
            boot = BootRun::RefusedSave;
            profile_path = argv[3];
        } else if (mode == "--save-over") {
            boot = BootRun::SaveOver;
            profile_path = argv[3];
        }
    }
    if (argc == 3 && !std::strcmp(argv[2], "--restart")) {
        boot = BootRun::Connected;
        route_end = RouteEnd::Restart;
    }
    if (argc == 3 && !std::strcmp(argv[2], "--retry")) {
        boot = BootRun::Connected;
        route_end = RouteEnd::Retry;
    }
    if (argc == 3 && !std::strcmp(argv[2], "--quit")) {
        boot = BootRun::Connected;
        route_end = RouteEnd::Quit;
    }
    if (const auto begin = choose_link_run(argc, argv)) {
        boot = *begin == LinkBegin::Menu ? BootRun::Link : BootRun::Connected;
        route_end = RouteEnd::LinkStart;
    }
    bool title = show_title || boot != BootRun::Title ||
                 ((argc == 3 || argc == 4) && !std::strcmp(argv[2], "--title"));
    const int pictures = profile_path ? 4 : 3;
    if (title && !short_route && argc == pictures + 1) {
        if (picture_device()) {
            picture_path = argv[pictures];
        } else {
            std::puts(
                "Metal unavailable. Running startup without GPU readback.");
        }
    }
    bool profile = argc == 3 && !std::strcmp(argv[2], "--profile");
    bool banks = argc == 3 && !std::strcmp(argv[2], "--banks");
    bool all_streams = argc == 3 && !std::strcmp(argv[2], "--streams");
    bool models = argc == 3 && !std::strcmp(argv[2], "--models");
    bool groups = argc == 3 && !std::strcmp(argv[2], "--groups");
    bool motion = argc == 3 && !std::strcmp(argv[2], "--motion");
    bool pieces = argc == 3 && !std::strcmp(argv[2], "--pieces");
    bool records = argc == 3 && !std::strcmp(argv[2], "--records");
    const bool stop = argc == 4 && !std::strcmp(argv[2], "--stop");
    const bool starts = argc == 4 &&
                        !std::strcmp(argv[2], "--synthetic-starts") &&
                        std::strlen(argv[3]) == 1 && argv[3][0] >= '0' &&
                        argv[3][0] < '0' + DIFFICULTIES;
    if (argc != 2 && !title && !profile && !banks && !all_streams && !models &&
        !motion && !records && !groups && !pieces && !stop && !starts) {
        std::fputs(
            "source_disc has no such run. native/README.md lists them.\n",
            stderr);
        return 2;
    }
    protect_unused_devices();
    const bool flash_step =
        test_number("NGB_TEST_FLASH_STEP", 1)
            .value_or(options.play.flash_step ||
                      route_end == RouteEnd::FlashStart ||
                      route_end == RouteEnd::FlashStep ||
                      route_end == RouteEnd::FlashAir ||
                      route_end == RouteEnd::FlashCharge ||
                      route_end == RouteEnd::FlashJump ||
                      route_end == RouteEnd::FlashCamera ||
                      route_end == RouteEnd::FlashInk ||
                      route_end == RouteEnd::FlashVideo || flash_search);
    auto play = [&](ngb::mac::Window *display) {
        if (flash_step) {
            ngb::flash::turn_on();
        }
        presentation_window = from_fight ? nullptr : display;
        fight_session = {display, !unshown};
        show_picture = take_picture;
        stream_pictures = pictures_asked.value_or(0) || show_route ||
                          boot == BootRun::Stream || boot == BootRun::Unshown ||
                          (boot == BootRun::Attract && argc == 4);
        // Catch nothing here. Unwinding would take down devices and storage
        // that the game still uses, which can stop the run a second time.
        ngb::content::Disc disc(argv[1]);
        std::strcpy(game_root, "d:\\");
        ngb::ArchiveDevice mounted(disc, pace);
        mounted_disc = &disc;
        const auto sound = watch_run();
        if (!title && !stop && !profile && !models && !all_streams) {
            // These only read content. All they take from the game's start is
            // its reader of the directory, which names the kind of each file.
            directory_load(ngb::directory_buffer(), ngb::directory_capacity);
        }
        if (starts) {
            list_synthetic_starts(disc, argv[3][0] - '0');
        } else if (stop) {
            force_disc_stop(disc, argv[3]);
        } else if (title) {
            check_disc_title(boot);
        } else if (profile) {
            check_disc_profile();
        } else if (banks) {
            check_disc_banks(disc);
        } else if (all_streams) {
            check_booted_streams();
        } else if (models) {
            check_booted_models();
        } else if (motion) {
            check_disc_motion(disc);
        } else if (groups) {
            check_disc_groups(disc);
        } else if (pieces) {
            check_piece_records(disc);
        } else if (records) {
            check_disc_records(disc);
        } else {
            check_tables(disc);
            check_packs(disc);
            check_disc_events(disc);
            check_borrowed_maps(disc);
            check_places(disc);
        }
        if (sound) {
            check_run(*sound);
        }
        return 0;
    };
    if (show_title || show_play) {
        if (!picture_device()) {
            return 77;
        }
        return ngb::mac::run_window(
            NGB_SHADER_DIRECTORY, from_fight, ngb::RenderQuality{},
            [&](auto &display) { return play(&display); });
    }
    if (unshown) {
        if (!picture_device()) {
            return 77;
        }
        return ngb::mac::run_unshown(NGB_SHADER_DIRECTORY, [&](auto &display) {
            return play(&display);
        });
    }
    int result = 1;
    std::thread simulation([&] { result = play(nullptr); });
    simulation.join();
    report_commands();
    return result;
}
