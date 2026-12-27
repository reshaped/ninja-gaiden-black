// request scripts run to completion and select the next mode. camera scripts
// advance four tracks one step at a time in CAMERA_MODE_SCRIPT
#ifndef CAMERA_SCRIPT_H
#define CAMERA_SCRIPT_H

#include "camera/track.h"
#include "math/matrix.h"

struct CameraRig;
struct CameraScriptProgram;
struct Unit;

// how many spheres REQUEST_SCRIPT_TEST_SPHERES_CLEAR's mask can name
#define REQUEST_SCRIPT_MASK_SPHERES 5
#define REQUEST_SCRIPT_SPHERE_UNTESTED (-1)
// CameraRequestScript's label after REQUEST_SCRIPT_COMMAND_END
#define REQUEST_SCRIPT_NO_LABEL 0xffff

struct CameraRequestScript {
    int *pc; // the next command
    int *start; // the first command. nothing reads it
    struct CameraScriptProgram *program; // the model's camera scripts
    struct Unit *unit; // whose model the script is of
    // the label last asked for, or REQUEST_SCRIPT_NO_LABEL. a run that neither
    // asks for a label nor stops at REQUEST_SCRIPT_COMMAND_END leaves it
    unsigned short label;
    unsigned short random; // this run's one draw, from 0 to RAND_MAX
    // one entry per masked sphere. 0 means clear, 1 means blocked,
    // REQUEST_SCRIPT_SPHERE_UNTESTED means no probe ran
    char spheres[REQUEST_SCRIPT_MASK_SPHERES];
    char depth; // how many tests are open
    char skip_depth; // the depth of the test being skipped, or 0
    char pad_1b;
};

// high halfword holds the opcode, low halfword the operand. an opcode at or
// above REQUEST_SCRIPT_COMMANDS stops the script. skipped branches suppress
// requests and assignments
enum RequestScriptCommand {
    // a label: ask for CAMERA_MODE_SCRIPT from there, and stop
    REQUEST_SCRIPT_COMMAND_ASK_SCRIPT,
    REQUEST_SCRIPT_COMMAND_ASK_IDLE, // ask for CAMERA_MODE_IDLE, and stop
    // if the RequestScriptTest fails, skip to the matching
    // REQUEST_SCRIPT_COMMAND_ELSE or REQUEST_SCRIPT_COMMAND_END_IF
    REQUEST_SCRIPT_COMMAND_IF,
    REQUEST_SCRIPT_COMMAND_ELSE, // the other branch of the innermost test
    // close the innermost test. with none open, stop
    REQUEST_SCRIPT_COMMAND_END_IF,
    // a CameraScriptExit: how the rig's camera script is to end. any other
    // number stops the script
    REQUEST_SCRIPT_COMMAND_SET_EXIT,
    // stop without making a request, even in a skipped branch
    REQUEST_SCRIPT_COMMAND_END,
    REQUEST_SCRIPT_COMMANDS
};

// branch arguments follow the opcode. numbers, masks and quarter turns occupy
// the low half of a word. quarter turns count from +x toward +z
//
// sphere centres are relative to the unit's focus point. a clear sphere
// needs an unobstructed line to that point and no intersecting surfaces or
// VOLUME_CAMERA_FLOOR within its radius. passable meshes are ignored
enum RequestScriptTest {
    // a mask: the spheres its bits name are all clear, turned with the subject.
    // by a shipped bug, a sphere blocked only by a surface it touches passes
    // the whole test, and the spheres after it go untested
    REQUEST_SCRIPT_TEST_SPHERES_CLEAR,
    // pass if the shared draw is below this percentage. the script draws
    // once per run
    REQUEST_SCRIPT_TEST_CHANCE,
    // a quarter: the turn from the way the camera looks to the way the unit
    // faces. by a shipped bug, most turns come out wrong while the camera looks
    // straight up or down
    REQUEST_SCRIPT_TEST_CAMERA_QUARTER,
    REQUEST_SCRIPT_TEST_TOUCHING, // 1 or 0: whether the unit touches another
    // a quarter: the turn from the way the unit faces to the unit it touches.
    // a unit that touches none fails
    REQUEST_SCRIPT_TEST_TOUCHED_QUARTER,
    // test request_script_spheres[index] after rotating with the unit.
    // valid indices run from 0 through 51
    REQUEST_SCRIPT_TEST_SPHERE_CLEAR,
    // a centre and a radius, four floats: that sphere is clear, turned with the
    // unit
    REQUEST_SCRIPT_TEST_GIVEN_SPHERE_CLEAR,
    // the same, but a passable mesh blocks it too
    REQUEST_SCRIPT_TEST_GIVEN_SPHERE_CLEAR_ANY,
    REQUEST_SCRIPT_TESTS
};

extern CameraRequestScript camera_request_script;

// run the model's request script with unit as the subject. a null script
// changes nothing. idle mode and the END command restore unit 0 as subject.
// the caller must supply a model file and a valid script index
void camera_request_script_run(struct Unit *unit, struct CameraRig *rig,
                               unsigned short index);
// return 0 for an inactive rig or a player request during CAMERA_MODE_SCRIPT
int camera_rig_run_request_script(int index, struct Unit *unit,
                                  unsigned short script);

struct UnitKey {
    unsigned short kind;
    unsigned char family;
    unsigned char number;
};

// entry points and programs for the four tracks
struct CameraScriptProgram {
    int label_count;
    int **labels;
    int target_program_count;
    int **target_programs;
    int eye_program_count;
    int **eye_programs;
    int roll_program_count;
    int **roll_programs;
    int fov_program_count;
    int **fov_programs;
};

