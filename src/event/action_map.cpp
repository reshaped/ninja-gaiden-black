// actions on the map and what stands in it: units, placements, stages, the
// shadows' light, the screen's shade and overlay, rooms, loads and the
// AI's groups

#include <d3d8types.h>
#include "ai/group.h"
#include "ai/members.h"
#include "character/info.h"
#include "event/actions.h"
#include "file/block.h"
#include "file/list.h"
#include "file/load.h"
#include "file/loaded.h"
#include "game/world.h"
#include "item/request.h"
#include "map/file.h"
#include "map/frame.h"
#include "map/load_list.h"
#include "map/map.h"
#include "map/memory.h"
#include "map/placement.h"
#include "map/room.h"
#include "map/stream.h"
#include "map/suspend.h"
#include "math/angle.h"
#include "math/ease.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "object/object.h"
#include "render/graphics.h"
#include "render/point_set.h"
#include "save/saved_game.h"
#include "scene/loads.h"
#include "scene/scene.h"
#include "screen/overlay.h"
#include "screen/shade.h"
#include "shadow/light.h"
#include "stage/piece.h"
#include "stage/stage.h"
#include "unit/remove.h"
#include "unit/unit.h"
#include "event/action_map/values.inc"

int unread_direction_kind = DIRECTION_KIND_INITIAL;

D3DVECTOR unread_direction = {
#include "event/action_map/unread_direction.inc"
};

KeptPlayerPose kept_player_pose;

unsigned char reach_room;

Room rooms[ROOMS];

int unread_direction_value = 0;

unsigned short map_frame_maps[MAP_FRAMES];

bool action_object_move_to(unsigned char mode, unsigned char index, float x,
                           float y, float z, int steps)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (index < UNITS && units[index].family == UNIT_OBJECT) {
        // @bug logic: the offset is already in world space. object_move_by
        // rotates it again on a rotated map, missing the destination
        Vector offset;
        offset.x = x - units[index].position[0];
        offset.y = y - units[index].position[1];
        offset.z = z - units[index].position[2];
        offset.w = 1.0F;
        object_move_by(index, &offset, steps);
    }
    return true;
}

bool action_item_send_toward(unsigned char mode, unsigned char index, float x,
                             float y, float z, unsigned int steps)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (index >= UNITS || units[index].family != UNIT_ITEM) {
        return true;
    }
    Vector point;
    point.x = x;
    point.y = y;
    point.z = z;
    point.w = 1.0F;
    matrix_push(&map_frames[map_frame_current].to_world);
    matrix_current_transform_point_in_place(&point.x);
    matrix_pop(1);
    float speed = vector_distance(&units[index].positions[0], &point) / steps;
    ItemPlaceRequest place;
    place.item = units[index].kind;
    place.number = units[index].number;
    place.mode = ITEM_PLACE_TARGET;
    place.position = point;
    place.speed = speed;
    item_request_place(&place);
    return true;
}

bool action_player_pose_keep(unsigned char mode)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    kept_player_pose.kept = 1;
    kept_player_pose.point = units[0].positions[0];
    kept_player_pose.matrix = units[0].matrices[0];
    return true;
}

bool action_player_pose_restore(unsigned char mode)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (kept_player_pose.kept) {
        units[0].positions[0] = kept_player_pose.point;
        units[0].matrices[0] = kept_player_pose.matrix;
        unit_trail_cloths_and_effects_reset(0);
        kept_player_pose.kept = 0;
    }
    return true;
}

bool action_placement_words_replace(unsigned char mode, int from, int to)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    unsigned int *word = map_sections[MAP_SECTION_PLACEMENTS];
    while (*word != PLACEMENT_TEST_END) {
        word++;
        // @bug memory: replacing PLACEMENT_TEST_END removes the terminator,
        // so the scan continues past the placement section
        if (from == *word) {
            *word = to;
        }
    }
    return true;
}

bool action_stage_pieces_kind_set(unsigned short stage, unsigned char mode,
                                  unsigned char mesh, char kind, int offset)
{
    bool found = false;
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    unsigned char stage_index = stage_find(stage);
    if (stage_index < STAGES) {
        for (int i = 0; i < stages[stage_index].count; i++) {
            StagePiece *piece = &stages[stage_index].pieces[i];
            if (mesh == piece->mesh) {
                piece->kind = kind;
                // @hack spelling: piece->data_address gets offset, then
                // map_file_base() is added in place. one assignment can
                // store the sum
                piece->data_address = offset;
                piece->data_address += map_file_base();
                found = true;
            }
        }
    }
    return found;
}

