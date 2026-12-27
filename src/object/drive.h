// every move selects one drive. the drive updates the object's motion and can
// also change how individual parts draw
#ifndef OBJECT_DRIVE_H
#define OBJECT_DRIVE_H

struct ObjectCommand;
struct Unit;

// still drives zero Unit.velocity. drives that leave it alone reuse the
// previous step's velocity. coast drives do nothing else
#define DRIVE_STILL 0x10001
#define DRIVE_FALL 0x10002
#define DRIVE_BOB 0x10003
#define DRIVE_SPIN 0x10004
#define DRIVE_MOVE_AXIS 0x10005
#define DRIVE_FOLLOW_CARRIER 0x10006
#define DRIVE_RESET_MATRIX 0x10007
#define DRIVE_SNAP_AHEAD 0x10008
// run the range list at offset words[0] in section 1
#define DRIVE_RANGES 0x10009
// each object running DRIVE_PENDULUM advances the same pendulum
#define DRIVE_PENDULUM_START 0x1000a
#define DRIVE_PENDULUM 0x1000b
#define DRIVE_SWING 0x1000c
#define DRIVE_CROSSFADE_SLOW 0x1000d
#define DRIVE_STILL_0E 0x1000e
#define DRIVE_BILLBOARD 0x1000f // coast, with object_billboard_place
#define DRIVE_COAST_10 0x10010
#define DRIVE_COAST_11 0x10011
// start an EFFECT_WARP on the first step of move 2, 3, 6, 7 or 8
#define DRIVE_WARP_EFFECT 0x10012
#define DRIVE_COAST_13 0x10013
#define DRIVE_SEEK_KOTEI 0x10014
#define DRIVE_ORBIT_KOTEI 0x10015
#define DRIVE_FOLLOW_PLAYER 0x10016
#define DRIVE_GLOW_DIM 0x10017
#define DRIVE_GLOW_BRIGHTEN 0x10018
// hold still and find edges of one of three invisible boxes during draw setup
#define DRIVE_STILL_BOX_EDGES_0 0x10019
#define DRIVE_STILL_BOX_EDGES_1 0x1001a
#define DRIVE_STILL_BOX_EDGES_2 0x1001b
#define DRIVE_WANDER 0x1001c
#define DRIVE_ONTO_PART 0x1001d
// on every step spawn three SOBJ_CH_GAREK at this object, then move it to its
// part 0. for object n, the new numbers start at 3n and their moves are 2, 8
// and 14
#define DRIVE_MAKE_THREE_GAREK 0x1001e
// coast, with part 0's texture coordinates from the camera's view
#define DRIVE_VIEW_TEXCOORDS 0x1001f
#define DRIVE_TILT_EASE_IN 0x10020
#define DRIVE_TILT 0x10021
// still, drawn with the skinned shaders
#define DRIVE_STILL_SKINNED 0x10022
#define DRIVE_COUNTER 0x10023
#define DRIVE_FACE_CAMERA_SCALED 0x10024
// average points from ITEM_SK_MANTO items below y = -5 whose own move is 2, 3
// or 6. without matches, sink while above y = -25
#define DRIVE_CENTRE_ON_MANTO 0x10025
#define DRIVE_TILT_SPRING 0x10026
#define DRIVE_TILT_EASE 0x10027
// DRIVE_MAKE_THREE_GAREK for SOBJ_PY_ARMA2, but the object stays in place
#define DRIVE_MAKE_THREE_ARMA2 0x10028
#define DRIVE_CROSSFADE_FAST 0x10029

struct DriveBlock {
    int kind;
    int words[3];
};

// the words of DRIVE_TILT_EASE
struct TiltEase {
    int period; // in steps of the move
    // in 16.16 degrees
    int from;
    int to;
};

// index by Unit.number without a bounds check. DRIVE_COUNTER sets the count and
// limit. TRANSITION_COUNT and TRANSITION_COUNT_AFTER_MOTION increment it
#define OBJECT_COUNTERS 32
extern unsigned int object_counters[OBJECT_COUNTERS];
extern unsigned int object_counter_limits[OBJECT_COUNTERS];

// run the drive, then rotate velocity into world space and apply it. the
// rotation writes back to Unit.velocity, so a coasting object rotates its
// velocity again each step. apply any remaining shift in the same map frame
void object_drive_run(int index);
// prepare part draw states and apply nonzero z biases. frame_task_queue queues
// the parts later
void object_draw_prepare(int index);
// use skinned shaders for active parts and fade the object to 0.1
void object_skinned_prepare(int index);
// rotate part 0 around world y to face the camera and shift its anchor 0.1
// toward the camera. leave the inverse object matrix in matrix_current
void object_billboard_place(int index);
// mesh entries 2 and 3 use the squared first and second weights as grey blend
// colours. each turns halfway toward the camera from the z axis of the part two
// slots later. entries 4 and 5 apply those weights directly to texture stage 1
void object_crossfade_prepare(int index);

// the ops of a DRIVE_RANGES list
#define RANGES_END 0
// run the nested commands from step words[0] through words[1] inclusive. resume
// the outer list after COMMANDS_END
#define RANGES_COMMANDS 1
// fade the object as the camera nears points at offset words[0] in section 1
#define RANGES_FADE_NEAR_CAMERA 2

