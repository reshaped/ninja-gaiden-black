// The places that events ask about, as Flash Step hears of them. The events'
// own conditions run here on a made-up map. Where one finds the player in a
// place, so must Flash Step, and nowhere else.
#include "flash_step/areas.h"
#include "flash_step/numbers.h"
#include "flash_step_table.h"
#include "event/conditions.h"
#include "event/event.h"
#include "game/play.h"
#include "map/frame.h"
#include "map/map.h"
#include "map/room.h"
#include "map/volume.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "unit/unit.h"
#include <algorithm>
#include <bit>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>

extern void units_volume_find();

namespace
{
using namespace ngb::flash;
constexpr auto hooks = [] {
    auto calls = unexpected_calls;
    calls.near_point = area_near_point;
    calls.in_box = area_in_box;
    calls.in_volume = area_in_volume;
    calls.in_room = area_in_room;
    calls.on_line = area_on_line;
    return calls;
}();

struct Selected {
    unsigned char units[UNITS]{};
    explicit Selected(int unit)
    {
        units[unit] = 1;
    }
};

bool near_point(int unit = 0, bool at_most = true)
{
    Selected s(unit);
    return units_filter_near_point(at_most, 3, 1, -2, 2.25F, s.units);
}

bool in_box(int unit = 0, bool inside = true)
{
    Selected s(unit);
    return units_filter_in_box(inside, -2, 0, 1, 3, 2, 1.5F, 10, 35, -5,
                               s.units);
}

bool in_room(int room)
{
    Selected s(0);
    return units_filter_room(s.units, (unsigned char)room);
}

bool on_line()
{
    Selected s(0);
    return units_filter_hit_by_segment(0, 1, 0, 2, 1, 0, .1F, s.units);
}

bool in_volume(int volume)
{
    Selected s(0);
    return units_filter_volume(s.units, (unsigned char)volume);
}

int asked()
{
    areas_close(false);
    return areas_count();
}

void check_noted()
{
    near_point();
    in_box();
    in_box(); // The same place again.
    assert(asked() == 2);
    in_volume(1);
    in_room(5);
    on_line();
    assert(asked() == 3);
    // Outside a place, or about another unit.
    near_point(0, false);
    in_box(0, false);
    near_point(1);
    in_box(1);
    assert(asked() == 0);
    // Without the hooks nothing is told, and the answers are the same.
    const bool found = near_point();
    ngb::flash_step = nullptr;
    assert(near_point() == found);
    ngb::flash_step = &hooks;
    assert(asked() == 1);
    // While he is away, one that was asked about earlier is still watched.
    in_box();
    areas_close(true);
    assert(areas_count() == 2);
    // Unknown until the events have run again.
    areas_forget();
    assert(areas_count() == -1);
    assert(asked() == 0);
    for (int i = 0; i <= areas_most; ++i) {
        assert(asked() == 0);
        for (int j = 0; j < i; ++j) {
            Selected s(0);
            units_filter_near_point(true, float(j), 0, 0, 1, s.units);
        }
        assert(asked() == i);
    }
    for (int j = 0; j <= areas_most; ++j) {
        Selected s(0);
        units_filter_near_point(true, float(j), 0, 0, 1, s.units);
    }
    assert(asked() == -1); // Too many to keep.
}

void check_held()
{
    in_box();
    near_point();
    in_volume(0);
    in_volume(1);
    assert(asked() == 4);
    int held[4]{}, all = 0;
    for (float x = -4; x < 6; x += .3F) {
        for (float y = -1; y < 4; y += .45F) {
            for (float z = -5; z < 5; z += .3F) {
                units[0].positions[0] = {x, y, z, 1};
                units_volume_find();
                const bool answers[] = {in_box(), near_point(), in_volume(0),
                                        in_volume(1)};
                for (int area = 0; area < 4; ++area) {
                    assert(area_holds(area, units[0].positions[0]) ==
                           answers[area]);
                    held[area] += answers[area];
                }
                ++all;
            }
        }
    }
    asked();
    for (int count : held) {
        assert(count > 20 && count < all / 2);
    }
    std::printf("Flash Step finds %d, %d, %d and %d of %d places where the "
                "events' conditions do\n",
                held[0], held[1], held[2], held[3], all);
}

// A room is where the map says that it is. The game gives a unit one of those
// that hold it.
void check_room()
{
    static Room kept;
    std::memcpy(&kept, &rooms[5], sizeof kept);
    units[0].room = ROOM_NONE;
    rooms[5].bounds = {{-1, -1, -1, 1}, {2, 3, 2, 1}};
    rooms[5].other_room = ROOM_NONE;
    in_room(5);
    assert(asked() == 1);
    int held = 0;
    for (float x = -4; x < 4; x += .3F) {
        const Vector at = {x, 1, -.9F, 1};
        const bool holds = room_contains(&at.x, &rooms[5]);
        assert(area_holds(0, at) == holds);
        held += holds;
    }
    assert(held > 2 && held < 20);
    std::memcpy(&rooms[5], &kept, sizeof kept);
}

// An event of another stage says nothing of its place until he is there, so he
// may not pass from one stage to another.
void check_stage()
{
    constexpr unsigned short his = 7, next = 9;
    static Event kept_events[EVENTS];
    std::memcpy(kept_events, events, sizeof kept_events);
    std::memset(static_cast<void *>(events), 0, sizeof kept_events);
    // A place where he is not.
    unsigned int words[] = {CONDITION_UNITS_NEAR_POINT,
                            1,
                            std::bit_cast<unsigned int>(90.F),
                            0,
                            0,
                            std::bit_cast<unsigned int>(1.F),
                            EVENT_ACTIONS};
    events[0].offset = 1;
    events[0].conditions = words;
    events[0].state = EVENT_TESTING;
    std::fill(std::begin(events[0].stages), std::end(events[0].stages),
              EVENT_STAGE_NONE);
    events[0].stages[0] = next;
    const auto hold = play_hold, menu = play_menu_out;
    play_hold = PLAY_TASKS_RUNNING;
    play_menu_out = 0;
    for (auto stage : {his, next}) {
        units[0].stage = stage;
        events_run();
        assert(asked() == (stage == next));
    }
    play_hold = hold;
    play_menu_out = menu;
    std::memcpy(static_cast<void *>(events), kept_events, sizeof kept_events);

    static Room kept[ROOMS];
    static unsigned short kept_stages[ROOMS];
    std::memcpy(kept, rooms, sizeof kept);
    std::memcpy(kept_stages, room_stages, sizeof kept_stages);
    for (auto &room : rooms) {
        room.free = ROOM_FREE;
        room.loaded = 0;
    }
    // His own is 5. One of the next stage reaches into it and into the other
    // room of his stage, and is the first that he would come to from his own.
    // Another lies past them, and the last three are not ready.
    const struct {
        int index;
        unsigned short stage;
        float from, to;
        unsigned char state, free = ROOM_HELD, loaded = 1;
    } made[] = {{5, his, 0, 2, ROOM_PLACED},
                {6, his, 2, 5, ROOM_PLACED},
                {3, next, 1.5F, 3, ROOM_PLACED},
                {8, next, 5, 6, ROOM_PLACED},
                {9, his, 6, 7, ROOM_WAITING},
                {10, his, 7, 8, ROOM_PLACED, ROOM_FREE},
                {11, his, 8, 9, ROOM_PLACED, ROOM_HELD, 0}};
    for (const auto &[index, stage, from, to, state, free, loaded] : made) {
        auto &room = rooms[index];
        room.bounds = {{from, -9, -9, 1}, {to - from, 18, 18, 1}};
        room.other_room = room.neighbours[0] = ROOM_NONE;
        room.free = free;
        room.loaded = loaded;
        room.state = state;
        room_stages[index] = stage;
    }
    rooms[5].neighbours[0] = 3;
    rooms[5].neighbours[1] = ROOM_NONE;
    // In the overlap he stays in room 5. The other event must still count
    // as a crossing when he leaves room 5 and enters room 3.
    units[0].room = 5;
    units[0].stage = his;
    in_room(3);
    in_room(5);
    assert(asked() == 2);
    for (float x : {1.75F, 2.25F}) {
        Vector at = {x, 0, 0, 1};
        matrix_transform_point(&map_frames[map_frame_current].to_world, &at.x,
                               &at.x);
        const bool into = area_holds(0, at), stays = area_holds(1, at);
        units[0].positions[0] = at;
        units_rooms_assign(1);
        assert(into == in_room(3) && stays == in_room(5));
        assert(into == (x > 2) && stays == !into);
    }
    asked();
    int stays = 0, crosses = 0;
    for (float x = -.95F; x < 10; x += .1F) {
        Vector at = {x, 0, 0, 1};
        matrix_transform_point(&map_frames[map_frame_current].to_world, &at.x,
                               &at.x);
        units[0].room = 5;
        units[0].stage = his;
        const bool keeps = stage_keeps(at);
        // The game's own answer, once he is there.
        units[0].positions[0] = at;
        units_rooms_assign(1);
        const bool ready = rooms_find_containing(ROOM_PLACED, &at.x) >= 0;
        assert(keeps == (ready && units[0].stage == his));
        stays += keeps;
        crosses += units[0].stage == next;
    }
    assert(stays == 40 && crosses == 20);
    std::memcpy(rooms, kept, sizeof kept);
    std::memcpy(room_stages, kept_stages, sizeof kept_stages);
}

void check_line()
{
    // A wire at the height of his knees, and one over his head.
    for (float height : {.5F, 3.F}) {
        // The event's own answer needs a character's shapes, so only tell.
        const float wire[] = {-1, height, 0, 1, height, 0, .05F};
        ngb::flash_step->on_line(wire);
        assert(asked() == 1);
        Vector at = {0, 0, 0, 1};
        matrix_transform_point(&map_frames[map_frame_current].to_world, &at.x,
                               &at.x);
        assert(area_holds(0, at) == (height < 1));
        at = {0, 0, 2, 1};
        matrix_transform_point(&map_frames[map_frame_current].to_world, &at.x,
                               &at.x);
        assert(!area_holds(0, at));
    }
}
} // namespace

