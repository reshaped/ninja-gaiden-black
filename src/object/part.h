// part commands, part steps and part drives move object parts. a SETUP_COMMANDS
// list runs them (object/command.h)
#ifndef OBJECT_PART_H
#define OBJECT_PART_H

#include "math/angle.h"
#include "math/matrix.h"
#include "math/vector.h"

struct ObjectCommand;
struct ObjectState;
struct Unit;

// the words of a SETUP_COMMAND_PART_STEP
struct PartStep {
    int kind; // a PartStepKind
    int part;
    int unk_8; // nothing reads it
};

// samples by move step. a null pointer means no track for that axis
struct PartTrack {
    float *angles[3]; // about x, y and z, in degrees
    float *offsets[3]; // along x, y and z
};

#define PART_DRIVE_PARTS 16

// a part drive: the velocities, turn speeds and accelerations of up to
// PART_DRIVE_PARTS of an object's parts. each is per step, and a turn is in
// 65536ths of a turn
struct PartDrive {
    Vector unk_0[PART_DRIVE_PARTS]; // nothing reads it
    Vector velocities[PART_DRIVE_PARTS];
    int turn_speeds[PART_DRIVE_PARTS][4]; // about x, y and z
    Vector accelerations[PART_DRIVE_PARTS];
    int turn_accelerations[PART_DRIVE_PARTS][4];
    // its part j is the object's part j + part_offsets[j]
    int part_offsets[PART_DRIVE_PARTS];
    unsigned char used; // 1 from its first part_drive_step until it ends
    char pad_541[3];
    ObjectState *owner; // the state that took it, or null
    int end; // its last step is step end - 1 of the move
    char pad_54c[4];
};

#define PART_DRIVES 32
extern PartDrive part_drives[PART_DRIVES];

// each command takes an opcode and seven words to set one field per part
//
// SET_VELOCITY uses (a * b + c) / (d * e + f) + g with a through g in 16.16
// SET_TURN_SPEED uses words[0] % words[1] + words[2]
//
// both substitute 1 for a zero divisor. if e is PART_DRIVE_RANDOM_FIXED, a
// fresh draw after the check can still give a zero divisor
//
// the remaining setters use words[0] directly, in 16.16 for SET_ACCELERATION
enum PartDriveCommandOp {
    PART_DRIVE_COMMAND_SET_VELOCITY_X,
    PART_DRIVE_COMMAND_SET_VELOCITY_Y,
    PART_DRIVE_COMMAND_SET_VELOCITY_Z,
    PART_DRIVE_COMMAND_SET_TURN_SPEED_X,
    PART_DRIVE_COMMAND_SET_TURN_SPEED_Y,
    PART_DRIVE_COMMAND_SET_TURN_SPEED_Z,
    PART_DRIVE_COMMAND_SET_ACCELERATION_X,
    PART_DRIVE_COMMAND_SET_ACCELERATION_Y,
    PART_DRIVE_COMMAND_SET_ACCELERATION_Z,
    PART_DRIVE_COMMAND_SET_TURN_ACCELERATION_X,
    PART_DRIVE_COMMAND_SET_TURN_ACCELERATION_Y,
    PART_DRIVE_COMMAND_SET_TURN_ACCELERATION_Z,
    PART_DRIVE_COMMAND_SET_PART_OFFSET,
    PART_DRIVE_COMMAND_NOTHING,
    PART_DRIVE_COMMANDS
};

// a word that asks for a random number in its place. PART_DRIVE_RANDOM, in a
// turn speed's words[0], gives a rand(). PART_DRIVE_RANDOM_FIXED, in a
// velocity's b or e, gives one from 0 to 1
#define PART_DRIVE_RANDOM 100000
#define PART_DRIVE_RANDOM_FIXED ((int)((unsigned int)PART_DRIVE_RANDOM << 16))

