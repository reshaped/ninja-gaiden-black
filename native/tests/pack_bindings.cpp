#include "pack_bindings.h"
#include "content/afs.h"
#include "content/xpr.h"
#include "content_placements.h"
#include "game/data_file.h"
#include "unit_bindings.h"
#include "character/file.h"
#include "motion_bindings.h"
#include "camera/script.h"
#include "camera/request.h"
#include "file/pack.h"
#include "lighting/fog.h"
#include "map/file.h"
#include "map/placement.h"
#include "map/frame.h"
#include "event/actions.h"
#include "event/event.h"
#include "event/template.h"
#include "file/block.h"
#include "math/matrix_stack.h"
#include "save/saved_game.h"
#include <bit>
#include "scene/command_codes.h"
#include "scene/scene.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <initializer_list>
#include <stdexcept>
#include <string>
#include <utility>

extern unsigned char *transition_program_bound(unsigned char ***,
                                               unsigned char *);

namespace
{
struct MapData {
    unsigned int sections[MAP_SECTIONS];
    int points[8];
    int poses[7];
    unsigned items[24];
    FogFileOffsets offsets;
    Fog value;
};
struct Map {
    Pack pack;
    int start;
    MapData data;
};
struct Scene {
    Pack pack;
    int parts[3];
    unsigned short ids[4];
    unsigned short command[2];
    FogFileOffsets offsets;
    Fog value;
};

template <class F> std::string rejected(F run)
{
    try {
        run();
    } catch (const std::runtime_error &error) {
        return error.what();
    }
    assert(false && "invalid binding accepted");
    return {};
}
} // namespace

// Synthetic stage piece records. The file has six words for an Item and three
// for a Strip, whose two values other addresses can reach.
namespace
{
struct Item {
    unsigned tag, count;
    int *list;
    Item *next;
    void *live;
    unsigned tail;
};
struct Strip {
    int *values;
    unsigned end;
};
constexpr ngb::PackedRecord<Item, 3> item_record = {
    24,
    {{8, offsetof(Item, list), 4, 4},
     {12, offsetof(Item, next), 24},
     {16, offsetof(Item, live)}}};
constexpr ngb::PackedRecord<Strip, 1> strip_record = {
    12, {{0, offsetof(Strip, values), 8, 0, true}}};
static_assert(item_record.fits() && strip_record.fits());
static_assert(
    !ngb::PackedRecord<Item, 3>{24, {{8, 8, 4}, {12, 16, 4}, {16, 20}}}.fits());
static_assert(!ngb::PackedRecord<Item, 2>{24, {{8, 8, 4}, {12, 16, 4}}}.fits());
static_assert(
    !ngb::PackedRecord<Item, 3>{20, {{8, 8, 4}, {12, 16, 4}, {16, 24}}}.fits());
} // namespace

