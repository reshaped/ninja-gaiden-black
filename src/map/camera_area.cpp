// choose the camera area and entry part before interpreting view commands

#include "camera/mode.h"
#include "camera/request.h"
#include "camera/rig.h"
#include "camera/subject.h"
#include "character/move.h"
#include "game/pad_control.h"
#include "game/world.h"
#include "map/camera_area.h"
#include "map/file.h"
#include "map/frame.h"
#include "map/placement.h"
#include "map/room.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "unit/unit.h"

// apply settings only at SKIP_NONE. a failed test skips the next request along
// with its settings
#define SKIP_NONE 0
#define SKIP_REQUEST 1 // the next request, as a test that fails sets it
// that request is past, and only the settings up to the next are skipped
#define SKIP_SETTINGS 0xff

// advance the skip state and return whether to ignore this request
static inline bool request_skip_take(unsigned char *skip)
{
    if (*skip == SKIP_REQUEST) {
        *skip = SKIP_SETTINGS;
        return true;
    }
    if (*skip == SKIP_SETTINGS) {
        *skip = SKIP_NONE;
    }
    return false;
}

CameraAreaRequest camera_area_request;

unsigned char camera_pad_allowed;

const unsigned int *camera_area_command_taken;

unsigned int *camera_area_commands;

void camera_areas_run(void)
{
    Unit *player = &units[0];
    unsigned char found = 0;
    // on entry, read past the box containing the player to find the commands
    // for the matching part of the area
    unsigned int *contents = 0;
    Vector point = player->positions[0];
    matrix_push(&map_frames[map_frame_current].from_world);
    matrix_current_transform_point_in_place(&point.x);
    matrix_pop(1);
    if (camera_area == CAMERA_AREA_RESET) {
        if (reach_room == ROOM_NONE) {
            if (map_entrance != MAP_NONE) {
                camera_rig_request(camera_system.current, 0, CAMERA_MODE_START);
            }
        } else if (camera_rig_mode != CAMERA_MODE_FOLLOW) {
            camera_rig_request(camera_system.current, 0, CAMERA_MODE_FOLLOW);
        }
        if (map_entrance != MAP_NONE) {
            camera_subject_set(player, CAMERA_SUBJECT_FOCUS_PART);
        }
        camera_area = 0;
        camera_area_request.step = CAMERA_AREA_STEP_NONE;
        camera_area_request.command = 0;
        return;
    }

    unsigned char area = 0;
    // the next box starts a new area
    unsigned char starting = 1;
    unsigned int *command = map_sections[MAP_SECTION_CAMERA_AREAS];
    if (command) {
        while (*command != CAMERA_AREA_COMMAND_END) {
            bool holds = false;
            switch (*command++) {
            case CAMERA_AREA_COMMAND_BOX: {
                float x = *(float *)command++;
                float y = *(float *)command++;
                float z = *(float *)command++;
                float size_x = *(float *)command++;
                float size_y = *(float *)command++;
                float size_z = *(float *)command++;
                area += starting;
                starting = 0;
                Vector at;
                vector_copy(&at, &point);
                if (at.x >= x && x + size_x >= at.x && at.y >= y &&
                    y + size_y >= at.y && at.z >= z && z + size_z >= at.z) {
                    holds = true;
                }
                break;
            }
            case CAMERA_AREA_COMMAND_TURNED_BOX: {
                float x = *(float *)command++;
                float y = *(float *)command++;
                float z = *(float *)command++;
                float size_x = *(float *)command++;
                float size_y = *(float *)command++;
                float size_z = *(float *)command++;
                float angle_x = *(float *)command++;
                float angle_y = *(float *)command++;
                float angle_z = *(float *)command++;
                area += starting;
                starting = 0;
                Vector at;
                point_set(&at, point.x - x, point.y - y, point.z - z);
                matrix_push_base();
                matrix_rotate_y(angle_from_degrees_by_reciprocal(angle_y));
                matrix_rotate_x(angle_from_degrees_by_reciprocal(angle_x));
                matrix_rotate_z(angle_from_degrees_by_reciprocal(angle_z));
                matrix_invert_rigid();
                matrix_current_transform_direction_in_place(&at.x);
                matrix_pop(1);
                if (at.x >= 0.0F && size_x >= at.x && at.y >= 0.0F &&
                    size_y >= at.y && at.z >= 0.0F && size_z >= at.z) {
                    holds = true;
                }
                break;
            }
            case CAMERA_AREA_COMMAND_PART_BOX:
            case CAMERA_AREA_COMMAND_PART_TURNED_BOX:
            case CAMERA_AREA_COMMAND_PART_ANYWHERE:
                starting = 1;
                break;
            }
            if (holds && area) {
                if (area == camera_area) {
                    contents = 0;
                    found = area;
                } else if (!found) {
                    contents = command;
                    found = area;
                }
            }
        }
    }

    if (!found) {
        if (camera_area) {
            if (camera_area_command_taken || camera_area_request.step) {
                camera_area_request.step = CAMERA_AREA_STEP_RESTORE;
            }
            camera_area_request.command = 0;
        }
        camera_area_commands = 0;
        camera_area_command_taken = 0;
        camera_pad_allowed = 1;
        // @hack redundant: contents is null already when nothing is found
        contents = 0;
    }
    if (camera_area != found) {
        camera_area_commands = 0;
        camera_pad_allowed = 1;
    }
    camera_area = found;

    if (contents) {
        command = contents;
        bool seen = false;
        contents = 0;
        while (*command != CAMERA_AREA_COMMAND_END) {
            switch (*command++) {
            case CAMERA_AREA_COMMAND_PART_BOX: {
                float x = *(float *)command++;
                float y = *(float *)command++;
                float z = *(float *)command++;
                float size_x = *(float *)command++;
                float size_y = *(float *)command++;
                float size_z = *(float *)command++;
                Vector at;
                vector_copy(&at, &point);
                if (at.x >= x && x + size_x >= at.x && at.y >= y &&
                    y + size_y >= at.y && at.z >= z && z + size_z >= at.z) {
                    camera_area_commands = contents = command;
                }
                seen = true;
                break;
            }
            case CAMERA_AREA_COMMAND_PART_TURNED_BOX: {
                float x = *(float *)command++;
                float y = *(float *)command++;
                float z = *(float *)command++;
                float size_x = *(float *)command++;
                float size_y = *(float *)command++;
                float size_z = *(float *)command++;
                float angle_x = *(float *)command++;
                float angle_y = *(float *)command++;
                float angle_z = *(float *)command++;
                Vector at;
                point_set(&at, point.x - x, point.y - y, point.z - z);
                matrix_push_base();
                matrix_rotate_y(angle_from_degrees_by_reciprocal(angle_y));
                matrix_rotate_x(angle_from_degrees_by_reciprocal(angle_x));
                matrix_rotate_z(angle_from_degrees_by_reciprocal(angle_z));
                matrix_invert_rigid();
                matrix_current_transform_direction_in_place(&at.x);
                matrix_pop(1);
                if (at.x >= 0.0F && size_x >= at.x && at.y >= 0.0F &&
                    size_y >= at.y && at.z >= 0.0F && size_z >= at.z) {
                    camera_area_commands = contents = command;
                }
                seen = true;
                break;
            }
            case CAMERA_AREA_COMMAND_PART_ANYWHERE:
                camera_area_commands = contents = command;
                seen = true;
                break;
            // a box after a part begins the next area
            case CAMERA_AREA_COMMAND_BOX:
            case CAMERA_AREA_COMMAND_TURNED_BOX:
                if (seen) {
                    return;
                }
                break;
            }
            if (contents) {
                break;
            }
        }
    }

    unsigned int *commands = camera_area_commands;
    if (!commands) {
        return;
    }
    unsigned char skip = SKIP_NONE;
    bool requested = false;
    camera_pad_allowed = 1;
    command = commands;
    while (*command != CAMERA_AREA_COMMAND_END) {
        unsigned int *word = command;
        switch (*command++) {
        case CAMERA_AREA_COMMAND_BOX:
        case CAMERA_AREA_COMMAND_TURNED_BOX:
            return;
        case CAMERA_AREA_COMMAND_IF_MOVE: {
            unsigned short move = (unsigned short)*command++;
            skip = move != player->move;
            break;
        }
        case CAMERA_AREA_COMMAND_IF_MOVE_SUBCLASS: {
            unsigned char subclass = (unsigned char)*command++;
            skip = subclass != player->move_subclass;
            break;
        }
        case CAMERA_AREA_COMMAND_IF_ACTION: {
            unsigned char action = (unsigned char)*command++;
            skip = action != unit_move_action(player, player->move);
            break;
        }
        case CAMERA_AREA_COMMAND_IF_MOVE_CLASS: {
            unsigned char move_class = (unsigned char)*command++;
            skip = move_class != player->move_class;
            break;
        }
        case CAMERA_AREA_COMMAND_UNLESS_MOVE: {
            unsigned short move = (unsigned short)*command++;
            skip = move == player->move;
            break;
        }
        case CAMERA_AREA_COMMAND_UNLESS_MOVE_SUBCLASS: {
            unsigned char subclass = (unsigned char)*command++;
            skip = subclass == player->move_subclass;
            break;
        }
        case CAMERA_AREA_COMMAND_UNLESS_ACTION: {
            unsigned char action = (unsigned char)*command++;
            skip = action == unit_move_action(player, player->move);
            break;
        }
        case CAMERA_AREA_COMMAND_UNLESS_MOVE_CLASS: {
            unsigned char move_class = (unsigned char)*command++;
            skip = move_class == player->move_class;
            break;
        }
        case CAMERA_AREA_COMMAND_EYE: {
            float x = *(float *)command++;
            float y = *(float *)command++;
            float z = *(float *)command++;
            unsigned char cut = (unsigned char)*command++;
            unsigned char exit_cut = (unsigned char)*command++;
            unsigned char exit_begin_from = (unsigned char)*command++;
            if (request_skip_take(&skip)) {
                break;
            }
            if (requested) {
                return;
            }
            CameraRequest request;
            point_set(&request.point, x, y, z);
            matrix_push(&map_frames[map_frame_current].to_world);
            matrix_current_transform_point_in_place(&request.point.x);
            matrix_pop(1);
            request.target_kind = CAMERA_TARGET_EYE;
            request.cut = cut;
            request.exit_cut = exit_cut;
            request.exit_begin_from = exit_begin_from;
            camera_area_request.step = CAMERA_AREA_STEP_GIVE;
            camera_area_request.request = request;
            camera_area_request.command = word;
            requested = true;
            break;
        }
        case CAMERA_AREA_COMMAND_EYE_TARGET: {
            float x = *(float *)command++;
            float y = *(float *)command++;
            float z = *(float *)command++;
            float look_x = *(float *)command++;
            float look_y = *(float *)command++;
            float look_z = *(float *)command++;
            unsigned char cut = (unsigned char)*command++;
            unsigned char exit_cut = (unsigned char)*command++;
            unsigned char exit_begin_from = (unsigned char)*command++;
            if (request_skip_take(&skip)) {
                break;
            }
            if (requested) {
                return;
            }
            CameraRequest request;
            point_set(&request.point, x, y, z);
            point_set(&request.look_at, look_x, look_y, look_z);
            matrix_push(&map_frames[map_frame_current].to_world);
            matrix_current_transform_point_in_place(&request.point.x);
            matrix_current_transform_point_in_place(&request.look_at.x);
            matrix_pop(1);
            request.target_kind = CAMERA_TARGET_EYE_TARGET;
            request.cut = cut;
            request.exit_cut = exit_cut;
            request.exit_begin_from = exit_begin_from;
            camera_area_request.step = CAMERA_AREA_STEP_GIVE;
            camera_area_request.request = request;
            camera_area_request.command = word;
            requested = true;
            break;
        }
        case CAMERA_AREA_COMMAND_EYE_ORBIT: {
            float x = *(float *)command++;
            float y = *(float *)command++;
            float z = *(float *)command++;
            unsigned char cut = (unsigned char)*command++;
            unsigned char exit_cut = (unsigned char)*command++;
            unsigned char exit_begin_from = (unsigned char)*command++;
            if (request_skip_take(&skip)) {
                break;
            }
            if (requested) {
                return;
            }
            CameraRequest request;
            point_set(&request.point, x, y, z);
            matrix_push(&map_frames[map_frame_current].to_world);
            matrix_current_transform_point_in_place(&request.point.x);
            matrix_pop(1);
            request.target_kind = CAMERA_TARGET_EYE_ORBIT;
            request.cut = cut;
            request.exit_cut = exit_cut;
            request.exit_begin_from = exit_begin_from;
            camera_area_request.step = CAMERA_AREA_STEP_GIVE;
            camera_area_request.request = request;
            camera_area_request.command = word;
            requested = true;
            break;
        }
        case CAMERA_AREA_COMMAND_EYE_WIDTH: {
            float x = *(float *)command++;
            float y = *(float *)command++;
            float z = *(float *)command++;
            float width = *(float *)command++;
            unsigned char cut = (unsigned char)*command++;
            unsigned char exit_cut = (unsigned char)*command++;
            unsigned char exit_begin_from = (unsigned char)*command++;
            if (request_skip_take(&skip)) {
                break;
            }
            if (requested) {
                return;
            }
            CameraRequest request;
            point_set(&request.point, x, y, z);
            matrix_push(&map_frames[map_frame_current].to_world);
            matrix_current_transform_point_in_place(&request.point.x);
            matrix_pop(1);
            request.width = width;
            request.target_kind = CAMERA_TARGET_EYE_WIDTH;
            request.cut = cut;
            request.exit_cut = exit_cut;
            request.exit_begin_from = exit_begin_from;
            camera_area_request.step = CAMERA_AREA_STEP_GIVE;
            camera_area_request.request = request;
            camera_area_request.command = word;
            requested = true;
            break;
        }
        case CAMERA_AREA_COMMAND_ORBIT: {
            int angle_x = angle_from_degrees_by_reciprocal(*(float *)command++);
            int angle_y = angle_from_degrees_by_reciprocal(*(float *)command++);
            float distance = *(float *)command++;
            unsigned char cut = (unsigned char)*command++;
            unsigned char exit_cut = (unsigned char)*command++;
            unsigned char exit_begin_from = (unsigned char)*command++;
            if (request_skip_take(&skip)) {
                break;
            }
            if (requested) {
                return;
            }
            Vector ahead;
            Vector turned;
            point_set(&ahead, 0.0F, 0.0F, 1.0F);
            point_set(&turned, 0.0F, 0.0F, 1.0F);
            matrix_push_base();
            matrix_copy_rotation(matrix_current.m,
                                 map_frames[map_frame_current].to_world.m);
            matrix_rotate_y(angle_y);
            matrix_rotate_x(angle_x);
            matrix_current_transform_direction_in_place(&turned.x);
            matrix_pop(1);
            float tilt;
            float turn;
            vector_turn_and_tilt(&ahead, &turned, &tilt, &turn);
            CameraRequest request;
            request.orbit_tilt = angle_from_radians_by_reciprocal(tilt);
            request.orbit_turn = angle_from_radians_by_reciprocal(turn);
            request.orbit_distance = distance;
            request.target_kind = CAMERA_TARGET_ORBIT;
            request.cut = cut;
            request.exit_cut = exit_cut;
            request.exit_begin_from = exit_begin_from;
            camera_area_request.step = CAMERA_AREA_STEP_GIVE;
            camera_area_request.request = request;
            camera_area_request.command = word;
            requested = true;
            break;
        }
        case CAMERA_AREA_COMMAND_PATH: {
            int offset = (int)*command++;
            unsigned short path_count = (unsigned short)*command++;
            unsigned short path_loops = (unsigned short)*command++;
            unsigned char cut = (unsigned char)*command++;
            unsigned char exit_cut = (unsigned char)*command++;
            unsigned char exit_begin_from = (unsigned char)*command++;
            if (request_skip_take(&skip)) {
                break;
            }
            if (requested) {
                return;
            }
            CameraRequest request;
            request.path = (CameraPathPoint *)(map_file_base() + offset);
            request.path_count = path_count;
            request.path_loops = path_loops;
            request.target_kind = CAMERA_TARGET_PATH;
            request.cut = cut;
            request.exit_cut = exit_cut;
            request.exit_begin_from = exit_begin_from;
            camera_area_request.step = CAMERA_AREA_STEP_GIVE;
            camera_area_request.request = request;
            camera_area_request.command = word;
            requested = true;
            break;
        }
        case CAMERA_AREA_COMMAND_PATH_POINTS: {
            int offset = (int)*command++;
            unsigned short path_count = (unsigned short)*command++;
            unsigned short path_loops = (unsigned short)*command++;
            unsigned char cut = (unsigned char)*command++;
            unsigned char exit_cut = (unsigned char)*command++;
            unsigned char exit_begin_from = (unsigned char)*command++;
            if (request_skip_take(&skip)) {
                break;
            }
            if (requested) {
                return;
            }
            CameraRequest request;
            request.path = (CameraPathPoint *)(map_file_base() + offset);
            request.path_count = path_count;
            request.path_loops = path_loops;
            request.target_kind = CAMERA_TARGET_PATH_POINTS;
            request.cut = cut;
            request.exit_cut = exit_cut;
            request.exit_begin_from = exit_begin_from;
            camera_area_request.step = CAMERA_AREA_STEP_GIVE;
            camera_area_request.request = request;
            camera_area_request.command = word;
            requested = true;
            break;
        }
        case CAMERA_AREA_COMMAND_PATH_WIDTH: {
            int offset = (int)*command++;
            unsigned short path_count = (unsigned short)*command++;
            float width = *(float *)command++;
            unsigned short path_loops = (unsigned short)*command++;
            unsigned char cut = (unsigned char)*command++;
            unsigned char exit_cut = (unsigned char)*command++;
            unsigned char exit_begin_from = (unsigned char)*command++;
            if (request_skip_take(&skip)) {
                break;
            }
            if (requested) {
                return;
            }
            CameraRequest request;
            request.path = (CameraPathPoint *)(map_file_base() + offset);
            request.path_count = path_count;
            request.width = width;
            request.path_loops = path_loops;
            request.target_kind = CAMERA_TARGET_PATH_WIDTH;
            request.cut = cut;
            request.exit_cut = exit_cut;
            request.exit_begin_from = exit_begin_from;
            camera_area_request.step = CAMERA_AREA_STEP_GIVE;
            camera_area_request.request = request;
            camera_area_request.command = word;
            requested = true;
            break;
        }
        case CAMERA_AREA_COMMAND_CROWD: {
            float x = *(float *)command++;
            float y = *(float *)command++;
            float z = *(float *)command++;
            unsigned char cut = (unsigned char)*command++;
            unsigned char exit_cut = (unsigned char)*command++;
            unsigned char exit_begin_from = (unsigned char)*command++;
            if (request_skip_take(&skip)) {
                break;
            }
            if (requested) {
                return;
            }
            CameraRequest request;
            point_set(&request.point, x, y, z);
            matrix_push(&map_frames[map_frame_current].to_world);
            matrix_current_transform_point_in_place(&request.point.x);
            matrix_pop(1);
            request.target_kind = CAMERA_TARGET_CROWD;
            request.cut = cut;
            request.exit_cut = exit_cut;
            request.exit_begin_from = exit_begin_from;
            camera_area_request.step = CAMERA_AREA_STEP_GIVE;
            camera_area_request.request = request;
            camera_area_request.command = word;
            requested = true;
            break;
        }
        case CAMERA_AREA_COMMAND_PATH_CROWD: {
            int offset = (int)*command++;
            unsigned short path_count = (unsigned short)*command++;
            float width = *(float *)command++;
            unsigned short path_loops = (unsigned short)*command++;
            unsigned char cut = (unsigned char)*command++;
            unsigned char exit_cut = (unsigned char)*command++;
            unsigned char exit_begin_from = (unsigned char)*command++;
            if (request_skip_take(&skip)) {
                break;
            }
            if (requested) {
                return;
            }
            CameraRequest request;
            request.path = (CameraPathPoint *)(map_file_base() + offset);
            request.path_count = path_count;
            request.width = width;
            request.path_loops = path_loops;
            request.target_kind = CAMERA_TARGET_PATH_CROWD;
            request.cut = cut;
            request.exit_cut = exit_cut;
            request.exit_begin_from = exit_begin_from;
            camera_area_request.step = CAMERA_AREA_STEP_GIVE;
            camera_area_request.request = request;
            camera_area_request.command = word;
            requested = true;
            break;
        }
        case CAMERA_AREA_COMMAND_SUBJECT_SPACE: {
            float x = *(float *)command++;
            float y = *(float *)command++;
            float z = *(float *)command++;
            float look_x = *(float *)command++;
            float look_y = *(float *)command++;
            float look_z = *(float *)command++;
            unsigned char cut = (unsigned char)*command++;
            unsigned char exit_cut = (unsigned char)*command++;
            unsigned char exit_begin_from = (unsigned char)*command++;
            if (request_skip_take(&skip)) {
                break;
            }
            if (requested) {
                return;
            }
            CameraRequest request;
            point_set(&request.point, x, y, z);
            point_set(&request.look_at, look_x, look_y, look_z);
            request.target_kind = CAMERA_TARGET_SUBJECT_SPACE;
            request.cut = cut;
            request.exit_cut = exit_cut;
            request.exit_begin_from = exit_begin_from;
            camera_area_request.step = CAMERA_AREA_STEP_GIVE;
            camera_area_request.request = request;
            camera_area_request.command = word;
            requested = true;
            break;
        }
        case CAMERA_AREA_COMMAND_UNIT_SPACE: {
            unsigned char family = (unsigned char)*command++;
            unsigned short kind = (unsigned short)*command++;
            unsigned char number = (unsigned char)*command++;
            float x = *(float *)command++;
            float y = *(float *)command++;
            float z = *(float *)command++;
            unsigned char cut = (unsigned char)*command++;
            unsigned char exit_cut = (unsigned char)*command++;
            unsigned char exit_begin_from = (unsigned char)*command++;
            if (request_skip_take(&skip)) {
                break;
            }
            if (requested) {
                return;
            }
            unsigned char target = unit_find(family, kind, number);
            if (target >= UNITS) {
                break;
            }
            CameraRequest request;
            request.unit = target;
            point_set(&request.point, x, y, z);
            request.target_kind = CAMERA_TARGET_UNIT_SPACE;
            request.cut = cut;
            request.exit_cut = exit_cut;
            request.exit_begin_from = exit_begin_from;
            camera_area_request.step = CAMERA_AREA_STEP_GIVE;
            camera_area_request.request = request;
            camera_area_request.command = word;
            requested = true;
            break;
        }
        case CAMERA_AREA_COMMAND_SLACK: {
            float target_slack = *(float *)command++;
            float eye_slack = *(float *)command++;
            if (skip == SKIP_NONE) {
                camera_rig_target_slack_set(camera_system.current, target_slack,
                                            eye_slack);
            }
            break;
        }
        case CAMERA_AREA_COMMAND_FOLLOW:
            if (request_skip_take(&skip)) {
                break;
            }
            if (requested) {
                return;
            }
            camera_area_request.step = CAMERA_AREA_STEP_FOLLOW;
            camera_area_request.command = word;
            requested = true;
            break;
        case CAMERA_AREA_COMMAND_PAD: {
            unsigned char allowed = (unsigned char)*command++;
            if (skip == SKIP_NONE) {
                camera_pad_allowed = allowed;
            }
            break;
        }
        case CAMERA_AREA_COMMAND_SUBJECT: {
            unsigned char family = (unsigned char)*command++;
            unsigned short kind = (unsigned short)*command++;
            unsigned char number = (unsigned char)*command++;
            command++;
            if (skip == SKIP_NONE) {
                unsigned char subject = unit_find(family, kind, number);
                if (subject < UNITS) {
                    camera_subject_set(&units[subject],
                                       CAMERA_SUBJECT_FOCUS_PART);
                }
            }
            break;
        }
        case CAMERA_AREA_COMMAND_SUBJECT_RESET:
            if (skip == SKIP_NONE) {
                camera_subject_reset();
            }
            break;
        }
    }
}

