// each camera script controls four tracks. eye and target use positions. roll
// and field of view use scalar values. each track runs its own sequence of
// timed moves
#ifndef CAMERA_TRACK_H
#define CAMERA_TRACK_H

#include "math/matrix.h"
#include "math/vector.h"

struct CameraRig;

// how the camera track moves during one leg
enum CameraTrackKind {
    CAMERA_TRACK_NONE, // nowhere: the leg has ended
    CAMERA_TRACK_HOLD, // to one point, for a leg of one step
    CAMERA_TRACK_LINE, // along a line
    CAMERA_TRACK_KEYS, // from key to key
    CAMERA_TRACK_CURVE, // along a curve through the two controls
    CAMERA_TRACK_BEZIER, // along a Bezier by the two controls
    CAMERA_TRACK_UNIT // along with a unit's point
};

// how a leg eases over its steps
enum CameraTrackEase {
    CAMERA_TRACK_EASE_LINEAR,
    CAMERA_TRACK_EASE_IN,
    CAMERA_TRACK_EASE_OUT,
    CAMERA_TRACK_EASE_IN_OUT
};

// each command starts with a 16-bit opcode and a 16-bit length in words. the
// arguments below follow that header. a point takes three floats on a point
// track and one float on a value track. all other arguments take one word.
//
// a value track skips CAMERA_TRACK_COMMAND_FOLLOW,
// CAMERA_TRACK_COMMAND_BEZIER_ON and CAMERA_TRACK_COMMAND_AIM. opcodes at or
// above CAMERA_TRACK_COMMANDS end the program
enum CameraTrackCommand {
    CAMERA_TRACK_COMMAND_STOP, // end the leg
    CAMERA_TRACK_COMMAND_HOLD, // a point: go there, for a step
    // steps, a CameraTrackEase and two points: a line from one to the other
    CAMERA_TRACK_COMMAND_LINE,
    // steps, a CameraTrackEase and four points: a curve through them
    CAMERA_TRACK_COMMAND_CURVE,
    // follow a unit part. arguments are steps, unit index and part number
    CAMERA_TRACK_COMMAND_FOLLOW,
    // steps, a CameraTrackEase and a point: a line there from the pose
    CAMERA_TRACK_COMMAND_LINE_ON,
    // a CameraTrackKeysCommand: from key to key. by a shipped bug, a value
    // track that reaches one hangs the game
    CAMERA_TRACK_COMMAND_KEYS,
    // steps, a CameraTrackEase, a control and an end: a Bezier from the pose to
    // the end. it starts off the way the pose last moved
    CAMERA_TRACK_COMMAND_BEZIER_ON,
    CAMERA_TRACK_COMMAND_8, // both tracks skip the encoded length
    CAMERA_TRACK_COMMAND_WAIT, // steps: run no command for that many
    // aim the target for steps - 1 updates. ignored by the eye track
    CAMERA_TRACK_COMMAND_AIM,
    CAMERA_TRACK_COMMANDS
};

// CameraTrackKey's flags. a track moves on to the next key only from a key with
// one of these bits set. a command's only key needs none
#define CAMERA_TRACK_KEY_PLACES 0xf00000

struct CameraTrackKey {
    // @hack type: flags also reads the whole first word of the key. the code
    // only needs a test of unk_2
    union {
        unsigned int flags;
        struct {
            short step; // final step of the leg ending here
            short unk_2;
        };
    };
    // the distance from the key before, in 128ths of a world unit
    unsigned int length : 22;
    unsigned int unk_4_22 : 10;
    char unk_8[8];
    float position[3]; // in the script's space
    char unk_1c[4];
};

// the command updates its keys in place. supply at least two keys and a
// final key with step >= steps or the track reads past the array
struct CameraTrackKeysCommand {
    short code;
    short length; // in words, its keys included
    int steps;
    short count;
    unsigned char from_driven; // 1 to put the first key where the pose is
    unsigned char prepared; // 1 once the command has run
    CameraTrackKey keys[1]; // count of them
};

// move the eye or target through points in script space. if the script follows
// no unit, first apply the current map frame's to_world matrix to command
// points. key positions skip that transform
struct CameraPointTrack {
    float start[4]; // the leg's points
    float control_1[4];
    float control_2[4];
    float end[4];
    float point[4]; // where the leg is, in the script's space
    char unk_50[0x20];
    Matrix *space; // the script's space, or null for the base matrix
    // each of these four points to one of the leg's points
    float *from;
    float *to;
    float *control_1_at;
    float *control_2_at;
    float *driven; // the pose's point, and pose_before's
    float *driven_before;
    int kind; // a CameraTrackKind
    int kind_before; // the last leg's. nothing reads it
    int ease; // a CameraTrackEase
    int steps; // the leg ends once step is past steps
    int step;
    int substep; // the part of step already run, always 0
    int wait; // the steps left before the next command
    int wait_count; // wait drops by 1 once in this many steps, always 1
    int aim_steps; // the steps left to aim. meanwhile point goes unused
    int aim_count; // steps per aim_steps decrement, always 1
    // 1 if CAMERA_SCRIPT_COMMAND_TRACK_START_AT started it. nothing reads it
    int program_by_address;
    Vector *unit_point; // CAMERA_TRACK_UNIT's
    int *pc; // the next command, or null for no program
    CameraRig *rig;
    int keys_passed; // nothing reads it
    CameraTrackKey *from_key; // the two keys the leg lies between
    CameraTrackKey *to_key;
    float length; // of the keys passed. nothing reads it
    CameraTrackKey *keys; // the leg's first key. nothing reads it
    CameraTrackKeysCommand *keys_command;
};

// what moves the pose's roll or its field of view, in degrees
struct CameraValueTrack {
    float start; // where a CAMERA_TRACK_COMMAND_LINE_ON leg starts
    char unk_04[0xc];
    float pose_value; // the pose's value and pose_before's, in degrees
    float pose_value_before;
    float value; // where the leg is
    float *from;
    float *to;
    float *control_1_at;
    float *control_2_at;
    float *driven; // &pose_value and &pose_value_before
    float *driven_before;
    // the members from here to pc are as CameraPointTrack's
    int kind;
    int ease;
    int steps;
    int step;
    int substep;
    int wait;
    int wait_count;
    int program_by_address;
    int *pc;
    char unk_58[4];
};

// run commands until a wait or the end, then sample the active leg. set
// driven and driven_before first. point tracks also need rig. without an
// active leg return zero and leave the output unchanged

// by a shipped bug, it returns 1 with point left as it was while the leg is at
// a key without CAMERA_TRACK_KEY_PLACES
int point_track_step(CameraPointTrack *track);
int value_track_step(CameraValueTrack *track);

#endif
