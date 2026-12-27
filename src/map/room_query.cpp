#include "character/info.h"
#include "collision/box.h"
#include "collision/query.h"
#include "file/list.h"
#include "file/load.h"
#include "map/frame.h"
#include "map/link.h"
#include "map/room.h"
#include "map/stream.h"
#include "map/volume.h"
#include "math/angle.h"
#include "math/box.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "stage/stage.h"
#include "unit/remove.h"
#include "unit/unit.h"

// whether room index is ROOM_PLACED and holds the unit's position, and stage
// has the unit's files
bool room_has_unit_files(unsigned char index, Unit *unit, unsigned short stage);

bool room_is_ready(unsigned char index)
{
    bool result = true;
    // @bug memory: a call for ROOM_NONE reads rooms[ROOM_NONE], past the
    // table. the answer is false whatever it reads
    if (rooms[index].state != ROOM_PLACED) {
        result = false;
    }
    if (index != ROOM_NONE) {
        if (room_stages[index] < STAGE_ID_NONE) {
            unsigned char i = 0;
            do {
                if (room_stages[index] == stages[i].id) {
                    break;
                }
                i++;
            } while (i < STAGES);
            if (i < STAGES) {
                if (!stages[i].used) {
                    result = false;
                }
                return result;
            }
        }
    }
    return false;
}

void room_reach_override_add(unsigned char index)
{
    unsigned char free = ROOMS;
    unsigned char i;
    for (i = 0; i < ROOMS; i++) {
        unsigned char room = reach_override[i];
        if (room == ROOM_NONE) {
            if (free == ROOMS) {
                free = i;
            }
        } else if (index == room) {
            break;
        }
    }
    if (i < ROOMS) {
        return;
    }
    if (free < ROOMS) {
        reach_override[free] = index;
    }
}

void room_reach_override_remove(unsigned char index)
{
    unsigned char *place = reach_override;
    for (int i = 0; i < ROOMS; i++, place++) {
        if (index == *place) {
            *place = ROOM_NONE;
        }
    }
}

// check whether the stage has the unit's files in its kept blocks.
//
// @hack link: replacing __forceinline with inline changes the code in
// rooms_find_unit_files_any, unit_room_find and room_has_unit_files
static __forceinline bool unit_files_are_resident(Unit *unit,
                                                  unsigned short stage)
{
    file_list_clear(&load_list);
    file_list_add_kind_row(&load_list, unit->family, unit->kind, ROW_CHOSEN);
    return file_list_is_resident(0, 0, &load_list, stage, 1);
}

bool rooms_find_unit_files(Unit *unit, unsigned short *stage,
                           unsigned char *index)
{
    for (unsigned char i = 0; i < ROOMS; i++) {
        Room *room = &rooms[i];
        unsigned short taken = room->stage;
        if (stage_find_inline(taken) == STAGE_NONE) {
            continue;
        }
        if (room->state == ROOM_OUT_OF_REACH) {
            continue;
        }
        if (!room_contains(unit->position, room)) {
            continue;
        }
        if (unit_files_are_resident(unit, room->stage)) {
            *stage = taken;
            *index = i;
            return true;
        }
    }
    return false;
}

bool rooms_find_unit_files_any(Unit *unit, unsigned short *stage,
                               unsigned char *index)
{
    for (unsigned char i = 0; i < ROOMS; i++) {
        Room *room = &rooms[i];
        unsigned short taken = room->stage;
        unsigned short space_stage = room_stage(i);
        unsigned char found = stage_find_inline(taken);
        unsigned char space_found = stage_find_inline(space_stage);
        if (found == STAGE_NONE) {
            if (space_found == STAGE_NONE) {
                continue;
            }
            taken = space_stage;
        }
        // @hack redundant: a test that never passes. stage_find_inline has
        // found a stage for taken. it finds none for STAGE_ID_NONE
        if (taken == STAGE_ID_NONE) {
            continue;
        }
        if (room->state == ROOM_OUT_OF_REACH) {
            continue;
        }
        if (!room_contains(unit->position, room)) {
            continue;
        }
        if (unit_files_are_resident(unit, taken)) {
            *stage = taken;
            *index = i;
            return true;
        }
    }
    return false;
}

bool unit_room_find(Unit *unit)
{
    bool found = false;
    unsigned short stage;
    unsigned char room = unit->room;
    if (room != ROOM_NONE) {
        stage = room_stage(room);
        if (room_has_unit_files(room, unit, stage) == true) {
            unit->stage = stage;
            return true;
        }
    }
    for (unsigned char i = 0; i < ROOMS; i++) {
        stage = room_stage(i);
        if (room_has_unit_files(i, unit, stage) == true) {
            unit->room = i;
            found = true;
            break;
        }
    }
    if (found) {
        unit->stage = stage;
    }
    return found;
}