// on the first step allocate a drive and run list for parts [first, end).
// return the COMMANDS_END pointer. later steps only scan for the terminator. an
// empty or reversed range returns null on the first step. a full drive pool
// hangs the search
//
// setup runs twice on move entry. a list that starts and steps a drive
// allocates two. part_drive_step updates the first until it frees it at
// drive_end - 1. the second has already missed its release step and can run in
// place of the next move's drive
struct PartDriveCommand *part_drive_start(int first, int index,
                                          struct PartDriveCommand *list,
                                          int end, int drive_end);
void part_drive_clear(PartDrive *drive);
// update parts [first, end) and free the drive on its final step. the search
// hangs if the object has no drive. each active part draws its own mesh index.
// matrices and points ignore part_offsets, so they can land on a different part
void part_drive_step(int index, int first, int end);
#define PART_DRIVE_SET_VELOCITIES_PARTS 15
// for parts 0 through 14, divide the horizontal displacement to[j] - from[j] by
// 120 to set velocity. ignore units without a drive
void part_drive_set_velocities(Unit *unit, const Vector *from,
                               const Vector *to);

// run part commands from the object's origin and return the terminator. copy
// the final matrix and point to the unit. SOBJ_GL_SAVE keeps its existing
// matrix, as do parts below Unit.part_count during motion
ObjectCommand *part_commands_run(int index, ObjectCommand *list, int part);
// call the handler for step->kind. a nonzero result copies the current matrix
// and its translation into the unit's matrix and point for this part. callers
// ignore the return value, step + 1
PartStep *part_step_run(int index, PartStep *step, int part);

// part step IDs correspond to the handlers below
enum PartStepKind {
    PART_STEP_TURN_UP,
    PART_STEP_TURN_DOWN,
    PART_STEP_RISE,
    PART_STEP_THROWN,
    PART_STEP_SPIN_UP,
    PART_STEP_SPIN,
    PART_STEP_FACE_PLAYER,
    PART_STEP_PIN_TURNED,
    PART_STEP_TILT_SETTLE,
    PART_STEP_SINK,
    PART_STEP_FOLLOW_PREVIOUS,
    PART_STEP_CIRCUIT,
    PART_STEP_SWING,
    PART_STEP_SWING_SLOW,
    PART_STEP_FACE_PLAYER_SNAPPED,
    PART_STEP_ORIGIN,
    PART_STEP_EMIT_TOWARD_CAMERA,
    PART_STEP_SINK_LATE,
    PART_STEP_PIN_ENTRY_11,
    PART_STEP_PIN_ENTRY_0,
    PART_STEP_KINDS
};

// each handler positions a part for a specific object. return nonzero to save
// the current matrix in part_step_run. unless noted, mark the part used and
// select the mesh with the same index. no handler reads its PartStep

