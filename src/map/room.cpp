// the player's room controls which stage pieces appear and which units can stay
// in the world

#include <string.h>
#ifdef NGB_ARM64
#include "pack_bindings.h"
#endif
#include "camera/view.h"
#include "character/info.h"
#include "character/query.h"
#include "collision/query.h"
#include "contact/mark.h"
#include "event/template.h"
#include "file/loaded.h"
#include "item/info.h"
#include "item/table.h"
#include "map/camera_area.h"
#include "map/data.h"
#include "map/file.h"
#include "map/frame.h"
#include "map/link.h"
#include "map/map.h"
#include "map/music.h"
#include "map/placement.h"
#include "map/room.h"
#include "map/stream.h"
#include "map/volume.h"
#include "math/angle.h"
#include "math/box.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "object/info.h"
#include "stage/piece.h"
#include "stage/stage.h"
#include "system/compiler.h"
#include "unit/create.h"
#include "unit/unit.h"

// the ends of rooms that an outward search has gone past
#define PASSED_LOW 1
#define PASSED_HIGH 2
#define PASSED_BOTH (PASSED_LOW | PASSED_HIGH)

LinkBox exit_boxes[LINK_BOXES];
LinkBox preload_boxes[LINK_BOXES];
StreamArea neighbour_areas[STREAM_AREAS];
StreamArea stage_areas[STREAM_AREAS];
unsigned short active_rooms[ROOMS + 1];

// how many stages room_stage_ids_load last found. nothing else reads it
unsigned char room_stage_count;

// player room and stage at the last rooms_update. only the room is read
unsigned short player_room_stage;
unsigned char player_volume;
unsigned char player_room;
Vector player_position;

unsigned char camera_area;
unsigned char reach_changes[ROOMS];
unsigned char unread_9464c0; // only ever 0xff
unsigned char music_held;
unsigned char music_held_before;
unsigned char camera_areas_paused_before;
unsigned char camera_volume;
unsigned char camera_room;

void units_volume_find(void);
void camera_room_find(void);
bool volume_contains(const float *point, Volume *volume, Vector *x, Vector *y,
                     Vector *z);
void rooms_reach_update(unsigned char hold_camera_and_music);
void characters_solid_update(void);
void units_room_rebind(void);

static inline void area_stage_add(StreamArea *area, unsigned short stage,
                                  unsigned short map, unsigned char flag)
{
    area->stages[area->count] = stage;
    area->maps[area->count] = map;
    area->flags[area->count] = flag;
    area->count++;
}

// the bounds of a map file's rooms, by room, which its pack's entry 1 holds
static inline AxisBox *map_file_room_bounds(MapFile *file, unsigned short room)
{
#ifdef NGB_ARM64
    return ngb::room_bounds((Pack *)file, room);
#else
    return ((AxisBox **)((char *)file + file->offsets))[1] + room;
#endif
}

static inline void camera_room_set(unsigned char index)
{
    camera_room_stage = room_stage(index);
    camera_room = index;
}

static inline bool item_hangs_from_player(unsigned char index)
{
    Unit *unit = &units[index];
    return index != 0 && unit->carrier == 0 && unit->family == UNIT_ITEM;
}

// a ROOM_NONE is only a free place here, and doesn't end the list
static inline bool room_list_has(const unsigned char *list, unsigned char index)
{
    for (int i = 0; i < ROOMS; i++) {
        if (list[i] != ROOM_NONE && index == list[i]) {
            return true;
        }
    }
    return false;
}

// set *offset to the move that brings point onto the box from 0 to the size: 0
// along each axis it already lies within. it returns whether the point is
// inside
static inline bool offset_into_box(Vector *offset, const Vector *point,
                                   float size_x, float size_y, float size_z)
{
    bool inside = true;
    offset->x = 0.0F;
    offset->y = 0.0F;
    offset->z = 0.0F;
    offset->w = 1.0F;
    if (point->x > size_x) {
        offset->x = size_x - point->x;
        inside = false;
    } else if (point->x < 0.0F) {
        offset->x = 0.0F - point->x;
        inside = false;
    }
    if (point->y > size_y) {
        offset->y = size_y - point->y;
        inside = false;
    } else if (point->y < 0.0F) {
        offset->y = 0.0F - point->y;
        inside = false;
    }
    if (point->z > size_z) {
        offset->z = size_z - point->z;
        inside = false;
    } else if (point->z < 0.0F) {
        offset->z = 0.0F - point->z;
        inside = false;
    }
    return inside;
}

void map_space_reset(void)
{
    reach_room = ROOM_NONE;
    camera_area = CAMERA_AREA_RESET;
    unread_9464c0 = 0xff;
    music_area = MUSIC_AREA_NONE;
    music_region = MUSIC_REGION_ASK;
    for (int i = 0; i < VOLUMES; i++) {
        volumes[i].kind = VOLUME_FREE;
    }
    for (int i = 0; i < STREAM_AREAS; i++) {
        stage_areas[i].count = 0;
    }
    for (int i = 0; i < STREAM_AREAS; i++) {
        neighbour_areas[i].count = 0;
    }
    for (int i = 0; i < LINK_BOXES; i++) {
        preload_boxes[i].key = MAP_NONE;
    }
    for (int i = 0; i < LINK_BOXES; i++) {
        exit_boxes[i].key = MAP_NONE;
    }
    for (int i = 0; i < ROOMS; i++) {
        room_stages[i] = STAGE_ID_NONE;
        reach_override[i] = ROOM_NONE;
        active_rooms[i] = ROOMS;
        Room *room = &rooms[i];
        room->loaded = 0;
        room->state = ROOM_OUT_OF_REACH;
        room->free = ROOM_FREE;
        point_set(&room->bounds.corner, 0.0F, 0.0F, 0.0F);
        point_set(&room->bounds.size, 0.0F, 0.0F, 0.0F);
        room->stage = STAGE_ID_NONE;
        room->other_room = ROOM_NONE;
        memset(room->pieces, 0xff, sizeof(room->pieces));
        memset(room->objects, UNIT_NONE, sizeof(room->objects));
        memset(room->neighbours, ROOM_NONE, sizeof(room->neighbours));
    }
    player_room_stage = STAGE_ID_NONE;
    player_volume = VOLUME_NONE;
    player_room = ROOM_NONE;
    point_set(&player_position, 0.0F, 0.0F, 0.0F);
    placed_meshes_collect_objects();
    placed_meshes_collect_pieces();
}

