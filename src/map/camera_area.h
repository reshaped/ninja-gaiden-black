// entering a camera area selects a view based on where the player crossed the
// boundary
#ifndef MAP_CAMERA_AREA_H
#define MAP_CAMERA_AREA_H

#include "camera/request.h"

// an area begins with one or more boxes. entering any box activates the area.
// each part then gives a smaller box or PART_ANYWHERE followed by movement
// tests, camera requests and settings. commands and operands take one word each
//
// boxes use a corner and size in map coordinates, three floats each. rotated
// boxes add x, y, z angles in degrees and turn about the corner in y, x, z
// order
#define CAMERA_AREA_COMMAND_BOX 0x84000001
#define CAMERA_AREA_COMMAND_TURNED_BOX 0x84000002
#define CAMERA_AREA_COMMAND_PART_BOX 0x84000003
#define CAMERA_AREA_COMMAND_PART_TURNED_BOX 0x84000004
#define CAMERA_AREA_COMMAND_PART_ANYWHERE 0x84000005
// each move test takes one operand. a failed test skips the next request and
// its settings. a passing test cancels the skip
#define CAMERA_AREA_COMMAND_IF_MOVE 0x84000006
#define CAMERA_AREA_COMMAND_IF_MOVE_SUBCLASS 0x84000007
// compare against unit_move_action
#define CAMERA_AREA_COMMAND_IF_ACTION 0x84000008
#define CAMERA_AREA_COMMAND_IF_MOVE_CLASS 0x84000009
#define CAMERA_AREA_COMMAND_UNLESS_MOVE 0x8400000a
#define CAMERA_AREA_COMMAND_UNLESS_MOVE_SUBCLASS 0x8400000b
#define CAMERA_AREA_COMMAND_UNLESS_ACTION 0x8400000c
#define CAMERA_AREA_COMMAND_UNLESS_MOVE_CLASS 0x8400000d
// each target request ends with cut, exit_cut and exit_begin_from after the
// operands listed here. points and look_at use map coordinates unless specified
#define CAMERA_AREA_COMMAND_EYE 0x8400000e // point
#define CAMERA_AREA_COMMAND_EYE_TARGET 0x8400000f // point and look_at
#define CAMERA_AREA_COMMAND_EYE_ORBIT 0x84000010 // point
#define CAMERA_AREA_COMMAND_EYE_WIDTH 0x84000011 // point and width
// x and y angles in degrees, then orbit distance. rotate the map's +z axis
// about y then x
#define CAMERA_AREA_COMMAND_ORBIT 0x84000012
// path offset from map_file_base, path_count and path_loops
#define CAMERA_AREA_COMMAND_PATH 0x84000013
#define CAMERA_AREA_COMMAND_PATH_POINTS 0x84000014
// insert width before path_loops
#define CAMERA_AREA_COMMAND_PATH_WIDTH 0x84000015
// point and look_at in subject coordinates
#define CAMERA_AREA_COMMAND_SUBJECT_SPACE 0x84000016
// family, kind, number and a point relative to the unit. skip the request if
// unit_find fails
#define CAMERA_AREA_COMMAND_UNIT_SPACE 0x84000017
#define CAMERA_AREA_COMMAND_CROWD 0x84000018 // point
// same operands as CAMERA_AREA_COMMAND_PATH_WIDTH
#define CAMERA_AREA_COMMAND_PATH_CROWD 0x84000019
// target_slack and eye_slack (camera/mode.h)
#define CAMERA_AREA_COMMAND_SLACK 0x8400001a
// switch to CAMERA_MODE_FOLLOW, no operands
#define CAMERA_AREA_COMMAND_FOLLOW 0x8400001b
#define CAMERA_AREA_COMMAND_PAD 0x8400001c // camera_pad_allowed's value
// subject's family, kind and number, then one unused word
#define CAMERA_AREA_COMMAND_SUBJECT 0x8400001d
#define CAMERA_AREA_COMMAND_SUBJECT_RESET 0x8400001e
#define CAMERA_AREA_COMMAND_END 0x8400001f // the end of the whole list

#define CAMERA_AREA_STEP_NONE 0
#define CAMERA_AREA_STEP_RESTORE 1 // go back to CAMERA_MODE_FOLLOW
#define CAMERA_AREA_STEP_FOLLOW 2 // start CAMERA_MODE_FOLLOW anew
#define CAMERA_AREA_STEP_GIVE 3 // submit a target request

// sentinel between map_space_reset and the next camera_areas_run
#define CAMERA_AREA_RESET 0xff

struct CameraAreaRequest {
    CameraRequest request;
    const unsigned int *command; // source command
    unsigned char step; // a CAMERA_AREA_STEP_
    unsigned char unk_75; // always zero
};

extern CameraAreaRequest camera_area_request;
// one-based index in file order. 0 means outside all areas.
// CAMERA_AREA_RESET clears the request and skips lookup for one step
extern unsigned char camera_area;
// first command of the selected part, or null
extern unsigned int *camera_area_commands;
// last command accepted by the rig, or null
extern const unsigned int *camera_area_command_taken;
// suspend both area requests and manual camera control
extern unsigned char camera_areas_paused;
// previous pause state, unused
extern unsigned char camera_areas_paused_before;
// the area can allow manual control, but a pause still overrides it
extern unsigned char camera_pad_allowed;

// when areas overlap, stay in the current one or choose the first in file
// order. select a part only on entry. missing all parts leaves the area
// inactive until the player exits and re-enters
//
// scan from that part through the remaining parts. queue the first eligible
// request and stop at the second. leaving all areas restores manual control and
// undoes the request
//
// the first run after map_space_reset only sets up the camera. it targets the
// player in start mode if reach_room is ROOM_NONE and follow mode otherwise.
// with map_entrance set to MAP_NONE it keeps the subject and skips start mode
void camera_areas_run(void);
// ignore repeat commands unless a pause or pad_control_in_move delayed the
// request. delayed requests always run when control returns
//
// a delayed restore can cancel a newly entered area until the next entry,
// unless that area has already made a request
void camera_area_request_step(void);
// camera_pad_allowed, or 0 while camera_areas_paused is set
unsigned char camera_pad_is_allowed(void);

#endif
