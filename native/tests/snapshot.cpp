#include <cassert>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include "disc_files.h"
#include "content/disc.h"
#include "content/pack.h"
#include "scene_read.h"
#include "pack_bindings.h"
#include "fiber.h"
#include "event/event.h"
#include "file/load.h"
#include "file/loaded.h"
#include "game/play.h"
#include "hud/hud.h"
#include "map/file.h"
#include "map/frame.h"
#include "map/map.h"
#include "map/placement.h"
#include "map/room.h"
#include "map/volume.h"
#include "math/random.h"
#include "save/saved_game.h"
#include "scene/command_codes.h"
#include "scene/list.h"
#include "scene/scene.h"
#include "stage/stage.h"

extern unsigned short *scene_command_at;
extern int scene_random_seed;
extern void expect_fog_reset();
extern void check_fog_reset();

namespace
{
struct Sections {
    unsigned int slots[MAP_SECTIONS];
    unsigned int space;
    unsigned int placements[PLACEMENT_HEAD_WORDS + PLACEMENT_TAIL_WORDS + 1];
    unsigned int volumes;
    unsigned int offsets[2];
    unsigned int words[6];
};

struct Map {
    Pack pack;
    unsigned int start;
    Sections data;
};

struct Script {
    Pack pack;
    unsigned int offsets[2];
    unsigned short ids[4];
    unsigned short commands[24];
};

Script script = {{},
                 {offsetof(Script, ids), offsetof(Script, commands)},
                 {0, SCENE_BLOCK_COMMANDS, PACK_IDS_END, 0},
                 {SCENE_COMMAND_MUSIC_HOLD,
                  0,
                  0,
                  0,
                  SCENE_COMMAND_SNAPSHOT,
                  SCENE_SNAPSHOT_SAVE,
                  SCENE_COMMAND_RANDOM_SEED,
                  SCENE_SEED_GIVEN,
                  1,
                  0,
                  SCENE_COMMAND_HUD_SHOWN,
                  1,
                  SCENE_COMMAND_SNAPSHOT,
                  SCENE_SNAPSHOT_RESTORE,
                  SCENE_COMMAND_HUD_SHOWN,
                  0,
                  SCENE_COMMAND_WAIT,
                  SCENE_WAIT_STEPS,
                  1,
                  0,
                  0,
                  0,
                  SCENE_COMMAND_END,
                  0}};

SceneListEntry files[] = {{SCENE_LOAD_SCRIPT, 7, 0, 0},
                          {SCENE_LOAD_END, 0, 0, 0}};
Map image;

void prepare_map()
{
    image = {};
    image.pack.count = 1;
    image.pack.offsets = offsetof(Map, start);
    image.pack.second_table = image.pack.offsets;
    image.start = offsetof(Map, data);
    auto &data = image.data;
    data.slots[MAP_SECTION_SPACE] = offsetof(Sections, space);
    data.slots[MAP_SECTION_PLACEMENTS] = offsetof(Sections, placements);
    data.slots[MAP_SECTION_VOLUMES] = offsetof(Sections, volumes);
    data.slots[MAP_SECTION_EVENTS] = offsetof(Sections, offsets);
    data.space = SPACE_COMMAND_END;
    data.placements[PLACEMENT_HEAD_WORDS + PLACEMENT_TAIL_WORDS] =
        PLACEMENT_TEST_END;
    data.volumes = VOLUME_COMMAND_END;
    data.offsets[0] = offsetof(Sections, words);
    data.words[0] = EVENT_TESTS;
    data.words[1] = EVENT_CONDITIONS;
    data.words[2] = EVENT_ACTIONS;
    data.words[3] = EVENT_GROUP_UNRUN;
    data.words[4] = EVENT_END;
    bool relocated = map_file_relocate(&image.pack, sizeof(image));
    assert(relocated);
    map_current = 0;
    map_frame_current = 0;
    map_frame_maps[0] = map_current;
    map_frame_maps[1] = MAP_NONE;
    map_state = MAP_STATE_NONE;
    map_file = reinterpret_cast<MapFile *>(&image);
    loaded_files[LOADED_MAP_FILES].data = map_file;
    map_file_sections_resolve(map_sections, map_file);
    assert(map_sections[MAP_SECTION_EVENTS] == data.offsets);
    events_load(map_sections[MAP_SECTION_EVENTS]);
    events[0].held_steps = 19;
    units[0].room = ROOM_NONE;
    for (auto &stage : stages) {
        stage.id = STAGE_ID_NONE;
    }
}
} // namespace