void volumes_load(const unsigned int *commands)
{
    const unsigned int *command = commands;
    Volume *volume = 0;
    int index = -1;
    while (*command != VOLUME_COMMAND_END) {
        switch (*command++) {
        case VOLUME_COMMAND_NEXT: {
            float x = *(const float *)command++;
            float y = *(const float *)command++;
            float z = *(const float *)command++;
            float size_x = *(const float *)command++;
            float size_y = *(const float *)command++;
            float size_z = *(const float *)command++;
            float about_x = *(const float *)command++;
            float about_y = *(const float *)command++;
            float about_z = *(const float *)command++;
            index++;
            volume = &volumes[index];
            volume->kind = VOLUME_PLAIN;
            vector_set_xyz(&volume->position, x, y, z);
            vector_set_xyz(&volume->size, size_x, size_y, size_z);
            volume->angles.x = about_x;
            volume->angles.y = about_y;
            volume->angles.z = about_z;
            volume->angles.w = 0.0F;
            matrix_push(&map_frames[map_frame_current].to_world);
            matrix_current_transform_point_in_place(&volume->position.x);
            matrix_stack_pop();
            matrix_push_base_inline();
            Vector up = {0.0F, 1.0F, 0.0F, 1.0F};
            matrix_copy_rotation_inline(
                matrix_current.m, map_frames[map_frame_current].to_world.m);
            matrix_rotate_y(angle_from_degrees_by_reciprocal(about_y));
            matrix_rotate_x(angle_from_degrees_by_reciprocal(about_x));
            matrix_rotate_z(angle_from_degrees_by_reciprocal(about_z));
            matrix_transform_direction_from_to(&matrix_current, &up.x,
                                               &volume->up.x);
            matrix_copy_inline(&volume->rotation, &matrix_current);
            matrix_invert_rigid();
            matrix_copy_inline(&volume->inverse, &matrix_current);
            matrix_stack_pop();
            break;
        }
        case VOLUME_COMMAND_KIND: {
            unsigned char kind = (unsigned char)*command++;
            volume->kind = kind;
            break;
        }
        case VOLUME_COMMAND_CHAPTER_KIND: {
            unsigned char in_chapter = (unsigned char)*command++;
            unsigned char kind = (unsigned char)*command++;
            if (in_chapter == chapter) {
                volume->kind = kind;
            }
            break;
        }
        }
    }
}