bool action_stage_piece_shown_set(unsigned char mode, unsigned short stage,
                                  unsigned char index, unsigned char shown)
{
    bool found = false;
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    unsigned char stage_index = stage_find(stage);
    if (stage_index < STAGES) {
        stages[stage_index].pieces[index].shown = shown;
        found = true;
    }
    return found;
}

bool action_screen_shade_start(unsigned char mode, int preset,
                               unsigned int steps)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (steps < 1) {
        steps = 1;
    }
    screen_shade.map_fade.preset = preset;
    screen_shade.map_fade.length = steps;
    screen_shade.map_fade.left = steps;
    screen_shade.map_fade.start = screen_shade.map_fade.current;
    return true;
}

bool action_direction_set(unsigned char mode, float x, float y, float z,
                          unsigned char kind, int value)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    Vector direction;
    direction.x = x;
    direction.y = y;
    direction.z = z;
    direction.w = 1.0F;
    matrix_push_base();
    matrix_copy_rotation(matrix_current.m,
                         map_frames[map_frame_current].to_world.m);
    matrix_current_transform_direction_in_place(&direction.x);
    matrix_pop(1);
    unread_direction.x = direction.x;
    unread_direction.y = direction.y;
    unread_direction.z = direction.z;
    unread_direction_kind = kind;
    unread_direction_value = value;
    return true;
}

bool action_shadow_direction_aim(unsigned char mode, int angle_x, int angle_y,
                                 unsigned int steps)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    Vector forward;
    Vector direction;
    float tilt;
    float turn;
    forward.x = 0.0F;
    forward.y = 0.0F;
    forward.z = 1.0F;
    forward.w = 1.0F;
    matrix_push_base();
    matrix_copy_rotation(matrix_current.m,
                         map_frames[map_frame_current].to_world.m);
    matrix_rotate_y(angle_y);
    matrix_rotate_x(angle_x);
    matrix_current_transform_direction(&direction.x, &forward.x);
    matrix_pop(1);
    vector_turn_and_tilt(&forward, &direction, &tilt, &turn);
    // @hack type: tilt_product and turn_product are double. float can hold
    // each product
    double tilt_product = tilt * ANGLE_TURN;
    float tilt_angle = tilt_product;
    tilt_angle *= 1.0F / TURN_RADIANS;
    double turn_product = turn * ANGLE_TURN;
    float turn_angle = turn_product;
    turn_angle *= 1.0F / TURN_RADIANS;
    // @bug logic: with zero steps, shadow_direction_aim treats these
    // world angles as map angles and applies the frame rotation again
    shadow_direction_aim((int)tilt_angle & (ANGLE_TURN - 1),
                         (int)turn_angle & (ANGLE_TURN - 1), steps);
    return true;
}

bool action_shadow_fade(unsigned char mode, int away, int gone, int back)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    shadow_fade_start(away, gone, back);
    return true;
}

#define LINE_SEGMENTS 4 // the equal parts a line is drawn in

bool action_line_draw(float from_x, float from_y, float from_z, float to_x,
                      float to_y, float to_z, int red, int green, int blue,
                      int alpha, unsigned char mode)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    Vector from;
    Vector to;
    Vector color;
    Vector points[LINE_SEGMENTS + 1];
    from.x = from_x;
    from.y = from_y;
    from.z = from_z;
    from.w = 1.0F;
    to.x = to_x;
    to.y = to_y;
    to.z = to_z;
    to.w = 1.0F;
    matrix_push(&map_frames[map_frame_current].to_world);
    matrix_current_transform_point_in_place(&from.x);
    matrix_current_transform_point_in_place(&to.x);
    matrix_pop(1);
    for (int i = 0; i <= LINE_SEGMENTS; i++) {
        float share = i * (1.0F / LINE_SEGMENTS);
        points[i].x = (to.x - from.x) * share + from.x;
        points[i].y = (to.y - from.y) * share + from.y;
        points[i].z = (to.z - from.z) * share + from.z;
        points[i].w = 1.0F;
    }
    color.x = (float)red;
    color.y = (float)green;
    color.z = (float)blue;
    color.w = (float)alpha;
    world_line_draw(&points[0].x, &points[1].x, &color.x);
    world_line_draw(&points[1].x, &points[2].x, &color.x);
    world_line_draw(&points[2].x, &points[3].x, &color.x);
    world_line_draw(&points[3].x, &points[4].x, &color.x);
    return true;
}