// turn about x at a fixed point of the object, over the move's first 500 steps:
// from -140 degrees up to 0, or from 0 down to -140
int part_step_turn_up(int index, PartStep *step, int part);
int part_step_turn_down(int index, PartStep *step, int part);
// rise 1.8 along z over 120 steps, slow at both ends. each part starts 20 steps
// after the one before
int part_step_rise(int index, PartStep *step, int part);
// fly up and back from the object's origin and fall, tumbling. all parts share
// one flight, which starts over on any move's first step and advances each time
// a part runs this
int part_step_thrown(int index, PartStep *step, int part);
// parts 0 through 9 spin, sway or swing outward. parts 10 through 12 face the
// camera if the object has no rotation
//
// spin_up accelerates from rest for 450 steps. at step 240, parts 10 and 11
// begin fading in to 0.5 and part 12 to 0.3. spin keeps a constant speed and
// sets all three fade levels to 1
int part_step_spin_up(int index, PartStep *step, int part);
int part_step_spin(int index, PartStep *step, int part);
// face the player around y. the snapped variant rounds to the nearest quarter
// turn. keep the current yaw while the player hangs from the object unless
// Unit.fresh is set
int part_step_face_player(int index, PartStep *step, int part);
int part_step_face_player_snapped(int index, PartStep *step, int part);
// place mesh 2 at the world pose indexed by Unit.number. only six poses exist
int part_step_pin_turned(int index, PartStep *step, int part);
// rotate mesh 3 about x from 90 degrees to zero over 40 steps. move 6 also
// fades the part in, then continues increasing fade_level past 1
int part_step_tilt_settle(int index, PartStep *step, int part);
// part_step_sink activates the part at sink_start, offset along z by
// sink_depth. the offset reaches zero at sink_end and continues past it.
// part_step_sink_late uses sink_late_depth, sink_late_start and sink_late_end
int part_step_sink(int index, PartStep *step, int part);
int part_step_sink_late(int index, PartStep *step, int part);
// follow the previous part's yaw minus follow_angle at follow_distance along
// that part's x axis. part 0 uses the object's yaw from two steps ago. activate
// at follow_start
int part_step_follow_previous(int index, PartStep *step, int part);
// trace a figure eight over 1440 clock units, facing the direction of travel.
// each part advances the shared clock by one unless paused
int part_step_circuit(int index, PartStep *step, int part);
// swing about x at the object's origin over 120 clock units. part 0 hangs 5.6
// below the pivot and advances the clock by 1, or 0.4 for the slow variant.
// advancing the clock elsewhere can leave the angle unset at 120 or above
int part_step_swing(int index, PartStep *step, int part);
int part_step_swing_slow(int index, PartStep *step, int part);
// stand at the object's origin
int part_step_origin(int index, PartStep *step, int part);
// emit fewer, longer-lived EFFECT_REVIVE particles as the move progresses.
// centre them one unit toward the camera. the count is uninitialized from step
// 120 on. leave the part at the object's origin with used and entry unchanged
int part_step_emit_toward_camera(int index, PartStep *step, int part);
// choose one of six world points by Unit.number. leave the part inactive with
// entry 11 or 0
int part_step_pin_entry_11(int index, PartStep *step, int part);
int part_step_pin_entry_0(int index, PartStep *step, int part);