void stream_areas_load(const unsigned int *commands)
{
    const unsigned int *command = commands;
    StreamArea *neighbour_area = 0;
    StreamArea *stage_area = 0;
    LinkBox *exit_box = 0;
    LinkBox *preload_box = 0;
    int neighbour_index = -1;
    int stage_index = -1;
    int exit_index = -1;
    int preload_index = -1;
    while (*command != SPACE_COMMAND_END) {
        switch (*command++) {
        case SPACE_COMMAND_NEIGHBOUR_AREA: {
            float x = *(const float *)command++;
            float y = *(const float *)command++;
            float z = *(const float *)command++;
            float size_x = *(const float *)command++;
            float size_y = *(const float *)command++;
            float size_z = *(const float *)command++;
            float about_x = *(const float *)command++;
            float about_y = *(const float *)command++;
            float about_z = *(const float *)command++;
            neighbour_index++;
            neighbour_area = &neighbour_areas[neighbour_index];
            vector_set_xyz(&neighbour_area->extent.corner, x, y, z);
            vector_set_xyz(&neighbour_area->extent.size, size_x, size_y,
                           size_z);
            neighbour_area->angles.x = about_x;
            neighbour_area->angles.y = about_y;
            neighbour_area->angles.z = about_z;
            neighbour_area->angles.w = 0.0F;
            matrix_push(&map_frames[map_frame_current].to_world);
            matrix_current_transform_point_in_place(
                &neighbour_area->extent.corner.x);
            matrix_pop(1);
            matrix_push_base();
            matrix_copy_rotation(matrix_current.m,
                                 map_frames[map_frame_current].to_world.m);
            matrix_rotate_y(angle_from_degrees_by_reciprocal(about_y));
            matrix_rotate_x(angle_from_degrees_by_reciprocal(about_x));
            matrix_rotate_z(angle_from_degrees_by_reciprocal(about_z));
            matrix_copy_inline(&neighbour_area->rotation, &matrix_current);
            matrix_invert_rigid();
            matrix_copy_inline(&neighbour_area->inverse, &matrix_current);
            matrix_pop(1);
            break;
        }
        case SPACE_COMMAND_AREA_STAGE: {
            unsigned short stage = (unsigned short)*command++;
            area_stage_add(neighbour_area, stage, MAP_NONE, 0);
            break;
        }
        case SPACE_COMMAND_AREA_LINKED_STAGE: {
            unsigned short key = (unsigned short)*command++;
            unsigned short stage = (unsigned short)*command++;
            unsigned short map = MAP_NONE;
            unsigned char list = chapter;
            while (data_link_find(list, &map, 0, 0, key) &&
                   map == LINK_NEXT_CHAPTER && ++list < CHAPTERS) {
            }
            if (map < MAP_NONE) {
                area_stage_add(neighbour_area, stage, map, 0);
            }
            break;
        }
        case SPACE_COMMAND_AREA_WAITED_STAGE: {
            unsigned short key = (unsigned short)*command++;
            unsigned short stage = (unsigned short)*command++;
            unsigned short map = MAP_NONE;
            unsigned char list = chapter;
            while (data_link_find(list, &map, 0, 0, key) &&
                   map == LINK_NEXT_CHAPTER && ++list < CHAPTERS) {
            }
            if (map < MAP_NONE) {
                area_stage_add(neighbour_area, stage, map, AREA_STAGE_WAITED);
            }
            break;
        }
        case SPACE_COMMAND_AREA_NEXT_CHAPTER_STAGE: {
            unsigned short stage = (unsigned short)*command++;
            area_stage_add(neighbour_area, stage, LINK_NEXT_CHAPTER, 0);
            break;
        }
        case SPACE_COMMAND_STAGE_AREA: {
            float x = *(const float *)command++;
            float y = *(const float *)command++;
            float z = *(const float *)command++;
            float size_x = *(const float *)command++;
            float size_y = *(const float *)command++;
            float size_z = *(const float *)command++;
            float about_x = *(const float *)command++;
            float about_y = *(const float *)command++;
            float about_z = *(const float *)command++;
            stage_index++;
            stage_area = &stage_areas[stage_index];
            vector_set_xyz(&stage_area->extent.corner, x, y, z);
            vector_set_xyz(&stage_area->extent.size, size_x, size_y, size_z);
            stage_area->angles.x = about_x;
            stage_area->angles.y = about_y;
            stage_area->angles.z = about_z;
            stage_area->angles.w = 0.0F;
            matrix_push(&map_frames[map_frame_current].to_world);
            matrix_current_transform_point_in_place(
                &stage_area->extent.corner.x);
            matrix_pop(1);
            matrix_push_base();
            matrix_copy_rotation(matrix_current.m,
                                 map_frames[map_frame_current].to_world.m);
            matrix_rotate_y(angle_from_degrees_by_reciprocal(about_y));
            matrix_rotate_x(angle_from_degrees_by_reciprocal(about_x));
            matrix_rotate_z(angle_from_degrees_by_reciprocal(about_z));
            matrix_copy_inline(&stage_area->rotation, &matrix_current);
            matrix_invert_rigid();
            matrix_copy_inline(&stage_area->inverse, &matrix_current);
            matrix_pop(1);
            break;
        }
        case SPACE_COMMAND_STAGE_AREA_STAGE: {
            unsigned short stage = (unsigned short)*command++;
            stage_area->stages[stage_area->count] = stage;
            stage_area->count++;
            break;
        }
        case SPACE_COMMAND_PRELOAD_BOX: {
            float x = *(const float *)command++;
            float y = *(const float *)command++;
            float z = *(const float *)command++;
            float size_x = *(const float *)command++;
            float size_y = *(const float *)command++;
            float size_z = *(const float *)command++;
            float about_x = *(const float *)command++;
            float about_y = *(const float *)command++;
            float about_z = *(const float *)command++;
            preload_index++;
            preload_box = &preload_boxes[preload_index];
            vector_set_xyz(&preload_box->extent.corner, x, y, z);
            vector_set_xyz(&preload_box->extent.size, size_x, size_y, size_z);
            preload_box->angles.x = about_x;
            preload_box->angles.y = about_y;
            preload_box->angles.z = about_z;
            preload_box->angles.w = 0.0F;
            matrix_push(&map_frames[map_frame_current].to_world);
            matrix_current_transform_point_in_place(
                &preload_box->extent.corner.x);
            matrix_pop(1);
            matrix_push_base();
            matrix_copy_rotation(matrix_current.m,
                                 map_frames[map_frame_current].to_world.m);
            matrix_rotate_y(angle_from_degrees_by_reciprocal(about_y));
            matrix_rotate_x(angle_from_degrees_by_reciprocal(about_x));
            matrix_rotate_z(angle_from_degrees_by_reciprocal(about_z));
            matrix_copy_inline(&preload_box->rotation, &matrix_current);
            matrix_invert_rigid();
            matrix_copy_inline(&preload_box->inverse, &matrix_current);
            matrix_pop(1);
            break;
        }
        case SPACE_COMMAND_PRELOAD_BOX_KEY: {
            unsigned short key = (unsigned short)*command++;
            preload_box->key = key;
            break;
        }
        case SPACE_COMMAND_EXIT_BOX: {
            float x = *(const float *)command++;
            float y = *(const float *)command++;
            float z = *(const float *)command++;
            float size_x = *(const float *)command++;
            float size_y = *(const float *)command++;
            float size_z = *(const float *)command++;
            float about_x = *(const float *)command++;
            float about_y = *(const float *)command++;
            float about_z = *(const float *)command++;
            exit_index++;
            exit_box = &exit_boxes[exit_index];
            vector_set_xyz(&exit_box->extent.corner, x, y, z);
            vector_set_xyz(&exit_box->extent.size, size_x, size_y, size_z);
            exit_box->angles.x = about_x;
            exit_box->angles.y = about_y;
            exit_box->angles.z = about_z;
            exit_box->angles.w = 0.0F;
            matrix_push(&map_frames[map_frame_current].to_world);
            matrix_current_transform_point_in_place(&exit_box->extent.corner.x);
            matrix_pop(1);
            matrix_push_base();
            matrix_copy_rotation(matrix_current.m,
                                 map_frames[map_frame_current].to_world.m);
            matrix_rotate_y(angle_from_degrees_by_reciprocal(about_y));
            matrix_rotate_x(angle_from_degrees_by_reciprocal(about_x));
            matrix_rotate_z(angle_from_degrees_by_reciprocal(about_z));
            matrix_copy_inline(&exit_box->rotation, &matrix_current);
            matrix_invert_rigid();
            matrix_copy_inline(&exit_box->inverse, &matrix_current);
            matrix_pop(1);
            break;
        }
        case SPACE_COMMAND_EXIT_BOX_KEY: {
            unsigned short key = (unsigned short)*command++;
            exit_box->key = key;
            break;
        }
        }
    }
    for (int i = 0; i < STREAM_AREAS; i++) {
        StreamArea *area = &neighbour_areas[i];
        if (!area->count) {
            continue;
        }
        StreamArea unsorted = *area;
        area->count = 0;
        for (int k = 0; k < AREA_STAGES; k++) {
            area->stages[k] = STAGE_ID_NONE;
            area->maps[k] = MAP_NONE;
        }
        // sort the area's stages: first the current map's, then the other
        // maps', then those play waits for, and last the next chapter's
        for (int k = 0; k < unsorted.count; k++) {
            if (unsorted.stages[k] < STAGE_ID_NONE &&
                unsorted.flags[k] != AREA_STAGE_WAITED &&
                unsorted.maps[k] == MAP_NONE) {
                area_stage_add(area, unsorted.stages[k], MAP_NONE,
                               unsorted.flags[k]);
                unsorted.stages[k] = STAGE_ID_NONE;
                unsorted.maps[k] = MAP_NONE;
                unsorted.flags[k] = 0;
            }
        }
        for (int k = 0; k < unsorted.count; k++) {
            if (unsorted.stages[k] < STAGE_ID_NONE &&
                unsorted.flags[k] != AREA_STAGE_WAITED &&
                unsorted.maps[k] != LINK_NEXT_CHAPTER) {
                area_stage_add(area, unsorted.stages[k], unsorted.maps[k],
                               unsorted.flags[k]);
                unsorted.stages[k] = STAGE_ID_NONE;
                unsorted.maps[k] = MAP_NONE;
                unsorted.flags[k] = 0;
            }
        }
        for (int k = 0; k < unsorted.count; k++) {
            if (unsorted.stages[k] < STAGE_ID_NONE &&
                unsorted.flags[k] == AREA_STAGE_WAITED) {
                area_stage_add(area, unsorted.stages[k], unsorted.maps[k],
                               AREA_STAGE_WAITED);
                unsorted.stages[k] = STAGE_ID_NONE;
                unsorted.maps[k] = MAP_NONE;
                unsorted.flags[k] = 0;
            }
        }
        for (int k = 0; k < unsorted.count; k++) {
            if (unsorted.stages[k] < STAGE_ID_NONE) {
                area_stage_add(area, unsorted.stages[k], unsorted.maps[k],
                               unsorted.flags[k]);
                unsorted.stages[k] = STAGE_ID_NONE;
                unsorted.maps[k] = MAP_NONE;
                unsorted.flags[k] = 0;
            }
        }
    }
}