bool room_has_unit_files(unsigned char index, Unit *unit, unsigned short stage)
{
    Room *room = &rooms[index];
    bool found = false;
    if (room->free == ROOM_FREE) {
        return false;
    }
    if (!room->loaded) {
        return false;
    }
    if (room->state < ROOM_PLACED) {
        return false;
    }
    if (room_contains(unit->position, room)) {
        if (unit_files_are_resident(unit, stage)) {
            found = true;
        }
    }
    return found;
}

void volumes_rebase(void)
{
    __declspec(align(16)) Matrix saved;
    __declspec(align(16)) Matrix turned;
    Vector point;
    matrix_push(&map_frames[map_frame_current].from_world);
    matrix_copy_inline(&saved, &matrix_current);
    matrix_pop(1);
    matrix_push_base();
    matrix_copy_rotation(matrix_current.m,
                         map_frames[map_frame_current].to_world.m);
    matrix_multiply_rotation(matrix_current.m, matrix_current.m,
                             map_frames[map_frame_current].place.m);
    matrix_copy_inline(&turned, &matrix_current);
    matrix_pop(1);
    for (int i = 0; i < VOLUMES; i++) {
        Volume *volume = &volumes[i];
        if (volume->kind != VOLUME_FREE) {
            matrix_push(&saved);
            matrix_transform_point(&matrix_current, &point.x,
                                   &volume->position.x);
            matrix_copy_inline(&matrix_current,
                               &map_frames[map_frame_current].to_world);
            matrix_product(&matrix_current,
                           &map_frames[map_frame_current].place,
                           &matrix_current);
            matrix_transform_point_from_to(&matrix_current, &point.x,
                                           &volume->position.x);
            matrix_pop(1);
            matrix_push(&turned);
            Vector up = {0.0F, 1.0F, 0.0F, 1.0F};
            matrix_rotate_y(angle_from_degrees_by_reciprocal(volume->angles.y));
            matrix_rotate_x(angle_from_degrees_by_reciprocal(volume->angles.x));
            matrix_rotate_z(angle_from_degrees_by_reciprocal(volume->angles.z));
            matrix_transform_direction_from_to(&matrix_current, &up.x,
                                               &volume->up.x);
            matrix_copy_inline(&volume->rotation, &matrix_current);
            matrix_invert_rigid();
            matrix_copy_inline(&volume->inverse, &matrix_current);
            matrix_pop(1);
        }
    }
}

void stream_areas_rebase(void)
{
    __declspec(align(16)) Matrix saved;
    __declspec(align(16)) Matrix turned;
    matrix_push(&map_frames[map_frame_current].from_world);
    matrix_copy_inline(&saved, &matrix_current);
    matrix_pop(1);
    matrix_push_base();
    matrix_copy_rotation(matrix_current.m,
                         map_frames[map_frame_current].to_world.m);
    matrix_multiply_rotation(matrix_current.m, matrix_current.m,
                             map_frames[map_frame_current].place.m);
    matrix_copy_inline(&turned, &matrix_current);
    matrix_pop(1);
    for (int i = 0; i < STREAM_AREAS; i++) {
        StreamArea *area = &stage_areas[i];
        if (area->count != 0) {
            Vector point;
            matrix_push(&saved);
            matrix_transform_point(&matrix_current, &point.x,
                                   &area->extent.corner.x);
            matrix_copy_inline(&matrix_current,
                               &map_frames[map_frame_current].to_world);
            matrix_product(&matrix_current,
                           &map_frames[map_frame_current].place,
                           &matrix_current);
            matrix_transform_point_from_to(&matrix_current, &point.x,
                                           &area->extent.corner.x);
            matrix_pop(1);
            matrix_push(&turned);
            matrix_rotate_y(angle_from_degrees_by_reciprocal(area->angles.y));
            matrix_rotate_x(angle_from_degrees_by_reciprocal(area->angles.x));
            matrix_rotate_z(angle_from_degrees_by_reciprocal(area->angles.z));
            matrix_copy_inline(&area->rotation, &matrix_current);
            matrix_invert_rigid();
            matrix_copy_inline(&area->inverse, &matrix_current);
            matrix_pop(1);
        }
    }
    for (int i = 0; i < STREAM_AREAS; i++) {
        StreamArea *area = &neighbour_areas[i];
        if (area->count != 0) {
            Vector point;
            matrix_push(&saved);
            matrix_transform_point(&matrix_current, &point.x,
                                   &area->extent.corner.x);
            matrix_copy_inline(&matrix_current,
                               &map_frames[map_frame_current].to_world);
            matrix_product(&matrix_current,
                           &map_frames[map_frame_current].place,
                           &matrix_current);
            matrix_transform_point_from_to(&matrix_current, &point.x,
                                           &area->extent.corner.x);
            matrix_pop(1);
            matrix_push(&turned);
            matrix_rotate_y(angle_from_degrees_by_reciprocal(area->angles.y));
            matrix_rotate_x(angle_from_degrees_by_reciprocal(area->angles.x));
            matrix_rotate_z(angle_from_degrees_by_reciprocal(area->angles.z));
            matrix_copy_inline(&area->rotation, &matrix_current);
            matrix_invert_rigid();
            matrix_copy_inline(&area->inverse, &matrix_current);
            matrix_pop(1);
        }
    }
    for (int i = 0; i < LINK_BOXES; i++) {
        LinkBox *box = &preload_boxes[i];
        if (box->key != MAP_NONE) {
            Vector point;
            matrix_push(&saved);
            matrix_transform_point(&matrix_current, &point.x,
                                   &box->extent.corner.x);
            matrix_copy_inline(&matrix_current,
                               &map_frames[map_frame_current].to_world);
            matrix_product(&matrix_current,
                           &map_frames[map_frame_current].place,
                           &matrix_current);
            matrix_transform_point_from_to(&matrix_current, &point.x,
                                           &box->extent.corner.x);
            matrix_pop(1);
            matrix_push(&turned);
            matrix_rotate_y(angle_from_degrees_by_reciprocal(box->angles.y));
            matrix_rotate_x(angle_from_degrees_by_reciprocal(box->angles.x));
            matrix_rotate_z(angle_from_degrees_by_reciprocal(box->angles.z));
            matrix_copy_inline(&box->rotation, &matrix_current);
            matrix_invert_rigid();
            matrix_copy_inline(&box->inverse, &matrix_current);
            matrix_pop(1);
        }
    }
    for (int i = 0; i < LINK_BOXES; i++) {
        LinkBox *box = &exit_boxes[i];
        if (box->key != MAP_NONE) {
            Vector point;
            matrix_push(&saved);
            matrix_transform_point(&matrix_current, &point.x,
                                   &box->extent.corner.x);
            matrix_copy_inline(&matrix_current,
                               &map_frames[map_frame_current].to_world);
            matrix_product(&matrix_current,
                           &map_frames[map_frame_current].place,
                           &matrix_current);
            matrix_transform_point_from_to(&matrix_current, &point.x,
                                           &box->extent.corner.x);
            matrix_pop(1);
            matrix_push(&turned);
            matrix_rotate_y(angle_from_degrees_by_reciprocal(box->angles.y));
            matrix_rotate_x(angle_from_degrees_by_reciprocal(box->angles.x));
            matrix_rotate_z(angle_from_degrees_by_reciprocal(box->angles.z));
            matrix_copy_inline(&box->rotation, &matrix_current);
            matrix_invert_rigid();
            matrix_copy_inline(&box->inverse, &matrix_current);
            matrix_pop(1);
        }
    }
}