void check_flash_step_areas()
{
    static MapFrame frame;
    static Volume kept[3];
    std::memcpy(&frame, &map_frames[map_frame_current], sizeof frame);
    std::memcpy(kept, volumes, sizeof kept);
    const Unit player = units[0];
    units[0].family = UNIT_OBJECT;
    // The map lies turned and moved in the world.
    auto &map = map_frames[map_frame_current];
    matrix_push(&matrix_base);
    matrix_rotate_y(0x1800);
    matrix_current_get(&map.to_world);
    matrix_pop(1);
    map.to_world.m[12] = 1;
    map.to_world.m[13] = .5F;
    map.to_world.m[14] = -1;
    matrix_push(&map.to_world);
    matrix_invert_rigid();
    matrix_current_get(&map.from_world);
    matrix_pop(1);
    // The second volume reaches into the first, which goes before it.
    const auto word = [](float value) {
        return std::bit_cast<unsigned int>(value);
    };
    const unsigned int commands[] = {VOLUME_COMMAND_NEXT,
                                     word(-2),
                                     word(0),
                                     word(-3),
                                     word(2),
                                     word(3),
                                     word(2),
                                     word(0),
                                     word(20),
                                     word(0),
                                     VOLUME_COMMAND_NEXT,
                                     word(-1),
                                     word(0),
                                     word(-2),
                                     word(3),
                                     word(2),
                                     word(3),
                                     word(0),
                                     word(0),
                                     word(0),
                                     VOLUME_COMMAND_END};
    volumes[2].kind = VOLUME_FREE;
    volumes_load(commands);
    volumes[2].kind = VOLUME_FREE;
    assert(!ngb::flash_step);
    ngb::flash_step = &hooks;
    check_noted();
    check_held();
    check_line();
    check_room();
    check_stage();
    ngb::flash_step = nullptr;
    units[0] = player;
    std::memcpy(volumes, kept, sizeof kept);
    std::memcpy(&map_frames[map_frame_current], &frame, sizeof frame);
}