bool stage_rooms_take(unsigned short stage, const void *lists)
{
    if (stage >= STAGE_ID_NONE) {
        return false;
    }
    unsigned char index;
    for (index = 0; index < STAGES; index++) {
        if (stage == stages[index].id) {
            break;
        }
    }
    if (index >= STAGES) {
        return false;
    }
    if (!stages[index].used) {
        return false;
    }
    for (unsigned short i = 0; i < ROOMS; i++) {
        if (rooms[i].free != ROOM_FREE && stage == room_stage(i) &&
            stage != rooms[i].stage) {
            rooms[i].loaded = 0;
            rooms[i].state = ROOM_OUT_OF_REACH;
            rooms[i].free = ROOM_FREE;
        }
    }
    const Stage *taker = &stages[index];
    unsigned short count = taker->count;
    for (unsigned short i = 0; i < count; i++) {
        if (taker->pieces[i].used) {
            // @bug memory: pieces before the first SPACE_COMMAND_ROOM have no
            // room. writing stage, other_room and free in rooms[ROOM_NONE]
            // overruns the array
            Room *room = &rooms[taker->pieces[i].room];
            room->stage = taker->id;
            room->other_room = taker->pieces[i].other_room;
            room->free = ROOM_HELD;
        }
    }
    for (unsigned short k = 0; k < ROOMS; k++) {
        Room *room = &rooms[k];
        if (taker->id != room->stage || room->loaded) {
            continue;
        }
        AxisBox *bounds;
        if (room->other_room != ROOM_NONE) {
            MapFile *other =
                (MapFile *)
                    loaded_files[LOADED_MAP_FILES + (map_frame_current ^ 1)]
                        .data;
            bounds = map_file_room_bounds(other, room->other_room);
        } else {
            bounds = map_file_room_bounds(map_file, k);
        }
        floats3_copy(&room->bounds.corner.x, &bounds->corner.x);
        room->bounds.corner.w = bounds->corner.w;
        floats3_copy(&room->bounds.size.x, &bounds->size.x);
        room->bounds.size.w = bounds->size.w;
        unsigned short *pieces = room->pieces;
        for (unsigned short e = 0; e < count; e++) {
            if (taker->pieces[e].used && k == taker->pieces[e].room) {
                *pieces++ = e;
            }
        }
        // the room's neighbours are the k-th list
        const unsigned char *list = (const unsigned char *)lists;
        for (unsigned short n = 0; n < k; n++) {
            while (*list != ROOM_NONE) {
                list++;
            }
            list++;
        }
        unsigned short m = 0;
        while (*list != ROOM_NONE) {
            room->neighbours[m++] = *list++;
        }
        // @bug logic: m advances by two. every other neighbour slot can
        // retain links added by action_room_link before the room was freed
        for (; m < ROOMS; m += 2) {
            room->neighbours[m] = ROOM_NONE;
        }
        room->loaded = 1;
    }
    return true;
}

#define ASSIGN_PLAYER 1
#define ASSIGN_OTHER_UNITS 0