static void check_widened_records(Map &map)
{
    constexpr unsigned base = offsetof(MapData, items);
    auto &words = map.data.items;
    auto at = [&](unsigned word) { return &words[word]; };
    auto item = [&](unsigned word, unsigned count = 1) {
        return ngb::bind_record<item_record>(&map.pack, at(word), count);
    };
    // Two items name each other, and the second one's list is the first's end.
    unsigned ring[] = {7, 2, base + 48, base + 24, 0, 9,
                       8, 1, base + 20, base,      0, 10};
    std::copy(std::begin(ring), std::end(ring), words);
    auto *first = item(0);
    assert(first == item(0) && first != item(6));
    assert(ngb::bind_record<item_record>(&map.pack, first) == first);
    rejected([&] { ngb::bind_record<item_record>(&map.pack, first, 2); });
    rejected([&] { ngb::bind_record<strip_record>(&map.pack, first); });
    assert(first->tag == 7 && first->count == 2 && first->tail == 9);
    assert(reinterpret_cast<uintptr_t>(first->list) == base + 48 &&
           reinterpret_cast<uintptr_t>(first->next) == base + 24 &&
           !first->live);
    // The game relocates the copy. The file keeps its offsets.
    first->next = item(6);
    assert(reinterpret_cast<uintptr_t>(first->next->next) == base);
    assert(first->next->tag == 8 && first->next->count == 1 &&
           first->next->tail == 10);
    assert(std::equal(std::begin(ring), std::end(ring), words));

    // An array bound as a whole stays the same array even if the active
    // map changes while a handler holds its native address.
    Map other{};
    other.pack.count = 1;
    other.pack.offsets = other.pack.second_table = offsetof(Map, start);
    other.start = offsetof(Map, data);
    std::copy(std::begin(ring), std::end(ring), other.data.items);
    ngb::bind_map(&other.pack, sizeof other);
    auto array = [&](Pack *owner, const void *data, unsigned count) {
        return ngb::bind_record<item_record>(owner, data, count);
    };
    auto pair = array(&other.pack, other.data.items, 2);
    assert(pair[1].tag == 8 && pair[1].count == 1 && pair[1].tail == 10);
    pair[1].tail = 42;
    assert(array(&other.pack, other.data.items, 2) == pair);
    assert(array(&map.pack, pair, 2) == pair && pair[1].tail == 42);
    for (unsigned count : {0, 1, 3}) {
        rejected([&] { array(&other.pack, other.data.items, count); });
        rejected([&] { array(&map.pack, pair, count); });
    }
    ngb::release_pack(&other.pack);

    auto *strip = ngb::bind_record<strip_record>(&map.pack, at(12));
    assert(strip->values == reinterpret_cast<int *>(at(12)));
    words[13] = 5;
    assert(strip->values[1] == 5 && !strip->end);

    rejected([&] { item(0, 2); });
    rejected([&] { item(1); });
    rejected([&] { item(11); });
    rejected([&] { ngb::bind_record<strip_record>(&map.pack, at(0)); });
    rejected([&] { item(16, 0); });
    rejected([&] {
        ngb::bind_record<item_record>(&map.pack,
                                      reinterpret_cast<char *>(at(16)) + 1);
    });
    constexpr unsigned end = sizeof(Map) - offsetof(Map, data);
    rejected([&] {
        ngb::bind_record<item_record>(
            &map.pack, reinterpret_cast<char *>(&map.data) + end - 20);
    });
    rejected([&] { ngb::bind_record<item_record>(&map.pack, nullptr); });
    rejected([&] { ngb::bind_record<item_record>(&map.pack, &map.data); });
    // The file cannot hold a pointer that the game fills in, a misaligned
    // one or a list that leaves the map.
    auto bad = [&](unsigned word, unsigned value) {
        auto old = std::exchange(words[16 + word], value);
        rejected([&] { item(16); });
        words[16 + word] = old;
    };
    words[17] = 1;
    bad(4, base);
    bad(3, base + 2);
    bad(3, end - 20);
    bad(2, end);
    words[18] = base;
    bad(1, 0x40000001);
    assert(item(16)->count == 1);
    // A strip has no other reason to fail. These start inside the strip
    // before them and run into the item after them.
    rejected([&] { ngb::bind_record<strip_record>(&map.pack, at(13)); });
    rejected([&] { ngb::bind_record<strip_record>(&map.pack, at(15)); });
}

static void check_archive_extents()
{
    unsigned words[] = {0x00534641, 1, 2048, 1};
    auto decode = [&](unsigned bytes) {
        return ngb::content::decode_afs(std::as_bytes(std::span(words)), bytes);
    };
    for (auto bytes : {2049, 4095}) {
        auto message = rejected([&] { decode(bytes); });
        assert(message.find("member 0") != std::string::npos);
    }
    auto member = decode(4096).at(0);
    assert(member.size == 1 && member.sector_bytes == 2048);
    words[3] = 2048;
    assert(decode(4096).at(0).sector_bytes == 2048);
    words[3] = 0;
    assert(!decode(2048).at(0).sector_bytes);
}