// initial pose and cut on return to follow mode
enum CameraScriptExit {
    CAMERA_SCRIPT_EXIT_GOAL, // CAMERA_BEGIN_GOAL
    CAMERA_SCRIPT_EXIT_POSE, // CAMERA_BEGIN_POSE
    CAMERA_SCRIPT_EXIT_GOAL_CUT, // CAMERA_BEGIN_GOAL, cut
    CAMERA_SCRIPT_EXIT_SUBJECT, // CAMERA_BEGIN_SUBJECT
    CAMERA_SCRIPT_EXIT_SUBJECT_CUT, // CAMERA_BEGIN_SUBJECT, cut
    CAMERA_SCRIPT_EXIT_NEVER, // the script doesn't end
    CAMERA_SCRIPT_EXIT_AIM_TARGET, // CAMERA_BEGIN_AIM_TARGET
    CAMERA_SCRIPT_EXIT_AIM_TARGET_CUT, // CAMERA_BEGIN_AIM_TARGET, cut
    CAMERA_SCRIPT_EXITS
};

// substitute the rig's followed unit for an explicit family
#define CAMERA_SCRIPT_FOLLOWED 0xff

// each command starts with a 16-bit opcode and a 16-bit length in words.
// points, pivots and offsets take three floats. units take three words
// (family, kind, number). other arguments take one word. angles rotate about
// Y. opcodes >= CAMERA_SCRIPT_COMMANDS end the command stream
enum CameraScriptCommand {
    CAMERA_SCRIPT_COMMAND_SPACE_BASE, // place the space at the base matrix
    // a point and an angle: place the space at the point, turned
    CAMERA_SCRIPT_COMMAND_SPACE_PLACE,
    // a pivot, an angle and an offset: move the space from the base matrix by
    // the offset, then turn it about the pivot. the pivot is measured from the
    // moved space
    CAMERA_SCRIPT_COMMAND_SPACE_OFFSET_TURN,
    // the same arguments: turn the space from the base matrix about the pivot,
    // then move it by the offset along its turned axes
    CAMERA_SCRIPT_COMMAND_SPACE_TURN_OFFSET,
    // place the script's coordinate system on the specified unit and follow it.
    // leave the space unchanged if the unit is missing
    CAMERA_SCRIPT_COMMAND_SPACE_UNIT,
    CAMERA_SCRIPT_COMMAND_SPACE_LIVE, // a number: set space_live
    CAMERA_SCRIPT_COMMAND_FOLLOW_UNIT, // a unit: follow it, there or not
    CAMERA_SCRIPT_COMMAND_7, // skip the encoded command length
    CAMERA_SCRIPT_COMMAND_SET_EXIT, // a CameraScriptExit: set exit
    // a CameraScriptByte and a value: set that one of the rig's script_bytes
    CAMERA_SCRIPT_COMMAND_SET_BYTE,
    CAMERA_SCRIPT_COMMAND_GOTO, // a label: go on from there
    CAMERA_SCRIPT_COMMAND_11, // push and pop the matrix around a skip
    // a CameraScriptTrack and a number: start its program of that number now
    CAMERA_SCRIPT_COMMAND_TRACK_START,
    // steps, a CameraScriptTrack and a program's address: start the track at
    // that program, once the track's wait is over. until the program moves the
    // track, a move still under way starts over and lasts that many steps
    CAMERA_SCRIPT_COMMAND_TRACK_START_AT,
    CAMERA_SCRIPT_COMMAND_WAIT, // steps: set wait
    CAMERA_SCRIPT_COMMANDS
};

enum CameraScriptTrack {
    CAMERA_SCRIPT_TRACK_TARGET,
    CAMERA_SCRIPT_TRACK_EYE,
    CAMERA_SCRIPT_TRACK_ROLL,
    CAMERA_SCRIPT_TRACK_FOV
};

// an index in CameraRig's script_bytes
enum CameraScriptByte {
    CAMERA_SCRIPT_BYTE_UNWALL,
    CAMERA_SCRIPT_BYTE_1,
    CAMERA_SCRIPT_BYTE_2
};

// exceeding this per-step budget ends the script and requests fallback_mode
// on script_exit_rig
#define CAMERA_SCRIPT_PASS_COMMANDS 0x200

// run commands until a wait, then advance all four tracks
struct CameraScript {
    Matrix space; // the tracks' points are in it
    Matrix space_before; // space as script_space_refresh last found it
    CameraPointTrack target_track;
    char pad_15c[4];
    CameraPointTrack eye_track;
    char pad_23c[4];
    CameraValueTrack roll_track;
    CameraValueTrack fov_track;
    // 1 for a space on the rig's followed unit. it is placed there as the
    // script starts, and again each step while space_live is set
    int follows_unit;
    // the steps left to wait, or below 0 once the commands have run out. the
    // tracks then stand still, and the script ends unless its exit is
    // CAMERA_SCRIPT_EXIT_NEVER
    int wait;
    // the steps until wait next counts down. it is always set to 1, so wait
    // counts down once a step
    int wait_count;
    int *pc; // the next command, or null
    CameraScriptProgram *program;
    // unit that requested this camera script, or null for an event or scene.
    // removing the unit ends the script
    struct Unit *unit;
    char unk_310;
    // 1 to carry a point along with the space while its track places nothing.
    // nothing sets it
    unsigned char carry_points;
    char unk_312; // nothing reads it
    char exit; // a CameraScriptExit
    char space_live; // 1 to keep the space on a unit that moves
    char unk_315[0xb];
};

// on exit, restore unit 0 as subject and resume return_mode on script_exit_rig.
// exit determines how the next follow starts
void camera_rig_script_step(struct CameraRig *rig);

#endif
