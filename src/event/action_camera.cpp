// camera actions, and the walk that runs one from the map's camera script

#ifdef NGB_ARM64
#include "pack_bindings.h"
#endif
#include "camera/mode.h"
#include "camera/request.h"
#include "camera/rig.h"
#include "camera/script.h"
#include "camera/subject.h"
#include "event/action_camera.h"
#include "event/action_codes.h"
#include "event/actions.h"
#include "event/event.h"
#include "file/block.h"
#include "file/directory.h"
#include "file/loaded.h"
#include "game/play.h"
#include "game/world.h"
#include "map/file.h"
#include "map/frame.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "unit/unit.h"

// read the program address from the first word of the first FILE_CAMERA_SCRIPT
// between low and high. the range must contain a script
//
// @hack link: replacing this helper with map_file_of_kind_address changes the
// generated code in both sets of callers
static inline CameraScriptProgram *camera_program_between(FileAddress low,
                                                          FileAddress high)
{
#ifdef NGB_ARM64
    return ngb::camera_program(
        (void *)file_of_kind_address(FILE_CAMERA_SCRIPT, low, high));
#else
    return *(CameraScriptProgram **)file_of_kind_address(FILE_CAMERA_SCRIPT,
                                                         low, high);
#endif
}

bool action_camera_follow(unsigned char mode)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (camera_rig_mode == CAMERA_MODE_FOLLOW) {
        return true;
    }
    camera_rig_request(camera_system.current, 0, CAMERA_MODE_FOLLOW);
    return true;
}

bool action_camera_target_eye(unsigned char mode, float x, float y, float z,
                              unsigned char cut, unsigned char exit_cut,
                              unsigned char exit_begin_from)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    CameraRequest request;
    request.point.x = x;
    request.point.y = y;
    request.point.z = z;
    request.point.w = 1.0F;
    matrix_push(&map_frames[map_frame_current].to_world);
    matrix_current_transform_point_in_place(&request.point.x);
    matrix_pop(1);
    request.target_kind = CAMERA_TARGET_EYE;
    request.cut = cut;
    request.exit_cut = exit_cut;
    request.exit_begin_from = exit_begin_from;
    camera_rig_request(camera_system.current, &request, CAMERA_MODE_TARGET);
    camera_rig_target_slack_reset(camera_system.current);
    return true;
}

bool action_camera_target_eye_target(unsigned char mode, float x, float y,
                                     float z, float look_x, float look_y,
                                     float look_z, unsigned char cut,
                                     unsigned char exit_cut,
                                     unsigned char exit_begin_from)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    CameraRequest request;
    request.point.x = x;
    request.point.y = y;
    request.point.z = z;
    request.point.w = 1.0F;
    request.look_at.x = look_x;
    request.look_at.y = look_y;
    request.look_at.z = look_z;
    request.look_at.w = 1.0F;
    matrix_push(&map_frames[map_frame_current].to_world);
    matrix_current_transform_point_in_place(&request.point.x);
    matrix_current_transform_point_in_place(&request.look_at.x);
    matrix_pop(1);
    request.target_kind = CAMERA_TARGET_EYE_TARGET;
    request.cut = cut;
    request.exit_cut = exit_cut;
    request.exit_begin_from = exit_begin_from;
    camera_rig_request(camera_system.current, &request, CAMERA_MODE_TARGET);
    camera_rig_target_slack_reset(camera_system.current);
    return true;
}

bool action_camera_target_eye_orbit(unsigned char mode, float x, float y,
                                    float z, unsigned char cut,
                                    unsigned char exit_cut,
                                    unsigned char exit_begin_from)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    CameraRequest request;
    request.point.x = x;
    request.point.y = y;
    request.point.z = z;
    request.point.w = 1.0F;
    matrix_push(&map_frames[map_frame_current].to_world);
    matrix_current_transform_point_in_place(&request.point.x);
    matrix_pop(1);
    request.target_kind = CAMERA_TARGET_EYE_ORBIT;
    request.cut = cut;
    request.exit_cut = exit_cut;
    request.exit_begin_from = exit_begin_from;
    camera_rig_request(camera_system.current, &request, CAMERA_MODE_TARGET);
    camera_rig_target_slack_reset(camera_system.current);
    return true;
}