void camera_area_request_step(void)
{
    if (pad_control_in_move()) {
        camera_area_command_taken = 0;
        return;
    }
    if (camera_areas_paused) {
        camera_area_command_taken = 0;
    } else if (camera_area_request.step) {
        if (camera_area_command_taken &&
            camera_area_command_taken == camera_area_request.command) {
            camera_area_request.step = CAMERA_AREA_STEP_NONE;
        }
        switch (camera_area_request.step) {
        case CAMERA_AREA_STEP_RESTORE:
            if (camera_rig_mode != CAMERA_MODE_FOLLOW) {
                camera_rig_request(camera_system.current, 0,
                                   CAMERA_MODE_FOLLOW);
            }
            // @bug logic: a delayed restore clears a newly entered area's
            // commands if it made no request. camera_areas_run selects a part
            // only on entry, so the commands stay lost until the player leaves
            // and returns
            camera_area_commands = 0;
            camera_area_command_taken = 0;
            camera_pad_allowed = 1;
            break;
        case CAMERA_AREA_STEP_FOLLOW:
            camera_rig_request(camera_system.current, 0, CAMERA_MODE_FOLLOW);
            camera_area_command_taken = camera_area_request.command;
            break;
        case CAMERA_AREA_STEP_GIVE:
            camera_rig_request(camera_system.current,
                               &camera_area_request.request,
                               CAMERA_MODE_TARGET);
            camera_rig_target_slack_reset(camera_system.current);
            camera_area_command_taken = camera_area_request.command;
            break;
        }
        camera_area_request.step = CAMERA_AREA_STEP_NONE;
    }
}

unsigned char camera_pad_is_allowed(void)
{
    unsigned char result = camera_pad_allowed;
    if (camera_areas_paused) {
        result = 0;
    }
    return result;
}
