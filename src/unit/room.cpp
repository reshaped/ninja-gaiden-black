#include "map/frame.h"
#include "map/room.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "unit/place.h"
#include "unit/unit.h"

bool unit_room_point(Unit *unit, float *to)
{
    if (!unit) {
        return false;
    }
    if (unit->family == UNIT_NO_FAMILY) {
        return false;
    }
    if (unit->room == ROOM_NONE) {
        return false;
    }
    Matrix *found;
    Matrix *from_world;
    if (room_frame(unit->room, 0, 0, &found) == ROOM_FRAME_IN_REACH) {
        from_world = found;
    } else {
        from_world = &map_frames[map_frame_current].from_world;
    }
    if (to) {
        matrix_push(from_world);
        matrix_current_transform_point(to, unit->position);
        matrix_pop(1);
    }
    return true;
}

bool unit_position_to_world(Unit *unit)
{
    if (!unit) {
        return false;
    }
    if (unit->family == UNIT_NO_FAMILY) {
        return false;
    }
    if (unit->room == ROOM_NONE) {
        return false;
    }
    Matrix *found;
    Matrix *to_world;
    if (room_frame(unit->room, 0, &found, 0) == ROOM_FRAME_IN_REACH) {
        to_world = found;
    } else {
        to_world = &map_frames[map_frame_current].to_world;
    }
    matrix_push(to_world);
    matrix_current_transform_point_in_place(unit->position);
    matrix_pop(1);
    return true;
}