// rotate around local axes in 65536ths of a turn. DEGREES commands use 16.16
// degrees. lengths, scales and levels are also 16.16
//
// linear sweeps start at words[0], reach words[1] at step words[2] and continue
// beyond the endpoint. eased sweeps slow at both ends and reverse
enum PartCommandOp {
    PART_COMMAND_SET_USED, // 1 enables the part, 0 disables it
    // store an offset without applying it until PART_COMMAND_MOVE_TO_POSITION
    PART_COMMAND_SET_POSITION,
    PART_COMMAND_SET_X,
    PART_COMMAND_SET_Y,
    PART_COMMAND_SET_Z,
    PART_COMMAND_SWEEP_X,
    PART_COMMAND_SWEEP_Y,
    PART_COMMAND_SWEEP_Z,
    PART_COMMAND_MOVE_TO_POSITION, // apply the stored offset
    PART_COMMAND_TURN_X,
    PART_COMMAND_TURN_Y,
    PART_COMMAND_TURN_Z,
    PART_COMMAND_TURN_X_DEGREES,
    PART_COMMAND_TURN_Y_DEGREES,
    PART_COMMAND_TURN_Z_DEGREES,
    // descending angles give a wrong result unless words[2] divides 65536
    PART_COMMAND_SWEEP_TURN_X,
    PART_COMMAND_SWEEP_TURN_Y,
    PART_COMMAND_SWEEP_TURN_Z,
    PART_COMMAND_SWEEP_TURN_X_DEGREES,
    PART_COMMAND_SWEEP_TURN_Y_DEGREES,
    PART_COMMAND_SWEEP_TURN_Z_DEGREES,
    PART_COMMAND_SET_ENTRY, // draw mesh words[0]
    PART_COMMAND_SET_FADE_LEVEL, // words[0], for the part's node
    // start at rest at words[0] on the selected axis. accelerate by words[1]
    // units per second squared
    PART_COMMAND_ACCELERATE_X,
    PART_COMMAND_ACCELERATE_Y,
    PART_COMMAND_ACCELERATE_Z,
    // oscillate by words[0] in either direction. the period and phase advance
    // in ObjectState.clock units come from words[1] and words[2]. a zero period
    // disables the wave
    PART_COMMAND_WAVE_TURN_X,
    PART_COMMAND_WAVE_TURN_Y,
    PART_COMMAND_WAVE_TURN_Z,
    PART_COMMAND_ADVANCE_CLOCK, // add words[0] to the clock on part 0 only
    // discard earlier transforms and cancel the object's rotation so later
    // commands turn the part in world space
    PART_COMMAND_UNDO_OBJECT_TURN,
    PART_COMMAND_SWEEP_X_EASED,
    PART_COMMAND_SWEEP_Y_EASED,
    PART_COMMAND_SWEEP_Z_EASED,
    PART_COMMAND_SPRING_LEAN,
    PART_COMMAND_TURN_BY_COUNTER,
    // enable the part from step words[0] through words[1], then disable it. an
    // end before the start keeps the part enabled. earlier steps leave it
    // unchanged
    PART_COMMAND_USE_BETWEEN,
    // sweep y more slowly near both ends than an eased sweep, then accelerate
    // past words[1]
    PART_COMMAND_SWEEP_Y_QUINTIC,
    PART_COMMAND_SWEEP_FADE_LEVEL,
    PART_COMMAND_SCALE_Y_AXIS,
    // apply camera rotation. after PART_COMMAND_UNDO_OBJECT_TURN this faces the
    // part toward the camera
    PART_COMMAND_TURN_AS_CAMERA,
    PART_COMMAND_FACE_CAMERA,
    PART_COMMAND_SCALE_X_AXIS,
    // face the camera. start words[1] along the z axis of part words[0] and
    // offset words[2] toward the camera. follow with
    // PART_COMMAND_MOVE_TO_POSITION
    PART_COMMAND_FACE_CAMERA_FROM_PART,
    PART_COMMAND_COPY_PART, // copy the pose of part words[0]
    PART_COMMAND_SET_Z_BIAS, // the low 4 bits of words[0]
    PART_COMMAND_SWEEP_TURN_X_EASED,
    PART_COMMAND_SWEEP_TURN_Y_EASED,
    PART_COMMAND_SWEEP_TURN_Z_EASED,
    PART_COMMAND_SWEEP_TURN_X_DEGREES_EASED,
    PART_COMMAND_SWEEP_TURN_Y_DEGREES_EASED,
    PART_COMMAND_SWEEP_TURN_Z_DEGREES_EASED,
    // on step words[0] scroll textures by words[1] and words[2]. the part's
    // mesh must have texture animations
    PART_COMMAND_SET_SCROLL,
    PART_COMMAND_EASE_Y,
    PART_COMMANDS
};

// horizontal motion stretches a spring. start words[0] above the origin and
// extend words[1] - words[0] along the lean. clear the stored part offset. the
// first call needs one of four springs and does nothing if all are busy
void part_command_spring_lean(int index, ObjectCommand *command, int part);
// accelerate from height words[0] to words[1] over words[2] steps. the wobble
// continues afterward
void part_command_ease_y(int index, ObjectCommand *command, int part);
// move the part 0.15 toward the camera. set its position first or the offset
// accumulates each step. match camera yaw within camera_turn_half_width degrees
// of a half turn. all parts with entry 9 then draw with a white blend colour
void part_command_face_camera(int index, ObjectCommand *command, int part);
// rotate around z between two 16.16 angles according to the fraction of the
// counter limit reached. move 14 keeps rotating by one division every words[2]
// steps
void part_command_turn_by_counter(int index, ObjectCommand *command, int part);

// place each part at its point with no rotation, drawing the corresponding
// mesh. the tracked variants apply translation and rotation at the move's
// current step or at the given step. neither checks track length
void object_parts_place(int index, const Vector *points);
void object_parts_place_tracked(int index, const Vector *points,
                                PartTrack **tracks);
void object_parts_place_at(int index, const Vector *points, PartTrack **tracks,
                           int step);
// start motion on the object's Unit
void object_play_motion(int index, int motion);

#endif