void rooms_update(unsigned char hold_camera_and_music)
{
    map_updating = 1;
    units_rooms_assign(ASSIGN_PLAYER);
    camera_room_find();
    player_room_stage = units[0].stage;
    player_volume = units[0].volume;
    player_room = units[0].room;
    vector_copy(&player_position, &units[0].positions[0]);
    memset(reach_changes, 0, sizeof(reach_changes));
    rooms_reach_update(hold_camera_and_music);
    units_volume_find();
    units_rooms_assign(ASSIGN_OTHER_UNITS);
    units_room_rebind();
    characters_solid_update();
    map_updating = 0;
}

void units_volume_find(void)
{
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit->family != UNIT_NO_FAMILY) {
            unit->volume = VOLUME_NONE;
            Volume *volume = volumes;
            for (int j = 0; volume->kind != VOLUME_FREE; j++, volume++) {
                if (volume_contains(unit->position, volume, 0, 0, 0)) {
                    unit->volume = j;
                    break;
                }
            }
        }
    }
}

// the bits of a room's score. a unit moves to the room that scores highest
#define SCORE_NEIGHBOUR 1 // a neighbour of the unit's room
#define SCORE_PLACED 2

void units_rooms_assign(unsigned char player_only)
{
    unsigned short player_stage = STAGE_ID_NONE;
    int first;
    int end;
    if (player_only) {
        first = 0;
        end = 1;
        player_stage = units[0].stage;
    } else {
        first = 1;
        end = UNITS;
    }
    for (int i = first; i < end; i++) {
        Unit *unit = &units[i];
        if (unit->family == UNIT_NO_FAMILY) {
            continue;
        }
        if (unit->carrier != UNIT_NONE &&
            units[unit->carrier].family != UNIT_NO_FAMILY) {
            continue;
        }
        if (unit->room == ROOM_NONE) {
            // try the rooms outward from the player's, which is first
            int up = 0;
            int step = 0;
            unsigned char passed = 0;
            int index = player_room == ROOM_NONE ? 0 : player_room;
            for (;;) {
                if (up) {
                    index += step;
                } else {
                    index -= step;
                }
                up ^= 1;
                step++;
                Room *room = &rooms[index];
                if (passed == PASSED_BOTH) {
                    break;
                }
                if (index < 0) {
                    passed |= PASSED_LOW;
                    continue;
                }
                if (index >= ROOMS) {
                    passed |= PASSED_HIGH;
                    continue;
                }
                if (room->loaded && room->free != ROOM_FREE &&
                    room_contains_unit(unit, room)) {
                    unit->stage = room_stage(index);
                    unit->room = index;
                    break;
                }
            }
        } else {
            unsigned char own = unit->room;
            int index = own;
            Room *room = &rooms[index];
            bool still_in = false;
            unsigned char best = ROOM_NONE;
            unsigned short best_stage = STAGE_ID_NONE;
            if (room->loaded) {
                bool in = room_contains_unit(unit, room);
                if (in == 1 && room->state != ROOM_PLACED) {
                    still_in = in;
                } else {
                    // @hack redundant: a barrier that orders nothing
                    _ReadWriteBarrier();
                    if (in) {
                        continue;
                    }
                }
            }
            // try the others outward from the unit's own
            int best_score = -1;
            int up = 0;
            int step = 1;
            unsigned char passed = 0;
            unsigned char *neighbours = rooms[own].neighbours;
            for (;;) {
                int score = 0;
                if (up) {
                    index += step;
                } else {
                    index -= step;
                }
                up ^= 1;
                step++;
                if (passed == PASSED_BOTH) {
                    break;
                }
                if (index < 0) {
                    passed |= PASSED_LOW;
                    continue;
                }
                if (index >= ROOMS) {
                    passed |= PASSED_HIGH;
                    continue;
                }
                Room *other = &rooms[index];
                for (int k = 0; k < ROOMS; k++) {
                    if (neighbours[k] == ROOM_NONE) {
                        break;
                    }
                    if (index == neighbours[k]) {
                        score = SCORE_NEIGHBOUR;
                        break;
                    }
                }
                if (other->state == ROOM_PLACED) {
                    score |= SCORE_PLACED;
                }
                if (best_score < score && other->free != ROOM_FREE &&
                    room_contains_unit(unit, other)) {
                    best_stage = room_stage(index);
                    best = index;
                    best_score = score;
                }
            }
            // an item attached to an inactive player can move only to a placed
            // room or a neighbour. otherwise it loses its room assignment
            if ((best_score > 0 || !item_hangs_from_player(i)) &&
                best != ROOM_NONE) {
                if (still_in) {
                    if (rooms[best].state == ROOM_PLACED) {
                        unit->stage = best_stage;
                        unit->room = best;
                    }
                } else {
                    unit->stage = best_stage;
                    unit->room = best;
                }
            } else if (item_hangs_from_player(i)) {
                unit->stage = STAGE_ID_NONE;
                unit->room = ROOM_NONE;
            }
        }
    }
    if (!player_only) {
        for (int i = first; i < end; i++) {
            Unit *unit = &units[i];
            if (unit->family != UNIT_NO_FAMILY && unit->carrier != UNIT_NONE &&
                units[unit->carrier].family != UNIT_NO_FAMILY) {
                unit->stage = units[unit->carrier].stage;
                unit->room = units[unit->carrier].room;
            }
        }
    }
    unsigned char counts[ROOMS] = {0};
    for (int i = first; i < end; i++) {
        Unit *unit = &units[i];
        if (unit->family == UNIT_OBJECT) {
            unsigned char index = unit->room;
            // @bug memory: a roomless object reads past rooms at ROOM_NONE.
            // if the loaded byte there is set, this also writes past rooms
            // and increments counts[ROOM_NONE]
            if (rooms[index].loaded) {
                rooms[index].objects[counts[index]++] = i;
                rooms[index].objects[counts[index]] = UNIT_NONE;
            }
        }
    }
    if (player_only && player_stage != units[0].stage) {
        color_list_read(map_sections[MAP_SECTION_COLOURS], units[0].stage);
    }
}