bool action_camera_target_eye_width(unsigned char mode, float x, float y,
                                    float z, float width, unsigned char cut,
                                    unsigned char exit_cut,
                                    unsigned char exit_begin_from)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    CameraRequest request;
    request.point.x = x;
    request.point.y = y;
    request.point.z = z;
    request.point.w = 1.0F;
    matrix_push(&map_frames[map_frame_current].to_world);
    matrix_current_transform_point_in_place(&request.point.x);
    matrix_pop(1);
    request.width = width;
    request.target_kind = CAMERA_TARGET_EYE_WIDTH;
    request.cut = cut;
    request.exit_cut = exit_cut;
    request.exit_begin_from = exit_begin_from;
    camera_rig_request(camera_system.current, &request, CAMERA_MODE_TARGET);
    camera_rig_target_slack_reset(camera_system.current);
    return true;
}

bool action_camera_target_orbit(unsigned char mode, int angle_x, int angle_y,
                                float distance, unsigned char cut,
                                unsigned char exit_cut,
                                unsigned char exit_begin_from)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    Vector forward;
    Vector turned;
    forward.x = 0.0F;
    forward.y = 0.0F;
    forward.z = 1.0F;
    forward.w = 1.0F;
    turned.x = 0.0F;
    turned.y = 0.0F;
    turned.z = 1.0F;
    turned.w = 1.0F;
    matrix_push_base();
    matrix_copy_rotation(matrix_current.m,
                         map_frames[map_frame_current].to_world.m);
    matrix_rotate_y(angle_y);
    matrix_rotate_x(angle_x);
    matrix_current_transform_direction_in_place(&turned.x);
    matrix_pop(1);
    float tilt;
    float turn;
    vector_turn_and_tilt(&forward, &turned, &tilt, &turn);
    CameraRequest request;
    request.orbit_tilt = angle_from_radians(tilt);
    request.orbit_turn = angle_from_radians(turn);
    request.orbit_distance = distance;
    request.target_kind = CAMERA_TARGET_ORBIT;
    request.cut = cut;
    request.exit_cut = exit_cut;
    request.exit_begin_from = exit_begin_from;
    camera_rig_request(camera_system.current, &request, CAMERA_MODE_TARGET);
    camera_rig_target_slack_reset(camera_system.current);
    return true;
}

bool action_camera_target_path(unsigned char mode, int path,
                               unsigned short count, unsigned short loops,
                               unsigned char cut, unsigned char exit_cut,
                               unsigned char exit_begin_from)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    CameraRequest request;
    request.path = (CameraPathPoint *)(map_file_base() + path);
    request.path_count = count;
    request.path_loops = loops;
    request.target_kind = CAMERA_TARGET_PATH;
    request.cut = cut;
    request.exit_cut = exit_cut;
    request.exit_begin_from = exit_begin_from;
    camera_rig_request(camera_system.current, &request, CAMERA_MODE_TARGET);
    camera_rig_target_slack_reset(camera_system.current);
    return true;
}

bool action_camera_target_path_points(unsigned char mode, int path,
                                      unsigned short count,
                                      unsigned short loops, unsigned char cut,
                                      unsigned char exit_cut,
                                      unsigned char exit_begin_from)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    CameraRequest request;
    request.path = (CameraPathPoint *)(map_file_base() + path);
    request.path_count = count;
    request.path_loops = loops;
    request.target_kind = CAMERA_TARGET_PATH_POINTS;
    request.cut = cut;
    request.exit_cut = exit_cut;
    request.exit_begin_from = exit_begin_from;
    camera_rig_request(camera_system.current, &request, CAMERA_MODE_TARGET);
    camera_rig_target_slack_reset(camera_system.current);
    return true;
}

bool action_camera_target_path_width(unsigned char mode, int path,
                                     unsigned short count, float width,
                                     unsigned short loops, unsigned char cut,
                                     unsigned char exit_cut,
                                     unsigned char exit_begin_from)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    CameraRequest request;
    request.path = (CameraPathPoint *)(map_file_base() + path);
    request.path_count = count;
    request.path_loops = loops;
    request.width = width;
    request.target_kind = CAMERA_TARGET_PATH_WIDTH;
    request.cut = cut;
    request.exit_cut = exit_cut;
    request.exit_begin_from = exit_begin_from;
    camera_rig_request(camera_system.current, &request, CAMERA_MODE_TARGET);
    camera_rig_target_slack_reset(camera_system.current);
    return true;
}