// Only the restore and its immediate successor come from the disc.
// Keep the fixture map, synthetic save and delayed load under test control.
void load_snapshot_pair(const char *root)
{
    ngb::content::Disc disc(root);
    const DiscTables tables(disc);
    const auto file = tables.scene_script_files.at(SCENE_YASIKI_AYANE);
    const auto bytes = disc_file(disc, file);
    const auto block =
        ngb::content::PackView(bytes).find(SCENE_BLOCK_COMMANDS).value();
    for (size_t at = 0;;) {
        const auto code = block.u16(at);
        const auto size = tables.scene_command_sizes.at(code);
        assert(size >= 2 && size % 2 == 0 && code != SCENE_COMMAND_END);
        const auto command = block.slice(at, size);
        if (code == SCENE_COMMAND_SNAPSHOT &&
            command.u16(2) == SCENE_SNAPSHOT_RESTORE) {
            const auto next = block.u16(at + size);
            assert(size == 4 && next == SCENE_COMMAND_HUD_SHOWN &&
                   tables.scene_command_sizes.at(next) == 4);
            auto pair = block.slice(at, 8);
            assert(pair.u16(6) == 1);
            // Start with the opposite HUD state so the next write is visible.
            script.commands[11] = 0;
            std::memcpy(script.commands + 12, pair.bytes().data(), pair.size());
            std::printf("Fixture uses file %u at %zu, RESTORE then HUD %u\n",
                        file, at, script.commands[15]);
            return;
        }
        at += size;
    }
}

void check_snapshot(bool wait)
{
    script.pack.count = 2;
    script.pack.offsets = offsetof(Script, offsets);
    script.pack.second_table = script.pack.offsets;
    mount_test_archive(files[0].value, &script, sizeof(script));
    tasks_run();
    prepare_map();
    expect_fog_reset();
    unsigned short index = wait ? SCENE_YASIKI_AYANE : 0;
    scene_count = index + 1;
    scene_lists[index] = files;
    Load load{};
    load.file = files[0].value;
    load.owner = load.scene = FILE_KEY_NONE;
    load.start = reinterpret_cast<FileAddress>(&script);
    load.end = load.start + sizeof(script);
    load.size = sizeof(script);
    load.active = load.kept = 1;
    scene_file_relocate(&script.pack, sizeof(script));
    bool added = file_block_add(&load);
    assert(added);
    int queued = load_queue_unload_range(load.start, load.end);
    assert(queued && load_queue_busy_inline());
    const auto before = saved_game.play_time;
    scene_play(index);
    tasks_run();
    const auto seed = scene_random_seed;
    assert(scene_current == index && load_queue_busy_inline());
    if (wait) {
        auto stack = tasks[SCENE_TASK].fiber;
        assert(scene_command_at == script.commands &&
               hud_shown == script.commands[11]);
        assert(scene_state == SCENE_RUNNING && saved_game.play_time == before);
        events[0].held_steps = 0;
        assert(random_below(32768) == 41);
        tasks_run();
        assert(!load_queue_busy_inline() && map_state == MAP_STATE_NONE);
        assert(scene_command_at == script.commands &&
               hud_shown == script.commands[11]);
        assert(tasks[SCENE_TASK].fiber == stack && ngb::visits(stack) == 2);
        tasks_run();
        assert(random_below(32768) == 18467 && scene_random_seed == seed);
        assert(saved_game.play_time == before + 2);
    }
    check_fog_reset();
    assert(map_state == MAP_STATE_STARTED && events[0].held_steps == 19);
    assert(events[0].actions == image.data.words + 3);
    assert(scene_command_at == script.commands + 22 &&
           hud_shown == script.commands[15]);
    tasks_run();
    assert(!scene_is_playing() && !load_queue_busy_inline());
    assert(saved_game.play_time == before + (wait ? 2 : 0));
    unmount_test_archive();
    ngb::release_pack(&image.pack);
    loaded_files[LOADED_MAP_FILES].data = nullptr;
    map_file = nullptr;
    assert(!ngb::live_stacks());
    std::printf("nested snapshot yields=%d restored event=%u cursor=%td\n",
                wait ? 2 : 0, events[0].held_steps,
                scene_command_at - script.commands);
    events_reset();
}
