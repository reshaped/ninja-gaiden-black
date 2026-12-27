#include "areas.h"
#include "numbers.h"
#include "event/conditions.h"
#include "map/frame.h"
#include "map/room.h"
#include "map/volume.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "unit/unit.h"
#include <algorithm>
#include <cmath>

// The point query used by units_volume_find in map/room.cpp.
extern bool volume_contains(const float *point, Volume *volume, Vector *x,
                            Vector *y, Vector *z);

namespace ngb::flash
{
namespace
{
enum class Kind { ball, box, volume, room, line };
struct Area {
    Kind kind;
    float values[9];
    friend bool operator==(const Area &a, const Area &b)
    {
        return a.kind == b.kind &&
               std::equal(std::begin(a.values), std::end(a.values), b.values);
    }
};
struct Areas {
    Area areas[areas_most];
    int count = 0;
    void add(const Area &area)
    {
        if (count > areas_most ||
            std::find(areas, areas + count, area) != areas + count) {
            return;
        }
        if (count < areas_most) {
            areas[count] = area;
        }
        ++count; // One past the end says that there are too many.
    }
};
thread_local Areas asking, asked;
thread_local bool known;

template <int n> void note(Kind kind, const float (&values)[n])
{
    Area area{kind, {}};
    std::copy(values, values + n, area.values);
    asking.add(area);
}

bool placed_room_holds(int index, const Vector &at)
{
    auto &room = rooms[index];
    return room.free != ROOM_FREE && room.loaded && room.state == ROOM_PLACED &&
           room_contains(&at.x, &room);
}

// A unit is in the first volume that holds it.
int volume_at(const Vector &at)
{
    for (int i = 0; i < VOLUMES && volumes[i].kind != VOLUME_FREE; ++i) {
        if (volume_contains(&at.x, &volumes[i], nullptr, nullptr, nullptr)) {
            return i;
        }
    }
    return VOLUME_NONE;
}

// Whether his body, taken as an upright post, comes this close to a line.
bool post_meets(const float *line, float radius, const Vector &feet)
{
    // Points on the post no farther apart than the post is thick.
    for (float height : body_heights) {
        const float at[] = {feet.x, feet.y + height, feet.z};
        float along = 0, length = 0;
        for (int i = 0; i < 3; ++i) {
            const float way = line[i + 3] - line[i];
            along += (at[i] - line[i]) * way;
            length += way * way;
        }
        const float part =
            length > 0 ? std::clamp(along / length, 0.F, 1.F) : 0.F;
        float squared = 0;
        for (int i = 0; i < 3; ++i) {
            const float off = at[i] - line[i] - part * (line[i + 3] - line[i]);
            squared += off * off;
        }
        if (squared <= (radius + body_radius) * (radius + body_radius)) {
            return true;
        }
    }
    return false;
}
} // namespace

void area_near_point(const Vector &centre, float range_squared)
{
    note(Kind::ball, {centre.x, centre.y, centre.z, range_squared});
}

void area_in_box(const float (&box)[9])
{
    note(Kind::box, box);
}

void area_in_volume(unsigned char volume)
{
    note(Kind::volume, {float(volume)});
}

void area_in_room(unsigned char room)
{
    note(Kind::room, {float(room)});
}

void area_on_line(const float (&line)[7])
{
    note(Kind::line, line);
}

void areas_close(bool keep)
{
    if (keep) {
        for (int i = 0; i < (std::min)(asking.count, areas_most); ++i) {
            asked.add(asking.areas[i]);
        }
        if (asking.count > areas_most) {
            asked.count = asking.count;
        }
    } else {
        asked = asking;
    }
    asking.count = 0;
    known = true;
}

int areas_count()
{
    return known && asked.count <= areas_most ? asked.count : -1;
}

void areas_forget()
{
    known = false;
}

bool area_holds(int area, const Vector &feet)
{
    const auto &[kind, v] = asked.areas[area];
    if (kind == Kind::volume) {
        return volume_at(feet) == int(v[0]);
    }
    if (kind == Kind::room) {
        // units_filter_room reads the assigned room. units_rooms_assign
        // keeps that room while it still holds him, even in an overlap.
        const int own = units[0].room;
        if (own < ROOMS && placed_room_holds(own, feet)) {
            return own == int(v[0]);
        }
        return int(v[0]) < ROOMS && room_contains(&feet.x, &rooms[int(v[0])]);
    }
    Vector at;
    matrix_push(&map_frames[map_frame_current].from_world);
    matrix_transform_point(&matrix_current, &at.x, &feet.x);
    matrix_pop(1);
    if (kind == Kind::line) {
        return post_meets(v, v[6], at);
    }
    at.x -= v[0];
    at.y -= v[1];
    at.z -= v[2];
    if (kind == Kind::ball) {
        return at.x * at.x + at.y * at.y + at.z * at.z <= v[3];
    }
    return box_holds(&at, v[3], v[4], v[5], v[6], v[7], v[8]);
}

bool stage_keeps(const Vector &feet)
{
    // He leaves his room only when it no longer holds him, even where another
    // one does too.
    const auto &player = units[0];
    if (player.room < ROOMS && placed_room_holds(player.room, feet)) {
        return true;
    }
    // Then any other that holds him may be the next.
    bool held = false;
    for (int i = 0; i < ROOMS; ++i) {
        if (placed_room_holds(i, feet)) {
            if (room_stage((unsigned char)i) != player.stage) {
                return false;
            }
            held = true;
        }
    }
    return held;
}
} // namespace ngb::flash