bool action_camera_target_subject_space(float x, float y, float z, float look_x,
                                        float look_y, float look_z,
                                        unsigned char cut,
                                        unsigned char exit_cut,
                                        unsigned char exit_begin_from,
                                        unsigned char mode)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    CameraRequest request;
    request.point.x = x;
    request.point.y = y;
    request.point.z = z;
    request.point.w = 1.0F;
    request.look_at.x = look_x;
    request.look_at.y = look_y;
    request.look_at.z = look_z;
    request.look_at.w = 1.0F;
    request.target_kind = CAMERA_TARGET_SUBJECT_SPACE;
    request.cut = cut;
    request.exit_cut = exit_cut;
    request.exit_begin_from = exit_begin_from;
    camera_rig_request(camera_system.current, &request, CAMERA_MODE_TARGET);
    camera_rig_target_slack_reset(camera_system.current);
    return true;
}

bool action_camera_target_unit_space(unsigned char mode, unsigned char family,
                                     unsigned short kind, unsigned char number,
                                     float x, float y, float z,
                                     unsigned char cut, unsigned char exit_cut,
                                     unsigned char exit_begin_from)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    unsigned char unit = unit_find(family, kind, number);
    if (unit < UNITS) {
        CameraRequest request;
        request.point.x = x;
        request.point.y = y;
        request.point.z = z;
        request.point.w = 1.0F;
        request.target_kind = CAMERA_TARGET_UNIT_SPACE;
        request.cut = cut;
        request.exit_cut = exit_cut;
        request.unit = unit;
        request.exit_begin_from = exit_begin_from;
        camera_rig_request(camera_system.current, &request, CAMERA_MODE_TARGET);
        camera_rig_target_slack_reset(camera_system.current);
    }
    return true;
}

bool action_camera_target_crowd(unsigned char mode, float x, float y, float z,
                                unsigned char cut, unsigned char exit_cut,
                                unsigned char exit_begin_from)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    CameraRequest request;
    request.point.x = x;
    request.point.y = y;
    request.point.z = z;
    request.point.w = 1.0F;
    matrix_push(&map_frames[map_frame_current].to_world);
    matrix_current_transform_point_in_place(&request.point.x);
    matrix_pop(1);
    request.target_kind = CAMERA_TARGET_CROWD;
    request.cut = cut;
    request.exit_cut = exit_cut;
    request.exit_begin_from = exit_begin_from;
    camera_rig_request(camera_system.current, &request, CAMERA_MODE_TARGET);
    camera_rig_target_slack_reset(camera_system.current);
    return true;
}

bool action_camera_target_path_crowd(unsigned char mode, int path,
                                     unsigned short count, float width,
                                     unsigned short loops, unsigned char cut,
                                     unsigned char exit_cut,
                                     unsigned char exit_begin_from)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    CameraRequest request;
    request.path = (CameraPathPoint *)(map_file_base() + path);
    request.path_count = count;
    request.path_loops = loops;
    request.width = width;
    request.target_kind = CAMERA_TARGET_PATH_CROWD;
    request.cut = cut;
    request.exit_cut = exit_cut;
    request.exit_begin_from = exit_begin_from;
    camera_rig_request(camera_system.current, &request, CAMERA_MODE_TARGET);
    camera_rig_target_slack_reset(camera_system.current);
    return true;
}

bool action_camera_slack_set(unsigned char mode, float target, float eye)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    camera_rig_target_slack_set(camera_system.current, target, eye);
    return true;
}

bool action_ryu_request_script_allowed_set(unsigned char mode,
                                           unsigned char value)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    ryu_request_script_allowed = value;
    return true;
}

bool action_camera_subject_set(unsigned char family, unsigned short kind,
                               unsigned char mode, unsigned char number,
                               unsigned char unused)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    unsigned char unit = unit_find(family, kind, number);
    if (unit < UNITS) {
        camera_subject_set(&units[unit], CAMERA_SUBJECT_FOCUS_PART);
    }
    return true;
}

bool action_camera_subject_reset(unsigned char mode)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    camera_subject_reset();
    return true;
}