void camera_room_find(void)
{
    camera_volume = VOLUME_NONE;
    Volume *volume = volumes;
    for (int i = 0; volume->kind != VOLUME_FREE; i++, volume++) {
        if (volume_contains(&camera.position.x, volume, 0, 0, 0)) {
            camera_volume = i;
            break;
        }
    }
    if (camera_room == ROOM_NONE) {
        for (int i = 0; i < ROOMS; i++) {
            Room *room = &rooms[i];
            if (room->loaded && room_contains(&camera.target.x, room)) {
                camera_room_set(i);
                return;
            }
        }
        return;
    }
    int index = camera_room;
    Room *room = &rooms[index];
    int up = 0;
    int step = 1;
    if (room_contains(&camera.target.x, room) && room->loaded) {
        return;
    }
    // try the others outward from the camera's own
    unsigned char passed = 0;
    for (;;) {
        if (up) {
            index += step;
        } else {
            index -= step;
        }
        up ^= 1;
        step++;
        if (passed == PASSED_BOTH) {
            return;
        }
        if (index < 0) {
            passed |= PASSED_LOW;
            continue;
        }
        if (index >= ROOMS) {
            passed |= PASSED_HIGH;
            continue;
        }
        if (rooms[index].free == ROOM_FREE) {
            continue;
        }
        if (room_contains(&camera.target.x, &rooms[index])) {
            camera_room_set(index);
            return;
        }
    }
}

bool room_contains(const float *point, Room *room)
{
    Vector local;
    local.x = point[0];
    local.y = point[1];
    local.z = point[2];
    local.w = 1.0F;
    if (room->other_room != ROOM_NONE) {
        matrix_push(&map_frames[map_frame_current ^ 1].from_world);
        matrix_current_transform_point_in_place(&local.x);
    } else {
        matrix_push(&map_frames[map_frame_current].from_world);
        matrix_current_transform_point_in_place(&local.x);
    }
    matrix_pop(1);
    if (0.0F == room->bounds.size.x && 0.0F == room->bounds.size.y &&
        0.0F == room->bounds.size.z) {
        return false;
    }
    if (local.x > room->bounds.corner.x + room->bounds.size.x ||
        local.x < room->bounds.corner.x ||
        local.y > room->bounds.corner.y + room->bounds.size.y ||
        local.y < room->bounds.corner.y ||
        local.z > room->bounds.corner.z + room->bounds.size.z ||
        local.z < room->bounds.corner.z) {
        return false;
    }
    return true;
}

#define ROOM_UNIT_POINTS 32

bool room_contains_unit(Unit *unit, Room *room)
{
    Vector points[ROOM_UNIT_POINTS];
    if (0.0F == room->bounds.size.x && 0.0F == room->bounds.size.y &&
        0.0F == room->bounds.size.z) {
        return false;
    }
    if (room_contains(unit->position, room)) {
        return true;
    }
    int count = unit_mark_points(CONTACT_LIST_SETTLE, unit, ROOM_UNIT_POINTS,
                                 points, 0);
    bool found;
    // @hack redundant: a test of 0 < count, which the loop's test makes
    if (0 < count) {
        // @bug logic: filling the point list forces a match even if every
        // point lies outside the room
        if (count >= ROOM_UNIT_POINTS) {
            return true;
        }
        found = false;
        for (int i = 0; i < count; i++) {
            if (room_contains(&points[i].x, room)) {
                found = true;
            }
        }
    } else {
        found = false;
    }
    if (!found) {
        return false;
    }
    return true;
}

// test a world point against the volume. on a hit, fill the requested vectors
// to the far faces as in volumes_kind_at
bool volume_contains(const float *point, Volume *volume, Vector *x, Vector *y,
                     Vector *z)
{
    if (volume->kind >= VOLUME_KINDS) {
        return false;
    }
    float size_x = volume->size.x;
    float size_y = volume->size.y;
    float size_z = volume->size.z;
    Vector local;
    local.x = point[0] - volume->position.x;
    local.y = point[1] - volume->position.y;
    local.z = point[2] - volume->position.z;
    local.w = 1.0F;
    direction_transform(&local.x, &local.x, &volume->inverse);
    // @hack link: each size passes through a conditional of a double. using the
    // size directly changes the code of five of the callers of volumes_kind_at:
    // current_water_below_find, unit_splashes_step, unit_wake_ripples,
    // effect_ground_impact_water_start and effect_ground_burst_water_start
    float limit_x = (float)(true ? size_x : 0.0);
    if (local.x > limit_x || local.x < 0.0F) {
        return false;
    }
    float limit_y = (float)(true ? size_y : 0.0);
    if (local.y > limit_y || local.y < 0.0F) {
        return false;
    }
    float limit_z = (float)(true ? size_z : 0.0);
    if (local.z > limit_z || local.z < 0.0F) {
        return false;
    }
    float rest[3];
    rest[0] = limit_x - local.x;
    rest[1] = limit_y - local.y;
    rest[2] = limit_z - local.z;
    if (x) {
        vector_scale(x, &volume->axes[0], rest[0]);
    }
    if (y) {
        vector_scale(y, &volume->axes[1], rest[1]);
    }
    if (z) {
        vector_scale(z, &volume->axes[2], rest[2]);
    }
    return true;
}