// range commands use 16.16 values and angles in degrees. setting velocity along
// one axis clears the other two. velocity persists beyond the range
//
// a linear sweep starts at words[0] and reaches words[1] one step past the end
// of the range

// save the current position plus an xyz offset in words[0..2] or a single-axis
// offset in words[0]
#define RANGE_MARK_OFFSET 0
#define RANGE_MARK_X 1
#define RANGE_MARK_Y 2
#define RANGE_MARK_Z 3
#define RANGE_RETURN_TO_MARK 4 // put the object at the state's mark
// move by words[1] - words[0] at constant speed over the range
#define RANGE_MOVE_X 5
#define RANGE_MOVE_Y 6
#define RANGE_MOVE_Z 7
// ease in and out using the move's step counter. a range starting after step 0
// may fall short or run backward
#define RANGE_MOVE_EASED_X 8
#define RANGE_MOVE_EASED_Y 9
#define RANGE_MOVE_EASED_Z 10
// set the velocity by a sweep
#define RANGE_VELOCITY_SWEEP_X 11
#define RANGE_VELOCITY_SWEEP_Y 12
#define RANGE_VELOCITY_SWEEP_Z 13
#define RANGE_STOP 14 // zero the velocity
// turn the object about its own axis by words[0] each step
#define RANGE_TURN_X 15
#define RANGE_TURN_Y 16
#define RANGE_TURN_Z 17
// turn it by words[0] over the whole range, evenly
#define RANGE_TURN_SPREAD_X 18
#define RANGE_TURN_SPREAD_Y 19
#define RANGE_TURN_SPREAD_Z 20
// turn it each step by a sweep
#define RANGE_TURN_SWEEP_X 21
#define RANGE_TURN_SWEEP_Y 22
#define RANGE_TURN_SWEEP_Z 23
// scale Unit.alpha by words[0], or by a sweep, unless world_paused is set
#define RANGE_ALPHA_SCALE 24
#define RANGE_ALPHA_SWEEP 25

// run a DRIVE_RANGES list
void object_drive_ranges(int index, ObjectCommand *list);

// unless noted, each drive from here on sets the object's velocity to 0

// anchor parts 0 through 3 at fixed points. parts 0 and 2 wander around their
// anchors using two offsets shared by all objects and updated once per frame
void object_drive_wander(int index);

// steering pulls velocity toward a target and banks into the turn. each object
// needs one of 12 steering records. if all are taken, the drive does nothing

// aim beside CHAR_KOTEI's part 0, using the origin when CHAR_KOTEI is absent
void object_drive_seek_kotei(int index);
// the left stick moves the target across the ground. holding guard changes the
// controls to orbit and elevation around CHAR_KOTEI's part 0. horizontal
// distance stays between 5.7 and 13 and height between -2.5 and 1. without
// CHAR_KOTEI the orbit centres on the origin and the minimum distance drops to
// 0.5
//
// while the player hangs from a unit, rotate the object around y until the
// player faces within 10 degrees of the part
void object_drive_orbit_kotei(int index);
// spawn at the player's x and z, then track both. keep the current height
// until the player falls below y = -3 outside ACTION_HOLD_HIT_OWNER, then aim
// one unit below the player. either Kotei drive enables height tracking early
void object_drive_follow_player(int index);

// on the move's first step, start the object's count, and set its limit
void object_drive_counter(int index, unsigned int count, unsigned int limit);

#define CROSSFADE_NUMBERS 64
// moves 1 through 4 show only the first layer. move 6 shows only the second.
// move 7 fades to the second and move 5 back to the first. other moves show
// both. the fast drive shortens the fade and treats move 3 like move 6.
// Unit.number must be below CROSSFADE_NUMBERS
void object_drive_crossfade_slow(int index);
void object_drive_crossfade_fast(int index);

// swing parts 1 through 9 around x, each at its own height. parts 1, 3 and 5
// rotate with the swing while the others stay upright. part 0 stays at the
// object's origin. angles are degrees, with integer angles in 16.16

void object_drive_tilt(int index, int degrees);
// accelerate from start to end over period steps, then continue past end
void object_drive_tilt_ease_in(int index, int period, int start, int end);
// ease between the two angles, taking one period in each direction
void object_drive_tilt_ease(int index, const TiltEase *ease);
// drop from words[0], then bounce until the angle settles back there. all
// objects share one spring. pausing the world freezes it
void object_drive_tilt_spring(int index, const int *words);

// find the first SOBJ_ME_ROCK1 in move 3. return null if none exists or if the
// first stands above the player
Unit *rock_below_player(void);
// the player's rock switches from move 2 or 4 to move 3. each steering object
// controls the rock with the same number. above the player it sends the rock to
// move 6 once
//
// among steering objects in moves 3 and 4, all but one send their rocks to move
// 2. prefer the player's carrier, then the nearest object with a distance
// penalty of 100 for move 3
//
// steer the player's rock. in move 3 pull it within 0.7 units of the player's
// unit_offset_point in x and z. ACTION_TURN_TO_PUSH skips both
void rocks_step(void);

#endif