static inline void overlay_start(int placement, int frames)
{
    ScreenOverlayParams params;
    params.version = SCREEN_OVERLAY_PARAMS_VERSION;
    params.frames = frames;
    params.curve = EASE_LINE;
    params.alpha = SCREEN_OVERLAY_START_ALPHA;
    params.fade_delay = 0;
    params.blend = 0;
    screen_overlay_start(placement, &params);
}

bool action_screen_overlay_centred(unsigned char mode, int frames, float zoom)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    overlay_start(SCREEN_OVERLAY_PLACE_ZOOMED_POINT, frames);
    screen_overlay.zoom_x = zoom;
    screen_overlay.zoom_y = zoom;
    screen_overlay.zoom_point_x =
        (float)(present_parameters.BackBufferWidth / 2);
    screen_overlay.zoom_point_y =
        (float)(present_parameters.BackBufferHeight / 2);
    return true;
}

bool action_screen_overlay_at(unsigned char mode, int frames, float zoom, int x,
                              int y)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    overlay_start(SCREEN_OVERLAY_PLACE_ZOOMED_POINT, frames);
    screen_overlay.zoom_x = zoom;
    screen_overlay.zoom_y = zoom;
    screen_overlay.zoom_point_x = (float)x;
    screen_overlay.zoom_point_y = (float)y;
    return true;
}

bool action_screen_overlay_shifted(unsigned char mode, int frames, int unused,
                                   float radians, float distance)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    overlay_start(SCREEN_OVERLAY_PLACE_SHIFTED, frames);
    screen_overlay.shift_angle = radians;
    screen_overlay.shift_distance = distance;
    return true;
}

bool action_room_link(unsigned char mode, unsigned char add,
                      unsigned char other)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (reach_room == ROOM_NONE) {
        return true;
    }
    unsigned char *reach_neighbours = rooms[reach_room].neighbours;
    // @bug memory: other >= ROOMS, including ROOM_NONE, reads and writes
    // past the rooms array
    unsigned char *other_neighbours = rooms[other].neighbours;
    if (add == ROOM_LINK_ADD) {
        for (unsigned char i = 0; i < ROOMS; i++) {
            if (reach_neighbours[i] == ROOM_NONE) {
                reach_neighbours[i] = other;
                break;
            }
        }
        for (unsigned char i = 0; i < ROOMS; i++) {
            if (other_neighbours[i] == ROOM_NONE) {
                other_neighbours[i] = reach_room;
                break;
            }
        }
    } else if (add == ROOM_LINK_REMOVE) {
        for (unsigned char i = 0; i < ROOMS; i++) {
            if (other == reach_neighbours[i]) {
                reach_neighbours[i] = ROOM_NONE;
            }
        }
        for (unsigned char i = 0; i < ROOMS; i++) {
            if (reach_room == other_neighbours[i]) {
                other_neighbours[i] = ROOM_NONE;
            }
        }
    }
    return true;
}

bool action_linked_files_load(unsigned short stage, unsigned char mode,
                              unsigned char family, unsigned short kind)
{
    bool done = false;
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (mode == ACTION_NOW) {
        stream_wait_flagged();
        load_cover_end();
        file_list_clear(&load_list);
        load_list_add_linked(family, kind);
        load_queue_list_near_owner(map_current, stage);
    } else if (!load_queue_busy()) {
        file_blocks_keep_owner(stage);
        done = true;
    }
    return done;
}

bool action_linked_files_release(unsigned char mode, unsigned short stage,
                                 unsigned char family, unsigned short kind)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    file_list_clear(&load_list);
    load_list_add_linked(family, kind);
    file_blocks_unkeep_listed(stage);
    load_queue_unload_list(stage);
    return true;
}