void rooms_reach_update(unsigned char hold_camera_and_music)
{
    unsigned char current = player_room;
    if (player_room == ROOM_NONE) {
        return;
    }
    if (!hold_camera_and_music) {
        camera_areas_run();
        camera_area_request_step();
        music_regions_step();
        camera_areas_paused_before = camera_areas_paused;
        music_held_before = music_held;
    }
    const unsigned char *reach = rooms[current].neighbours;
    for (int i = 0; i < ROOMS; i++) {
        if (reach_override[i] != ROOM_NONE) {
            reach = reach_override;
            break;
        }
    }
    unsigned char reached[ROOMS];
    for (int i = 0; i < ROOMS; i++) {
        reached[i] = 0;
        if (rooms[i].free != ROOM_FREE && rooms[i].loaded &&
            room_list_has(reach, i)) {
            reached[i] = 1;
        }
    }
    for (int i = 0; i < ROOMS; i++) {
        if (!reached[i]) {
            if (rooms[i].state != ROOM_OUT_OF_REACH) {
                reach_changes[i] = ROOM_LEFT_REACH;
            }
            rooms[i].state = ROOM_OUT_OF_REACH;
            room_pieces_hide(i);
        }
    }
    for (int i = 0; i < ROOMS; i++) {
        if (reached[i] == 1) {
            rooms[i].state =
                room_placements_run(i) ? ROOM_WAITING : ROOM_PLACED;
            reach_changes[i] = ROOM_REACHED;
        }
    }
    reach_room = current;
}

void characters_solid_update(void)
{
    for (int i = 1; i < UNITS; i++) {
        if (units[i].family == UNIT_CHARACTER) {
            CharacterInfo *info = &character_infos[units[i].record];
            if (info->solid) {
                if (unit_program_idle(i)) {
                    info->solid = 0;
                }
            } else if (info->struck_by[0].unit != UNIT_NONE ||
                       !unit_program_idle(i)) {
                info->solid = 1;
            }
        }
    }
}

void units_room_rebind(void)
{
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (i == 0) {
            continue;
        }
        if (unit->carrier == 0) {
            continue;
        }
        if (unit->family == UNIT_ITEM) {
            Item *item = item_for(unit->kind);
            if (item && !item->room_rebind) {
                continue;
            }
        }
        if (unit->room == ROOM_NONE) {
            unit_remove_out_of_reach(i, unit);
            continue;
        }
        if (rooms[unit->room].state != ROOM_OUT_OF_REACH) {
            continue;
        }
        unsigned short stage;
        unsigned char index;
        if (rooms_find_unit_files(unit, &stage, &index)) {
            if (stage == unit->stage) {
                // @hack redundant: unit->stage set to the stage it holds
                unit->stage = stage;
                unit->room = index;
                continue;
            }
            template_unit = *unit;
            template_unit.stage = stage;
            template_unit.room = index;
            template_unit.start_move = unit->move;
            if (unit->family == UNIT_CHARACTER) {
                template_info = character_infos[unit->record];
            } else if (unit->family == UNIT_OBJECT) {
                template_object_info = object_infos[unit->record];
            } else if (unit->family == UNIT_ITEM) {
                template_item_info = item_infos[unit->record];
            }
            unit_rebuild(i, unit);
        } else {
            unit_remove_out_of_reach(i, unit);
        }
    }
}

char rooms_find_containing(unsigned char state, const float *point)
{
    for (int i = 0; i < ROOMS; i++) {
        Room *room = &rooms[i];
        if (room->free != ROOM_FREE && room->loaded && state <= room->state &&
            room_contains(point, room)) {
            return i;
        }
    }
    return -1;
}

void room_stage_ids_load(const unsigned int *commands)
{
    // @hack redundant: found's initializer, which nothing reads
    unsigned short found[ROOMS] = {0xff};
    // the lowest signed command code wins per room. ties keep the first.
    // slot 0 starts at SPACE_COMMAND_END, the rest at zero. piece codes
    // compare below both initial values
    int lowest[ROOMS] = {(int)SPACE_COMMAND_END};
    // @bug memory: index is ROOM_NONE until the first SPACE_COMMAND_ROOM. a
    // command that names a stage before it reads lowest[ROOM_NONE], and may
    // write that and room_stages[ROOM_NONE], past the tables
    int index = ROOM_NONE;
    int next = 0;
    room_stage_count = 0;
    const unsigned int *command = commands;
    while (*command != SPACE_COMMAND_END) {
        int code = *command++;
        switch (code) {
        case SPACE_COMMAND_ROOM:
            index = next++;
            break;
        case SPACE_COMMAND_PIECE:
        case SPACE_COMMAND_ROOM_STAND_IN_PIECE:
        case SPACE_COMMAND_KEPT_PIECE: {
            unsigned short stage = (unsigned short)*command++;
            unsigned char count = room_stage_count;
            int i;
            for (i = 0; i < count; i++) {
                if (stage == found[i]) {
                    break;
                }
            }
            if (i >= count) {
                found[count] = stage;
                room_stage_count++;
            }
            if (code < lowest[index]) {
                room_stages[index] = stage;
                lowest[index] = code;
            }
            break;
        }
        case SPACE_COMMAND_LINKED_PIECES: {
            unsigned short key = (unsigned short)*command;
            command += 2;
            unsigned short map = MAP_NONE;
            unsigned short linked = STAGE_ID_NONE;
            unsigned char list = chapter;
            while (data_link_find(list, &map, &linked, 0, key) &&
                   map == LINK_NEXT_CHAPTER && ++list < CHAPTERS) {
            }
            if (map == MAP_NONE) {
                break;
            }
            unsigned short stage = linked;
            unsigned char count = room_stage_count;
            int i;
            for (i = 0; i < count; i++) {
                if (stage == found[i]) {
                    break;
                }
            }
            if (i >= count) {
                found[count] = stage;
                room_stage_count++;
            }
            if (code < lowest[index]) {
                room_stages[index] = stage;
                lowest[index] = code;
            }
            break;
        }
        }
    }
}

