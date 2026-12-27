#include <cassert>
#include <cstddef>
#include <cstdio>
#include "fiber.h"
#include "flash_step_table.h"
#include "pack_bindings.h"
#include "scene_read.h"
#include "event/action_codes.h"
#include "event/conditions.h"
#include "event/event.h"
#include "game/chapter.h"
#include "game/pads.h"
#include "game/play.h"
#include "input/pad.h"
#include "map/file.h"
#include "map/map.h"
#include "map/room.h"
#include "map/stream.h"
#include "map/volume.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "scene/scene.h"
#include "stage/stage.h"

namespace
{
struct EventMap {
    unsigned int sections[MAP_SECTIONS];
    unsigned int offsets[4];
    unsigned int watched[22];
    unsigned int skipped[22];
    unsigned int start[21];
};

struct MapPack {
    Pack pack;
    unsigned int offsets[3];
    unsigned int past; // a lookup past the count would find this
    EventMap data;
};

constexpr EventMap initial = {{0, 0, 0, 0, 0, 0, offsetof(EventMap, offsets)},
                              {offsetof(EventMap, watched),
                               offsetof(EventMap, skipped),
                               offsetof(EventMap, start), 0},
                              {EVENT_TESTS,
                               EVENT_RUNS,
                               1,
                               EVENT_CONDITIONS,
                               CONDITION_EVENT_FLAG,
                               0,
                               1,
                               EVENT_AND,
                               CONDITION_EVENT_FLAG,
                               1,
                               0,
                               EVENT_AND,
                               CONDITION_SCENE_SKIPPED,
                               0,
                               EVENT_ACTIONS,
                               0,
                               EVENT_ACTION_TIME,
                               0,
                               EVENT_ACTION_EVENT_FLAG_SET,
                               1,
                               1,
                               EVENT_END},
                              {EVENT_TESTS,
                               EVENT_RUNS,
                               1,
                               EVENT_CONDITIONS,
                               CONDITION_EVENT_FLAG,
                               0,
                               1,
                               EVENT_AND,
                               CONDITION_EVENT_FLAG,
                               1,
                               0,
                               EVENT_AND,
                               CONDITION_SCENE_SKIPPED,
                               1,
                               EVENT_ACTIONS,
                               0,
                               EVENT_ACTION_TIME,
                               0,
                               EVENT_ACTION_EVENT_FLAG_SET,
                               1,
                               2,
                               EVENT_END},
                              {EVENT_TESTS,
                               EVENT_RUNS,
                               1,
                               EVENT_CONDITIONS,
                               EVENT_ACTIONS,
                               0,
                               EVENT_ACTION_TIME,
                               0,
                               EVENT_ACTION_EVENT_FLAG_SET,
                               0,
                               1,
                               EVENT_ACTIONS,
                               0,
                               EVENT_ACTION_TIME,
                               0,
                               EVENT_ACTION_SCENE_PENDING_SET,
                               0,
                               0,
                               0,
                               0,
                               EVENT_END}};

// Where the port's flash step is called. The map's comes between an event's
// request and the scene that answers it. Play's comes once a step, with the
// pads of that step.
int guards, guards_at_request, turns;
void guard()
{
    ++guards;
    if (scene_pending != SCENE_NONE) {
        assert(saved_game.event_flags[0] == 1 && !scene_is_playing());
        ++guards_at_request;
    }
}
void turn()
{
    ++turns;
    assert(play_pads[player_pads[0]].history_count == turns);
}
constexpr auto counted = [] {
    auto calls = unexpected_calls;
    calls.turn = turn;
    calls.guard = guard;
    return calls;
}();
} // namespace

void check_map_scene(bool skip, bool delayed, bool menu)
{
    MapPack image{};
    image.pack.count = 3;
    image.pack.offsets = image.pack.second_table = offsetof(MapPack, offsets);
    image.offsets[0] = image.offsets[2] = offsetof(MapPack, data);
    image.past = offsetof(MapPack, data);
    image.data = initial;
    auto pack = &image.pack;
    ngb::bind_map(pack, sizeof(image));
    int relocated = pack_relocate(pack);
    assert(!relocated && pack_relocate(pack) == 1);
    assert(!pack_child(pack, 1) && !pack_child(pack, 3));
    assert(pack_entry(pack, 0) == &image.data &&
           pack_entry(pack, 2) == &image.data);
    assert(image.offsets[0] == offsetof(MapPack, data));
    map_file = reinterpret_cast<MapFile *>(pack);
    assert(map_file_base() >> 32);
    events_load(image.data.offsets);
    assert(events[2].actions == image.data.start + 5);
    assert(events[2].state == EVENT_TESTING);
    chapter_current = CHAPTER_NONE;
    units[0].room = ROOM_NONE;
    units[0].stage = STAGE_ID_NONE;
    units[0].volume = VOLUME_NONE;
    map_current = 0;
    map_next = MAP_NONE;
    map_state = MAP_STATE_NONE;
    stream_reset();
    scene_pending = SCENE_NONE;
    scene_skipped = 0;
    system_save.scenes_seen[0] = 1;
    auto flags = saved_game.event_flags;
    flags[0] = flags[1] = 0;
    const int began = play_steps;
    guards = guards_at_request = turns = 0;
    assert(!ngb::flash_step);
    ngb::flash_step = &counted;
    task_start(MAP_TASK, map_task_loop);
    tasks_run();
    assert(!flags[0] && !flags[1] && !scene_is_playing());
    auto before = play_steps;
    tasks_run();
    assert(flags[0] == 1 && !flags[1] && events[2].state == EVENT_SPENT);
    assert(image.data.start[5] == EVENT_GROUP_DONE &&
           image.data.start[12] == EVENT_GROUP_DONE);
    if (delayed) {
        wait_for_scene_read(menu);
    } else {
        assert(play_step_ran && play_steps == before + 1);
    }
    assert(scene_pending == SCENE_NONE && scene_current == 0);
    auto &pad = pads[player_pads[0]];
    pad.pressed = skip ? PAD_START : 0;
    for (int i = 0; i < (skip ? 2 : 3); ++i) {
        tasks_run();
        pad.pressed = 0;
        assert(!play_step_ran && !flags[1]);
        assert(events[2].spent_steps == 0);
    }
    assert(!scene_is_playing() && scene_skipped == skip);
    if (delayed) {
        check_scene_input(false);
        pad.held |= PAD_B;
    }
    tasks_run();
    if (delayed) {
        check_scene_input(true);
    }
    assert(play_step_ran && flags[1] == (skip ? 2 : 1));
    assert(events[skip ? 1 : 0].state == EVENT_SPENT);
    assert(events[2].spent_steps == 1 && !scene_skipped);
    assert(!scene_is_playing());
    tasks_run();
    assert(flags[1] == (skip ? 2 : 1) && events[2].spent_steps == 2);
    assert(events[skip ? 0 : 1].state == EVENT_TESTING);
    task_end(MAP_TASK);
    ngb::flash_step = nullptr;
    // One guard for each step of the map. A scene has steps of its own.
    assert(guards == 3 && guards_at_request == 1);
    assert(turns == (delayed ? play_steps - began : 0));
    if (delayed) {
        unmount_test_archive();
    }
    assert(!ngb::live_stacks());
    events_reset();
    map_file = nullptr;
    ngb::release_pack(pack);
    std::printf(
        "map event groups done, delayed=%d menu=%d skip=%d successor flag=%d\n",
        delayed, menu, skip, flags[1]);
}