bool action_camera_program_run(unsigned char mode, int label)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    // @hack spelling: low and high are read before the request is filled, not
    // in camera_program_between's arguments
    FileAddress low =
        (FileAddress)loaded_files[LOADED_MAP_FILES + map_frame_current].data;
    FileAddress high =
        (FileAddress)loaded_files[LOADED_MAP_FILES + map_frame_current + 1]
            .data;
    CameraRequest request;
    request.unk_02 = 1;
    request.index = label;
    request.flags = CAMERA_REQUEST_LABEL;
    request.program = camera_program_between(low, high);
    camera_rig_request(camera_system.current, &request, CAMERA_MODE_SCRIPT);
    if (camera_rig_is_used(camera_system.current)) {
        camera_system.rigs[camera_system.current].modes.script.unit = 0;
    }
    return true;
}

// @hack link: action_camera_program_run and action_camera_script_exit_set are
// written out, not called. this holds in place the code of this function and
// its callers
bool action_camera_program_run_exit(unsigned char mode, int label,
                                    unsigned char script_exit)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    // @hack spelling: low and high are read before the request is filled, not
    // in camera_program_between's arguments
    FileAddress low =
        (FileAddress)loaded_files[LOADED_MAP_FILES + map_frame_current].data;
    FileAddress high =
        (FileAddress)loaded_files[LOADED_MAP_FILES + map_frame_current + 1]
            .data;
    CameraRequest request;
    request.unk_02 = 1;
    request.index = label;
    request.flags = CAMERA_REQUEST_LABEL;
    request.program = camera_program_between(low, high);
    camera_rig_request(camera_system.current, &request, CAMERA_MODE_SCRIPT);
    if (camera_rig_is_used(camera_system.current)) {
        camera_system.rigs[camera_system.current].modes.script.unit = 0;
    }
    int current = camera_system.current;
    if (camera_rig_is_used(current) && script_exit < CAMERA_SCRIPT_EXITS) {
        camera_system.rigs[current].modes.script.exit = script_exit;
    }
    return true;
}

bool action_camera_script_exit_set(unsigned char mode,
                                   unsigned char script_exit)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    int current = camera_system.current;
    if (camera_rig_is_used(current) && script_exit < CAMERA_SCRIPT_EXITS) {
        camera_system.rigs[current].modes.script.exit = script_exit;
    }
    return true;
}