bool action_other_map_load(unsigned char mode, unsigned short map)
{
    bool done = false;
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (mode == ACTION_NOW) {
        // @hack redundant: map_file switches to the other frame's file
        // and back, though no call in between reads it. a local can hold
        // that pointer
        MapFile *current = map_file;
        map_file =
            (MapFile *)loaded_files[LOADED_MAP_FILES + (map_frame_current ^ 1)]
                .data;
        load_queue_unload_range((FileAddress)map_file,
                                (FileAddress)map_file + MAP_FILE_RELEASE_SIZE);
        file_list_clear(&load_list);
        load_queue_map_row(map, (FileAddress)map_file,
                           (FileAddress)map_file + LOADED_MAP_FILE_SIZE);
        map_frame_maps[map_frame_current ^ 1] = MAP_NONE;
        map_file = current;
    } else if (!load_queue_busy()) {
        map_frame_maps[map_frame_current ^ 1] = map;
        unsigned int *sections[MAP_SECTIONS];
        map_file_sections_resolve(
            sections,
            (MapFile *)loaded_files[LOADED_MAP_FILES + (map_frame_current ^ 1)]
                .data);
        map_memory_restore_placements(
            map, (MapPlacement *)sections[MAP_SECTION_PLACEMENTS]);
        done = true;
    }
    return done;
}

bool action_stage_files_load(unsigned char mode, unsigned short stage)
{
    bool done = false;
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (mode == ACTION_NOW) {
        if (!load_record_done_without_scene(stage, 0, map_current)) {
            // @hack link: this writes out stage_reserve's lookup instead of
            // calling stage_reserve. the link leaves that call out of line
            stage_files_queue(
                map_current, stage,
                stage_reserve_find(stage, map_sections[MAP_SECTION_RESERVES]),
                map_sections[MAP_SECTION_SPACE],
                map_sections[MAP_SECTION_PLACEMENTS],
                map_sections[MAP_SECTION_EVENTS],
                map_sections[MAP_SECTION_FAMILIES]);
        } else {
            done = true;
        }
    } else if (!load_queue_busy()) {
        file_blocks_keep_owner(stage);
        done = true;
    }
    return done;
}

bool action_stage_files_load_other(unsigned short map, unsigned short stage,
                                   unsigned char mode)
{
    bool done = false;
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (mode == ACTION_NOW) {
        // stage_files_queue_bound reads the placement commands from map_file
        MapFile *current = map_file;
        map_file =
            (MapFile *)loaded_files[LOADED_MAP_FILES + (map_frame_current ^ 1)]
                .data;
        unsigned int *sections[MAP_SECTIONS];
        map_file_sections_resolve(sections, map_file);
        if (!load_record_done_without_scene(stage, 0, map)) {
            stage_files_queue_bound(
                map, stage,
                stage_reserve_find(stage, sections[MAP_SECTION_RESERVES]),
                sections[MAP_SECTION_SPACE], sections[MAP_SECTION_PLACEMENTS],
                sections[MAP_SECTION_EVENTS], sections[MAP_SECTION_FAMILIES]);
        } else {
            done = true;
        }
        map_file = current;
    } else if (!load_queue_busy()) {
        file_blocks_keep_owner(stage);
        done = true;
    }
    return done;
}

bool action_scene_files_load(unsigned char mode, unsigned short scene)
{
    bool done = false;
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (mode == ACTION_NOW) {
        unsigned char player_set = saved_game.player_set;
        if (scene == PLAYER_SET_0_SCENE) {
            saved_game.player_set = 0;
        }
        scene_place_load(scene);
        if (scene == PLAYER_SET_0_SCENE) {
            saved_game.player_set = player_set;
        }
    } else if (!load_queue_busy()) {
        done = true;
    }
    return done;
}

bool action_group_release(unsigned char mode, unsigned short group)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    for (int i = 0; i < UNITS; i++) {
        if (units[i].family == UNIT_CHARACTER &&
            group == character_infos[units[i].record].group) {
            decision_group_variable_set(i, 0);
            character_infos[units[i].record].group = GROUP_NO_ID;
        }
    }
    if (group != GROUP_NO_ID) {
        group_release(group);
    }
    return true;
}

bool action_group_variable_set(unsigned char mode, unsigned short group,
                               unsigned char value)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (group != GROUP_NO_ID) {
        group_members_variable_set(group, value);
        Group *found = group_for_id(group);
        if (found && found->state == GROUP_RUNNING) {
            found->state = GROUP_STOPPED;
        }
    }
    return true;
}