static void check_placement_words()
{
    // Only the independent decoder sees chapter rows. No map on the disc
    // contains one. A fixed stride would take the final size for a command.
    unsigned words[MAP_SECTIONS + (MAP_MEMORY_PLACEMENTS + 1) * 9 + 1]{};
    words[MAP_SECTION_PLACEMENTS] = MAP_SECTIONS * 4;
    auto *row = words + MAP_SECTIONS;
    auto offsets = [&] {
        return placement_command_offsets(
            {std::as_bytes(std::span(words)), "placement fixture"});
    };
    for (unsigned test :
         {PLACEMENT_IN_CHAPTER, PLACEMENT_FROM_CHAPTER, PLACEMENT_TO_CHAPTER}) {
        row[0] = 0;
        row[8] = 80;
        row[9] = test;
        row[11] = 3;
        row[17] = std::bit_cast<unsigned>(1.0F);
        row[18] = 128;
        row[19] = UINT32_MAX;
        auto found = offsets();
        assert(found.size() == 2 && words[found[0] / 4] == 80 &&
               words[found[1] / 4] == 128);
        const auto original = std::to_array(words);
        int commands[MAP_MEMORY_PLACEMENTS]{};
        auto read = [&] {
            return read_placement_commands(
                {std::as_bytes(std::span(original)), "original"},
                {std::as_bytes(std::span(words)), "live"}, commands);
        };
        row[18] = 192;
        auto count = read();
        assert(count.total == 2 && count.changed == 1);
        assert(commands[0] == 80 && commands[1] == 192);
        row[17] = std::bit_cast<unsigned>(2.0F);
        rejected(read);
        row[17] = std::bit_cast<unsigned>(1.0F);
        row[19] = 0;
        rejected(read);

        row[0] = test;
        row[9] = 192;
        row[10] = UINT32_MAX;
        found = offsets();
        assert(found.size() == 1 && words[found[0] / 4] == 192);
        row[10] = 0;
    }

    // The last supported row must round-trip through the game's own map
    // memory. Compare every other word too, including the terminator.
    struct {
        DataFile file;
        DataHeader header;
        unsigned short maps[2];
    } data{};
    data.file.header = offsetof(decltype(data), header);
    data.header.maps = offsetof(decltype(data), maps);
    data.maps[1] = MAP_NONE;
    constexpr size_t last = MAP_MEMORY_PLACEMENTS * 9;
    for (size_t i = 0; i < last; ++i) {
        row[i] = unsigned(i + 1);
    }
    row[last] = UINT32_MAX;
    auto found = offsets();
    assert(found.size() == MAP_MEMORY_PLACEMENTS);
    const std::vector<unsigned> before(std::begin(words), std::end(words));
    auto *old_data = std::exchange(loaded_files[LOADED_DATA_FILE].data, &data);
    auto *old_row = std::exchange(map_sections[MAP_SECTION_PLACEMENTS], row);
    auto &memory = saved_game.map_memories[0];
    const auto old_memory = memory;
    map_memory_save(0);
    for (size_t i = 0; i < found.size(); ++i) {
        auto &command = words[found[i] / 4];
        assert(unsigned(memory.placement_commands[i]) == command);
        command = 0;
    }
    map_memory_restore_placements(0, reinterpret_cast<MapPlacement *>(row));
    assert(std::equal(before.begin(), before.end(), words));
    memory = old_memory;
    map_sections[MAP_SECTION_PLACEMENTS] = old_row;
    loaded_files[LOADED_DATA_FILE].data = old_data;

    row[last] = 0;
    row[last + 9] = UINT32_MAX;
    rejected(offsets);
}

static void check_recorded_strips()
{
    // Two strips. The first uses paired and single indices. The second
    // uses a vertex range. The return address is never a command.
    unsigned words[] = {0x417fc, 6, 0x40041800, 0x00010000, 0x41808, 2,
                        0x417fc, 0, 0x417fc,    6,          0x41810, 0x03000001,
                        0x417fc, 0, 0xffffffff};
    ngb::content::Record push(std::as_bytes(std::span(words)),
                              "synthetic push");
    auto decode = [&](size_t vertices, size_t budget) {
        return ngb::content::recorded_strips(push, vertices, budget);
    };
    auto strips = decode(5, 7);
    assert((strips == ngb::content::RecordedStrips{{0, 1, 2}, {1, 2, 3, 4}}));
    // A completed but short strip is invalid even after a valid one. The
    // device's separate inline vertex path has its own length rules.
    for (unsigned count = 0; count < 3; ++count) {
        words[10] = count ? 0x41810 : 0x40100; // range or no-op
        words[11] = count ? (count - 1) << 24 : 0;
        assert(rejected([&] { decode(5, 7); }).find("lacks a triangle") !=
               std::string::npos);
    }
    words[10] = 0x41810;
    words[11] = 0x03000001;
    rejected([&] { decode(4, 7); });
    rejected([&] { decode(5, 6); });
    for (auto invalid : {0x40041804U, 0x40041801U, 0x5ffc1800U, 0x40001800U}) {
        words[2] = invalid;
        rejected([&] { decode(5, 7); });
    }
    words[2] = 0x40041800;
    words[13] = 6;
    rejected([&] { decode(5, 7); });
    words[13] = 0;
    size_t left = 7;
    rejected([&] {
        ngb::content::recorded_strips(push.slice(0, sizeof(words) - 8), 5,
                                      left);
    });
}