bool action_camera_script_run(int index, unsigned char mode)
{
    bool done = false;
    int count = 0;
    unsigned int *words = map_sections[MAP_SECTION_CAMERA_SCRIPT];
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    while (*words != EVENT_END && !done) {
        // @hack spelling: the switch advances words past the opcode and the
        // default case backs up one word. each case could advance words itself
        //
        // @hack redundant: the loop runs only while done is false, so the
        // assignments of false below have no effect
        switch (*words++) {
        case EVENT_ACTION_CAMERA_TARGET_EYE: {
            float x = *(float *)words++;
            float y = *(float *)words++;
            float z = *(float *)words++;
            unsigned char cut = (unsigned char)*words++;
            unsigned char exit_cut = (unsigned char)*words++;
            unsigned char exit_begin_from = (unsigned char)*words++;
            if (index == count++) {
                done = action_camera_target_eye(mode, x, y, z, cut, exit_cut,
                                                exit_begin_from);
            }
            break;
        }
        case EVENT_ACTION_CAMERA_TARGET_EYE_TARGET: {
            float x = *(float *)words++;
            float y = *(float *)words++;
            float z = *(float *)words++;
            float look_x = *(float *)words++;
            float look_y = *(float *)words++;
            float look_z = *(float *)words++;
            unsigned char cut = (unsigned char)*words++;
            unsigned char exit_cut = (unsigned char)*words++;
            unsigned char exit_begin_from = (unsigned char)*words++;
            if (index == count++) {
                done = action_camera_target_eye_target(
                    mode, x, y, z, look_x, look_y, look_z, cut, exit_cut,
                    exit_begin_from);
            }
            break;
        }
        case EVENT_ACTION_CAMERA_TARGET_EYE_ORBIT: {
            float x = *(float *)words++;
            float y = *(float *)words++;
            float z = *(float *)words++;
            unsigned char cut = (unsigned char)*words++;
            unsigned char exit_cut = (unsigned char)*words++;
            unsigned char exit_begin_from = (unsigned char)*words++;
            if (index == count++) {
                done = action_camera_target_eye_orbit(
                    mode, x, y, z, cut, exit_cut, exit_begin_from);
            }
            break;
        }
        case EVENT_ACTION_CAMERA_TARGET_EYE_WIDTH: {
            float x = *(float *)words++;
            float y = *(float *)words++;
            float z = *(float *)words++;
            float width = *(float *)words++;
            unsigned char cut = (unsigned char)*words++;
            unsigned char exit_cut = (unsigned char)*words++;
            unsigned char exit_begin_from = (unsigned char)*words++;
            if (index == count++) {
                done = action_camera_target_eye_width(
                    mode, x, y, z, width, cut, exit_cut, exit_begin_from);
            }
            break;
        }
        case EVENT_ACTION_CAMERA_TARGET_ORBIT: {
            int angles[2];
            angles[0] = angle_from_degrees_by_reciprocal(*(float *)words++);
            angles[1] = angle_from_degrees_by_reciprocal(*(float *)words++);
            float distance = *(float *)words++;
            unsigned char cut = (unsigned char)*words++;
            unsigned char exit_cut = (unsigned char)*words++;
            unsigned char exit_begin_from = (unsigned char)*words++;
            if (index == count++) {
                done = action_camera_target_orbit(mode, angles[0], angles[1],
                                                  distance, cut, exit_cut,
                                                  exit_begin_from);
            }
            break;
        }
        case EVENT_ACTION_CAMERA_TARGET_PATH: {
            int path = *words++;
            unsigned short path_count = (unsigned short)*words++;
            unsigned short loops = (unsigned short)*words++;
            unsigned char cut = (unsigned char)*words++;
            unsigned char exit_cut = (unsigned char)*words++;
            unsigned char exit_begin_from = (unsigned char)*words++;
            if (index == count++) {
                action_camera_target_path(mode, path, path_count, loops, cut,
                                          exit_cut, exit_begin_from);
                done = false;
            }
            break;
        }
        case EVENT_ACTION_CAMERA_TARGET_PATH_POINTS: {
            int path = *words++;
            unsigned short path_count = (unsigned short)*words++;
            unsigned short loops = (unsigned short)*words++;
            unsigned char cut = (unsigned char)*words++;
            unsigned char exit_cut = (unsigned char)*words++;
            unsigned char exit_begin_from = (unsigned char)*words++;
            if (index == count++) {
                action_camera_target_path_points(mode, path, path_count, loops,
                                                 cut, exit_cut,
                                                 exit_begin_from);
                done = false;
            }
            break;
        }
        case EVENT_ACTION_CAMERA_TARGET_PATH_WIDTH: {
            int path = *words++;
            unsigned short path_count = (unsigned short)*words++;
            float width = *(float *)words++;
            unsigned short loops = (unsigned short)*words++;
            unsigned char cut = (unsigned char)*words++;
            unsigned char exit_cut = (unsigned char)*words++;
            unsigned char exit_begin_from = (unsigned char)*words++;
            if (index == count++) {
                action_camera_target_path_width(mode, path, path_count, width,
                                                loops, cut, exit_cut,
                                                exit_begin_from);
                done = false;
            }
            break;
        }
        case EVENT_ACTION_CAMERA_TARGET_SUBJECT_SPACE: {
            float x = *(float *)words++;
            float y = *(float *)words++;
            float z = *(float *)words++;
            float look_x = *(float *)words++;
            float look_y = *(float *)words++;
            float look_z = *(float *)words++;
            unsigned char cut = (unsigned char)*words++;
            unsigned char exit_cut = (unsigned char)*words++;
            unsigned char exit_begin_from = (unsigned char)*words++;
            if (index == count++) {
                action_camera_target_subject_space(x, y, z, look_x, look_y,
                                                   look_z, cut, exit_cut,
                                                   exit_begin_from, mode);
                done = false;
            }
            break;
        }
        case EVENT_ACTION_CAMERA_TARGET_UNIT_SPACE: {
            unsigned char family = (unsigned char)*words++;
            unsigned short kind = (unsigned short)*words++;
            unsigned char number = (unsigned char)*words++;
            float x = *(float *)words++;
            float y = *(float *)words++;
            float z = *(float *)words++;
            unsigned char cut = (unsigned char)*words++;
            unsigned char exit_cut = (unsigned char)*words++;
            unsigned char exit_begin_from = (unsigned char)*words++;
            // @bug logic: the test uses unit number instead of the requested
            // index. this action runs whenever its unit number matches its
            // position in the script
            if (number == count++) {
                action_camera_target_unit_space(mode, family, kind, number, x,
                                                y, z, cut, exit_cut,
                                                exit_begin_from);
                done = false;
            }
            break;
        }
        case EVENT_ACTION_CAMERA_TARGET_CROWD: {
            float x = *(float *)words++;
            float y = *(float *)words++;
            float z = *(float *)words++;
            unsigned char cut = (unsigned char)*words++;
            unsigned char exit_cut = (unsigned char)*words++;
            unsigned char exit_begin_from = (unsigned char)*words++;
            if (index == count++) {
                action_camera_target_crowd(mode, x, y, z, cut, exit_cut,
                                           exit_begin_from);
                done = false;
            }
            break;
        }
        case EVENT_ACTION_CAMERA_TARGET_PATH_CROWD: {
            int path = *words++;
            unsigned short path_count = (unsigned short)*words++;
            float width = *(float *)words++;
            unsigned short loops = (unsigned short)*words++;
            unsigned char cut = (unsigned char)*words++;
            unsigned char exit_cut = (unsigned char)*words++;
            unsigned char exit_begin_from = (unsigned char)*words++;
            if (index == count++) {
                action_camera_target_path_crowd(mode, path, path_count, width,
                                                loops, cut, exit_cut,
                                                exit_begin_from);
                done = false;
            }
            break;
        }
        case EVENT_ACTION_CAMERA_SLACK_SET: {
            float target = *(float *)words++;
            float eye = *(float *)words++;
            if (index == count++) {
                action_camera_slack_set(mode, target, eye);
                done = false;
            }
            break;
        }
        case EVENT_ACTION_RYU_REQUEST_SCRIPT_ALLOWED_SET: {
            unsigned char value = (unsigned char)*words++;
            if (index == count++) {
                action_ryu_request_script_allowed_set(mode, value);
                done = false;
            }
            break;
        }
        case EVENT_ACTION_CAMERA_SUBJECT_SET: {
            unsigned char family = (unsigned char)*words++;
            unsigned short kind = (unsigned short)*words++;
            unsigned char number = (unsigned char)*words++;
            unsigned char unused = (unsigned char)*words++;
            // @bug logic: comparing the unit number to count ignores the
            // requested index, as in EVENT_ACTION_CAMERA_TARGET_UNIT_SPACE
            if (number == count++) {
                action_camera_subject_set(family, kind, mode, number, unused);
                done = false;
            }
            break;
        }
        case EVENT_ACTION_CAMERA_SUBJECT_RESET:
            if (index == count++) {
                action_camera_subject_reset(mode);
                done = false;
            }
            break;
        case EVENT_ACTION_CAMERA_PROGRAM_RUN: {
            int label = *words++;
            if (index == count++) {
                done = action_camera_program_run(mode, label);
            }
            break;
        }
        case EVENT_ACTION_CAMERA_PROGRAM_RUN_EXIT: {
            int label = *words++;
            unsigned char script_exit = (unsigned char)*words++;
            // @bug logic: this and the next case never compare index, and
            // their actions aren't counted. each runs in every walk that
            // reaches it
            action_camera_program_run_exit(mode, label, script_exit);
            done = false;
            break;
        }
        case EVENT_ACTION_CAMERA_SCRIPT_EXIT_SET: {
            unsigned char script_exit = (unsigned char)*words++;
            action_camera_script_exit_set(mode, script_exit);
            done = false;
            break;
        }
        default:
            words--;
            break;
        }
    }
    return done;
}

bool action_camera_shake_at(unsigned char mode, int shake, float x, float y,
                            float z)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    Vector origin;
    origin.x = x;
    origin.y = y;
    origin.z = z;
    origin.w = 1.0F;
    camera_rig_shake_at(camera_system.current, shake, &origin.x);
    return true;
}

bool action_camera_waves_set(float x, float y, float z, unsigned char placed,
                             int mask, int period, int steps, float amplitude,
                             float scale_from, float scale_to, float jitter,
                             unsigned char mode)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    CameraWaveSettings waves;
    if (placed) {
        waves.origin.x = x;
        waves.origin.y = y;
        waves.origin.z = z;
        waves.origin.w = 1.0F;
    } else {
        waves.origin.x = 0.0F;
        waves.origin.y = 0.0F;
        waves.origin.z = 0.0F;
        waves.origin.w = 0.0F;
    }
    waves.mask = mask;
    waves.period = period;
    waves.steps = steps;
    waves.amplitude = amplitude;
    waves.scale_from = scale_from;
    waves.scale_to = scale_to;
    waves.jitter = jitter;
    camera_rig_waves_set(camera_system.current, &waves);
    return true;
}