void active_rooms_collect(void)
{
    int i, count;
    for (i = 0, count = 0; i < ROOMS; i++) {
        if (rooms[i].loaded == 1 && rooms[i].state != ROOM_OUT_OF_REACH) {
            active_rooms[count++] = i;
        }
    }
    for (; count < ROOMS + 1; count++) {
        active_rooms[count] = ROOMS;
    }
    placed_meshes_collect_objects();
    placed_meshes_collect_pieces();
}

float volumes_nearest(unsigned char kind, const Vector *point, Vector *out)
{
    float best = -1.0F;
    for (int i = 0; i < VOLUMES && volumes[i].kind != VOLUME_FREE; i++) {
        Volume *volume = &volumes[i];
        if (kind == volume->kind) {
            AxisBox local;
            Vector offset;
            Vector nearest;
            point_set(&local.corner, 0.0F, 0.0F, 0.0F);
            vector_copy3(&local.size, &volume->size);
            local.size.w = 1.0F;
            vector_subtract(&offset, point, &volume->position);
            offset.w = 1.0F;
            matrix_push(&volume->inverse);
            matrix_transform_direction(&matrix_current, &offset.x, &offset.x);
            matrix_pop(1);
            float distance = box_nearest(&local, &offset, &nearest);
            matrix_push(&volume->rotation);
            matrix_transform_direction(&matrix_current, &nearest.x, &nearest.x);
            matrix_pop(1);
            nearest.x = volume->position.x + nearest.x;
            nearest.y = volume->position.y + nearest.y;
            nearest.z = volume->position.z + nearest.z;
            nearest.w = 1.0F;
            if (best < 0.0F || distance < best) {
                best = distance;
                vector_copy(out, &nearest);
            }
        }
    }
    return best;
}

void unit_remove_out_of_reach(unsigned char index, Unit *unit)
{
    // @hack link: each arm calls unit_remove. merging these into one call under
    // one test changes the code of units_room_rebind, in map/room.cpp
    bool waits_for_reach =
        unit->family == UNIT_CHARACTER && !unit_drop_removed_at_once(index);
    if (waits_for_reach) {
        // @bug memory: a character in no room reads reach_changes[ROOM_NONE],
        // past the table, and stays unless that byte is ROOM_LEFT_REACH
        if (reach_changes[unit->room] == ROOM_LEFT_REACH) {
            unit_remove(index, unit);
        }
    } else {
        unit_remove(index, unit);
    }
}

unsigned char volume_kind(const float *point)
{
    return volumes_kind_at(point, 0, 0, 0, 0);
}