unsigned char volumes_kind_at(const float *point, Vector *up, Vector *x,
                              Vector *y, Vector *z)
{
    unsigned char kind = VOLUME_PLAIN;
    for (Volume *volume = volumes; volume->kind != VOLUME_FREE; volume++) {
        if (volume_contains(point, volume, x, y, z)) {
            kind = volume->kind;
            // @hack link: if (up) changes the generated code for
            // boff_emitters_step and map_switch_run
            if (0 != up) {
                vector_copy(up, &volume->up);
            }
            break;
        }
    }
    return kind;
}

// scale the displacement from the outside endpoint to the nearest box face
// before computing hit and outer
#define CROSS_PULL 1.1F

bool volume_segment_cross(unsigned char index, const Vector *from,
                          const Vector *to, Vector *hit, Vector *outer,
                          Vector *normal)
{
    // @bug memory: an index of VOLUMES passes the test, and the volume is
    // read past the table
    if (index > VOLUMES) {
        return false;
    }
    Volume *volume = &volumes[index];
    if (volume->kind >= VOLUME_KINDS) {
        return false;
    }
    float size_x = volume->size.x;
    float size_y = volume->size.y;
    float size_z = volume->size.z;
    // transform both endpoints to local coordinates. the volume spans 0 to size
    // along each axis
    Vector b;
    {
        Vector a;
        vector_subtract(&a, from, &volume->position);
        a.w = 1.0F;
        vector_subtract(&b, to, &volume->position);
        b.w = 1.0F;
        matrix_push(&volume->inverse);
        matrix_current_transform_point_in_place(&a.x);
        matrix_current_transform_point_in_place(&b.x);
        matrix_pop(1);
        {
            Vector a_pull;
            Vector b_pull;
            bool a_inside = true;
            a_pull.x = 0.0F;
            a_pull.y = 0.0F;
            a_pull.z = 0.0F;
            a_pull.w = 1.0F;
            float limit_x = (size_x * 1.0F);
            if (a.x > limit_x) {
                a_pull.x = limit_x - a.x;
                a_inside = false;
            } else if (a.x < 0.0F) {
                a_pull.x = 0.0F - a.x;
                a_inside = false;
            }
            float limit_y = (size_y * 1.0F);
            if (a.y > limit_y) {
                a_pull.y = limit_y - a.y;
                a_inside = false;
            } else if (a.y < 0.0F) {
                a_pull.y = 0.0F - a.y;
                a_inside = false;
            }
            float limit_z = (size_z * 1.0F);
            if (a.z > limit_z) {
                a_pull.z = limit_z - a.z;
                a_inside = false;
            } else if (a.z < 0.0F) {
                a_pull.z = 0.0F - a.z;
                a_inside = false;
            }
            bool b_inside =
                offset_into_box(&b_pull, &b, limit_x, limit_y, limit_z);
            if (a_inside == b_inside) {
                return false;
            }
            // start is the outside end, and pull moves it onto the volume
            Vector pull;
            Vector start;
            Vector end;
            if (!a_inside) {
                vector_copy(&pull, &a_pull);
                vector_copy(&start, &a);
                vector_copy(&end, &b);
            } else {
                vector_copy(&pull, &b_pull);
                vector_copy(&start, &b);
                vector_copy(&end, &a);
            }
            Vector along;
            vector_subtract(&along, &end, &start);
            vector_scale(&pull, &pull, CROSS_PULL);
            if (hit) {
                // for each axis in turn, find the point of the segment's line
                // that lies pull past start along it. the first such point
                // within the volume on the other two axes is hit
                Vector px;
                Vector py;
                Vector pz;
                bool found = false;
                if (0.0F != along.x) {
                    vector_blend(&px, &end, &start, pull.x / along.x);
                    if (px.y >= 0.0F && px.y <= limit_y && px.z >= 0.0F &&
                        px.z <= limit_z) {
                        found = true;
                        if (normal) {
                            vector_set(normal, along.x > 0.0F ? 1.0F : -1.0F,
                                       0.0F, 0.0F, 1.0F);
                        }
                        vector_copy(hit, &px);
                    }
                }
                if (0.0F != along.y && !found) {
                    vector_blend(&py, &end, &start, pull.y / along.y);
                    if (py.x >= 0.0F && py.x <= limit_x && py.z >= 0.0F &&
                        py.z <= limit_z) {
                        found = true;
                        if (normal) {
                            vector_set(normal, 0.0F,
                                       along.y > 0.0F ? 1.0F : -1.0F, 0.0F,
                                       1.0F);
                        }
                        vector_copy(hit, &py);
                    }
                }
                if (0.0F != along.z && !found) {
                    vector_blend(&pz, &end, &start, pull.z / along.z);
                    if (pz.x >= 0.0F && pz.x <= limit_x && pz.y >= 0.0F &&
                        pz.y <= limit_y) {
                        found = true;
                        if (normal) {
                            vector_set(normal, 0.0F, 0.0F,
                                       along.z > 0.0F ? 1.0F : -1.0F, 1.0F);
                        }
                        vector_copy(hit, &pz);
                    }
                }
            }
            if (outer) {
                outer->x = start.x + pull.x;
                outer->y = start.y + pull.y;
                outer->z = start.z + pull.z;
            }
        }
    }
    matrix_push(&volume->rotation);
    // @bug uninitialized: near an edge, each candidate hit can fall outside
    // the volume on another axis. hit and normal then retain their input
    // contents, which still undergo the world transform
    if (hit) {
        matrix_current_transform_point_in_place(&hit->x);
    }
    if (outer) {
        matrix_current_transform_point_in_place(&outer->x);
    }
    if (normal) {
        matrix_current_transform_direction_in_place(&normal->x);
    }
    matrix_pop(1);
    if (hit) {
        point_set(hit, hit->x + volume->position.x, hit->y + volume->position.y,
                  hit->z + volume->position.z);
    }
    if (outer) {
        point_set(outer, outer->x + volume->position.x,
                  outer->y + volume->position.y, outer->z + volume->position.z);
    }
    return true;
}