// Another map's words may follow the file in the heap. An event must not take
// its conditions or its actions from them.
static void check_event_ends()
{
    struct {
        Pack pack;
        unsigned start;
        unsigned sections[MAP_SECTIONS];
        unsigned offsets[2];
        unsigned words[4];
        unsigned after[4];
    } map{};
    constexpr auto base = offsetof(decltype(map), sections);
    constexpr auto bytes = offsetof(decltype(map), after);
    constexpr auto offset = offsetof(decltype(map), words) - base;
    map.pack.count = 1;
    map.pack.offsets = map.pack.second_table = offsetof(decltype(map), start);
    map.start = base;
    map.sections[MAP_SECTION_EVENTS] = offsetof(decltype(map), offsets) - base;
    map.offsets[0] = offset;
    map.after[0] = EVENT_CONDITIONS;
    map.after[1] = EVENT_ACTIONS;
    map.after[3] = EVENT_END;
    ngb::bind_map(&map.pack, bytes);
    pack_relocate(&map.pack);
    auto *previous = map_file;
    map_file = reinterpret_cast<MapFile *>(&map);
    auto load = [&](std::initializer_list<unsigned> words) {
        std::copy(words.begin(), words.end(), map.words);
        events_load(map.offsets);
    };
    load({EVENT_TESTS, EVENT_CONDITIONS, EVENT_ACTIONS, EVENT_GROUP_UNRUN});
    assert(events[0].state == EVENT_TESTING && events[0].offset == offset);
    assert(events[0].conditions == map.words + 2 &&
           events[0].actions == map.words + 3);
    load({EVENT_CONDITIONS, 0, 0, EVENT_ACTIONS});
    assert(events[0].actions == map.after);
    rejected([&] { load({EVENT_TESTS, EVENT_CONDITIONS, 0, 0}); });
    rejected([&] { load({EVENT_TESTS, EVENT_ACTIONS, 0, 0}); });
    // The last word is an operand, so the head never meets its conditions.
    rejected([&] { load({EVENT_ACTIONS, 0, EVENT_RUNS, EVENT_CONDITIONS}); });
    // Nor may a code that ends the file take its operands from them.
    const auto difficulty = saved_game.difficulty;
    saved_game.difficulty = static_cast<unsigned char>(map.after[0]);
    for (unsigned code : {EVENT_RUNS, EVENT_RUNS_AT_DIFFICULTY, EVENT_STAGE}) {
        rejected([&] { load({0, 0, 0, code}); });
        assert(events[0].runs == EVENT_RUNS_ENDLESS &&
               events[0].stages[0] == EVENT_STAGE_NONE);
    }
    rejected([&] { load({0, 0, EVENT_RUNS_AT_DIFFICULTY, EVENT_CONDITIONS}); });
    assert(events[0].runs == EVENT_RUNS_ENDLESS);
    saved_game.difficulty = difficulty;
    // The stop names the event, and the file if the heap holds it.
    auto *block = std::find_if(file_blocks, file_blocks + FILE_BLOCKS,
                               [](const auto &b) { return !b.used; });
    assert(block != file_blocks + FILE_BLOCKS);
    block->used = 1;
    block->start = reinterpret_cast<FileAddress>(&map);
    block->file = 7;
    assert(rejected([&] { load({EVENT_TESTS, EVENT_CONDITIONS, 0, 0}); }) ==
           "pack at " + std::to_string(base) + " + " + std::to_string(offset) +
               ": an event reaches the end of map file 7 without its "
               "conditions or its actions");
    file_block_reset(block);
    events_reset();
    map_file = previous;
    ngb::release_pack(&map.pack);
}

