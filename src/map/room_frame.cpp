#include "map/frame.h"
#include "map/room.h"
#include "math/box.h"
#include "math/matrix.h"
#include "math/vector.h"

char room_frame(int index, AxisBox *bounds, Matrix **to_world,
                Matrix **from_world)
{
    if (index < 0 || index >= ROOMS) {
        return ROOM_FRAME_NO_ROOM;
    }
    Room *room = &rooms[index];
    if (!room->loaded) {
        return ROOM_FRAME_OUT_OF_REACH;
    }
    if (bounds) {
        vector_copy3(&bounds->corner, &room->bounds.corner);
        vector_copy3(&bounds->size, &room->bounds.size);
    }
    if (room->state == ROOM_OUT_OF_REACH) {
        return ROOM_FRAME_OUT_OF_REACH;
    }
    if (to_world) {
        if (room->other_room != ROOM_NONE) {
            *to_world = &map_frames[map_frame_current ^ 1].to_world;
        } else {
            *to_world = &map_frames[map_frame_current].to_world;
        }
    }
    if (from_world) {
        if (room->other_room != ROOM_NONE) {
            *from_world = &map_frames[map_frame_current ^ 1].from_world;
        } else {
            *from_world = &map_frames[map_frame_current].from_world;
        }
    }
    return ROOM_FRAME_IN_REACH;
}
