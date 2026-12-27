#ifndef MOTION_POSE_H
#define MOTION_POSE_H

#include "math/vector.h"
#include "unit/unit.h"

// part transforms use parent space. the root and limb ends use unit space.
//
// the limb layout stores the root position, rotations for parts 0 to 2 and four
// limb targets, each with an end position, rotation and bend axis
#define MOTION_LAYOUT_LIMBS 0
// root position (part 0) and all part rotations
#define MOTION_LAYOUT_ANGLES 1
// all part rotations and the positions marked in Motion.part_marks
#define MOTION_LAYOUT_MARKED 2

// MOTION_LAYOUT_LIMBS attaches part 0 to the root and part 1 to part 0
#define MOTION_LIMBS_ROOT 2
#define MOTION_LIMBS 4
// upper bone, lower bone and end for each limb. limbs 0 and 1 attach to part 0.
// limbs 2 and 3 attach to the root
#define MOTION_LIMB_0_UPPER 14
#define MOTION_LIMB_0_LOWER 10
#define MOTION_LIMB_0_END 11
#define MOTION_LIMB_1_UPPER 8
#define MOTION_LIMB_1_LOWER 4
#define MOTION_LIMB_1_END 5
#define MOTION_LIMB_2_UPPER 12
#define MOTION_LIMB_2_LOWER 13
#define MOTION_LIMB_2_END 9
#define MOTION_LIMB_3_UPPER 6
#define MOTION_LIMB_3_LOWER 7
#define MOTION_LIMB_3_END 3

// rotations about x, y and z in math/angle.h units
struct Angles {
    int x;
    int y;
    int z;
    int pad_c;
};

// rotate z around x by tilt, then around y by turn
struct BendAxis {
    int tilt;
    int turn;
};

// first of four consecutive limb end positions
#define MOTION_LIMBS_FIRST_END 3
#define MOTION_POSE_EMPTY (-1) // MotionPose.key before the first read

// MOTION_LAYOUT_LIMBS uses only root, ends, end_angles, bend_axes and the
// angles of parts 0 to 2
struct MotionPose {
    union {
        Vector positions[UNIT_PARTS];
        struct {
            Vector root; // root position in every layout
            char pad_10[0x20];
            Vector ends[MOTION_LIMBS];
        };
    };
    union {
        Angles angles[UNIT_PARTS];
        struct {
            char pad_200[0x30];
            Angles end_angles[MOTION_LIMBS];
        };
    };
    int key; // sampled frame, 0 to force a fresh sample
    BendAxis bend_axes[MOTION_LIMBS]; // for MOTION_LAYOUT_LIMBS
    unsigned char empty; // nothing reads it
    char pad_425[0xb];
};

// these stages operate on motion_current

// start or advance the key set. during a blend, decrement blend_left and keep
// time fixed. a key set without lists ends the motion
void motion_key_set_step(void);
// sample the pose, interpolating between frames at fractional times. the root's
// x track sets key_set_ended. in MOTION_LAYOUT_MARKED this can happen
// immediately if part 0 is unmarked
void motion_pose_update(void);
// transform part positions into world space
void motion_part_points_set(void);
// measure bone lengths from the model and clear ground offsets for
// MOTION_LAYOUT_LIMBS
void motion_limbs_measure(void);
// blend from the current pose into a new key set. preserve the old pose in
// world space as the unit moves. scaled motions apply their scale twice
//
// in MOTION_LAYOUT_LIMBS the bend axes tilt away from the last movement.
// held_end shifts the new pose in x and z to align the pinned limb. root_offset
// still separates the two endpoints
void motion_blend_start(void);
// interpolate with blend_left steps remaining
void motion_blend_step(void);

#endif