void check_pack_bindings()
{
    check_archive_extents();
    check_placement_words();
    check_recorded_strips();
    check_event_ends();
    // Validate packed bounds before widening. Two lists share a directory.
    struct UnitPack {
        Pack pack;
        unsigned parts[5];
        unsigned data[32];
    } character{};
    character.pack.count = 5;
    character.pack.offsets = character.pack.second_table =
        offsetof(UnitPack, parts);
    character.parts[4] = offsetof(UnitPack, data);
    auto *data = character.data;
    data[UNIT_TRANSITIONS] = 96;
    data[24] = data[25] = 80;
    data[20] = 68;
    data[21] = 72;
    bool initial = false;
    auto access = [&] {
        return ngb::unit_data_file(&character.pack, &initial);
    };
    ngb::bind_unit(&character.pack, sizeof(character));
    assert(!ngb::unit_camera(&character.pack));
    rejected([&] { ngb::bind_unit(&character.pack, sizeof(character)); });
    auto *directory = access();
    assert(initial && directory == access() && !initial);
    auto **lists = directory->transitions;
    assert(lists[0] == lists[1] && !lists[2] && !lists[0][2]);
    auto *bytes = reinterpret_cast<unsigned char *>(data);
    assert(transition_program_bound(lists, lists[0][0]) == bytes + 72);
    assert(transition_program_bound(lists, lists[0][1]) == bytes + 80);
    ngb::release_unit(&character.pack);
    data[21] = 100;
    ngb::bind_unit(&character.pack, sizeof(character));
    rejected(access);
    ngb::release_unit(&character.pack);

    // Bind the same address again with camera data alone. A missing
    // character directory must leave neither half registered.
    character.parts[3] = character.parts[4];
    character.parts[4] = 0;
    character.data[0] = character.data[1] = character.data[2] = 0;
    character.pack.count = 4;
    rejected([&] { ngb::bind_unit(&character.pack, sizeof(character)); });
    character.pack.count = 5;
    ngb::bind_unit(&character.pack, sizeof(character));
    assert(ngb::unit_camera(&character.pack) && !access());
    ngb::release_unit(&character.pack);

    // Label and target list share a directory and point into the same
    // writable command stream. The path list has a different sentinel.
    alignas(16) int camera[24] = {8, 56, 1, 48, 1, 48};
    camera[12] = 52;
    camera[14] = 64;
    camera[15] = -1;
    rejected([&] { ngb::bind_camera(camera, sizeof(camera) - 1); });
    ngb::bind_camera(camera, sizeof(camera));
    auto program = ngb::camera_program(camera);
    assert(program && program->labels == program->target_programs);
    assert(program->labels[0] == camera + 13 && !program->eye_program_count);
    assert((void *)ngb::camera_path(camera, 0, 1) == camera + 16);
    rejected([&] { ngb::camera_path(camera, 0, 2); });
    ngb::release_camera(camera);
    camera[2] = -1;
    rejected([&] { ngb::bind_camera(camera, sizeof(camera)); });
    camera[0] = 0;
    ngb::bind_camera(camera, sizeof(camera));
    assert(!ngb::camera_program(camera));
    ngb::release_camera(camera);

    unsigned motion[] = {12, 12, 0, 20, 0, 33};
    rejected([&] { ngb::bind_motion(motion, 20, false); });
    ngb::bind_motion(motion, sizeof(motion), false);
    auto keys = ngb::motion_key_sets(motion);
    assert(keys[0] == keys[1] && !keys[2] && !keys[0][1]);
    assert((void *)keys[0][0] == motion + 5);
    ngb::release_motion(motion);
    motion[0] = 16;
    ngb::bind_motion(motion, sizeof(motion), false);
    keys = ngb::motion_key_sets(motion);
    assert(!keys[0][0] && keys[1][0]);
    ngb::release_motion(motion);

    Map map{};
    map.pack.count = 1;
    map.pack.offsets = map.pack.second_table = offsetof(Map, start);
    map.start = offsetof(Map, data);
    map.data.sections[MAP_SECTION_STAGE] = 11;
    map.data.sections[MAP_SECTION_FOG] = offsetof(MapData, offsets);
    map.data.offsets.fogs = map.data.offsets.fogs_second_half =
        offsetof(MapData, value);
    map.data.value.start = 12;
    auto file = reinterpret_cast<MapFile *>(&map);
    unsigned int *sections[MAP_SECTIONS];
    rejected([&] { map_file_relocate(&map.pack, sizeof(map) - 1); });
    assert(!map.pack.relocated);
    rejected([&] { map_file_sections_resolve(sections, file); });
    assert(map_file_relocate(&map.pack, sizeof(map)));
    map_file_sections_resolve(sections, file);
    assert(reinterpret_cast<uintptr_t>(sections[MAP_SECTION_STAGE]) == 11);
    auto first = reinterpret_cast<FogFile *>(sections[MAP_SECTION_FOG]);
    assert(first->fogs == &map.data.value &&
           first->fogs_second_half == first->fogs);

    check_widened_records(map);

    // Synthetic map. The event command passes a packed byte offset, and
    // the source actions share the flags in this exact map instance.
    auto *previous = map_file;
    map_file = file;
    assert(map_file_base() == reinterpret_cast<uintptr_t>(&map.data));
    matrix_stack_reset();
    matrix_identity(&map_frames[map_frame_current].to_world);
    matrix_identity(&map_frames[map_frame_current].from_world);
    constexpr auto offset = offsetof(MapData, points);
    auto points = reinterpret_cast<int *>(offset);
    auto poses = reinterpret_cast<int *>(offsetof(MapData, poses));
    auto &words = map.data.points;
    words[0] = words[4] = 1;
    words[1] = std::bit_cast<int>(2.F);
    words[5] = std::bit_cast<int>(7.F);
    template_unit.family = UNIT_CHARACTER;
    assert(!action_points_free_all(ACTION_WAIT, points, 8));
    assert(action_points_free_all(ACTION_DONE, points, 8));
    rejected([&] { action_points_free_all(ACTION_NOW, points, 7); });
    rejected([&] { action_points_free_all(ACTION_NOW, points, -4); });
    rejected([&] { action_points_free_all(ACTION_NOW, points, 1024); });
    rejected([&] { ngb::map_event_list(&map.pack, offset + 1, 8, 4); });
    assert(words[0] == 1 && words[4] == 1);
    assert(action_points_free_all(ACTION_NOW, points, 8));
    assert(!words[0] && !words[4]);
    auto pick = [&](unsigned char how) {
        assert(action_template_place_pick(how, points, 8, ACTION_NOW));
        return template_unit.positions[0].x;
    };
    assert(pick(TEMPLATE_PICK_FARTHEST) == 7 && !words[0] && words[4]);
    assert(pick(TEMPLATE_PICK_FARTHEST) == 2 && words[0] && words[4]);
    assert(pick(TEMPLATE_PICK_NEAREST) == 2 && words[0] && !words[4]);
    map.data.poses[0] = 1;
    map.data.poses[2] = std::bit_cast<int>(4.F);
    assert(action_poses_free_all(ACTION_NOW, poses, 7) && !map.data.poses[0]);
    assert(
        action_template_pose_pick(ACTION_NOW, TEMPLATE_PICK_NEAREST, poses, 7));
    assert(template_unit.positions[0].y == 4 && map.data.poses[0]);
    assert(words[0] && !words[4]);
    template_unit.family = UNIT_NO_FAMILY;
    map_file = previous;

    Scene scene{};
    scene.pack.count = 3;
    scene.pack.offsets = scene.pack.second_table = offsetof(Scene, parts);
    scene.parts[0] = offsetof(Scene, ids);
    scene.parts[1] = offsetof(Scene, command);
    scene.parts[2] = offsetof(Scene, offsets);
    scene.ids[1] = SCENE_BLOCK_COMMANDS;
    scene.ids[2] = SCENE_BLOCK_FOG;
    scene.ids[3] = PACK_IDS_END;
    scene.command[0] = SCENE_COMMAND_END;
    scene.offsets.fogs = sizeof(FogFileOffsets);
    scene.value.start = 23;
    auto get = [&] {
        return static_cast<FogFile *>(
            ngb::scene_part(&scene.pack, SCENE_BLOCK_FOG));
    };
    rejected([&] { scene_file_relocate(&scene.pack, sizeof(scene) - 1); });
    rejected(get);
    scene_file_relocate(&scene.pack, sizeof(scene));
    auto second = get();
    assert(second->fogs == &scene.value && !second->fogs_second_half);
    rejected([&] { scene_file_relocate(&scene.pack, sizeof(scene)); });
    assert(get() == second);
    first->fogs_second_half->start = 19;
    assert(first->fogs->start == 19 && second->fogs->start == 23);
    ngb::release_pack(&scene.pack);
    rejected(get);
    scene.offsets.fogs = 0;
    scene_file_relocate(&scene.pack, sizeof(scene));
    assert(!get()->fogs);
    ngb::release_pack(&scene.pack);
    assert(first->fogs->start == 19);
    ngb::release_pack(&map.pack);
    rejected([&] { ngb::map_event_list(&map.pack, offset, 8, 4); });
    rejected([&] { map_file_sections_resolve(sections, file); });
    // The copies go with the map.
    rejected([&] { ngb::bind_record<item_record>(&map.pack, map.data.items); });
}
