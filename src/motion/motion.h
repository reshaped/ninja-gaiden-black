// the motion clock schedules commands. a key set supplies the pose used to
// place the unit's parts
#ifndef MOTION_MOTION_H
#define MOTION_MOTION_H

#include "math/matrix.h"
#include "motion/command_codes.h"
#include "motion/pose.h"
#include "motion/track.h"
#include "motion/turn.h"
#include "unit/unit.h"

struct CharacterInfo;

#define MOTIONS UNITS // one motion per unit
#define MOTION_POSES 3
#define MOTION_KIND_NONE 0xffff // Motion.kind before the layout is read

// key sets below 4000 come from the unit's file. CHAR_E_RYU uses the player's
// file in this range, regardless of family.
//
// commands come from the unit's own file except for IDs 8000 through 9999,
// which use the partner's file. if unit_partner_index finds no partner,
// requesting a partner motion or key set ends playback immediately
#define MOTION_COMMON_FIRST 4000 // shared key sets
// partner key sets. CHAR_E_RYU would read before its own table in this range
#define MOTION_PARTNER_FIRST 8000
// for CHAR_RYU each span selects an equipped item's file, starting at slot 0
// and ending at slot 2. CHAR_E_RYU uses its own file with each span indexed
// from zero. other units use the partner's file
#define MOTION_SLOT_FIRST 10000
#define MOTION_SLOT_SPAN 3000

// initial blend state
#define MOTION_BLEND_NONE 0
#define MOTION_BLEND_RUNNING 1
#define MOTION_BLEND_AWAITED 2 // suspend commands during the blend

#define MOTION_PART_NONE (-1)

// Unit.held_end_state tracks a limb pinned during a blend
#define MOTION_HELD_END_FREE 0
#define MOTION_HELD_END_HOLDING 1
#define MOTION_HELD_END_LAST 2 // in the blend's last step

#define MOTION_PART_MARKED 1 // pose supplies the part position

// two bones bend to reach a target. positions and axes use unit space
struct MotionLimb {
    Vector start;
    char pad_10[0x10];
    Vector end; // clamped to the limb's length
    float unk_30[4]; // nothing reads it
    Vector bend_axis;
    float reach; // distance from start to end in (0, length]
    float reach_squared;
    float upper; // model bone lengths
    float lower;
    float length; // upper + lower
    float length_squared;
    float upper_squared;
    float lower_squared;
    // ground correction for limbs 2 and 3. negative moves the end down
    float rise;
    // four unused bytes. unk_77 holds 6, 4, 5 and 3 in limb order
    unsigned char index;
    unsigned char upper_part;
    unsigned char lower_part;
    unsigned char unk_77;
    char pad_78[8];
};

// characters reuse the layout until kind or family changes. objects and items
// reload it every step
struct Motion {
    unsigned short kind; // kind at last layout read
    unsigned char family; // UNIT_NO_FAMILY before it is read
    unsigned char partner; // nothing reads it
    // vertical offset applied to the root and its attachments to keep feet on
    // the ground. always zero or negative
    float rise;
    float scale; // root position scale
    float step; // frames per step
    float clock; // command time in frames
    short steps; // nothing reads it
    char pad_16[2];
    // x, y, z tracks for each position and rotation. in MOTION_LAYOUT_LIMBS the
    // first four positions are the limb ends, followed by the root
    Track positions[UNIT_PARTS][3];
    Track angles[UNIT_PARTS][3];
    Track bend_axes[MOTION_LIMBS][2]; // each limb's tilt and turn
    MotionPose *current; // pose used to place parts
    // fill [0] next. [2] was used last. while blend_left is positive, blend
    // from [2] toward [1]
    MotionPose *by_age[MOTION_POSES];
    char pad_1608[8];
    MotionPose poses[MOTION_POSES];
    short *commands; // next command or null
    short command_frame; // next scheduled frame
    short unk_22a6; // nothing reads it
    unsigned char restart; // restart on next step
    char pad_22a9[3];
    // clock and key set speed before multiplying by the unit's motion_rate
    float rate;
    short *loop_commands; // first command in the loop
    short loop_frame; // clock value at loop start
    // remaining passes including this one. zero on the first pass and when no
    // count is active
    short loop_count;
    short key_set_start; // first frame
    short key_set; // key set number
    unsigned char key_set_pending; // set until motion_key_set_step starts it
    unsigned char commands_ended;
    unsigned char restart_at_end;
    // hold across steps. MOTION_REQUEST_BLEND preserves this flag
    unsigned char hold_lasts;
    unsigned char held_end; // pinned limb, one-based. 0 for none
    char pad_22c1[3];
    // translation scales from the motion file. MOTION_LAYOUT_ANGLES uses [0]
    // for the root. MOTION_LAYOUT_MARKED uses [i] for part i
    float scales[UNIT_PARTS];
    float time; // key set time in frames
    char *part_marks; // for MOTION_LAYOUT_MARKED, MOTION_PART_MARKED or 0
    unsigned char key_set_ended;
    unsigned char layout; // a MOTION_LAYOUT_ value
    // the file includes scales. for MOTION_LAYOUT_LIMBS this adapts poses from
    // the player's model to the unit's proportions
    unsigned char scaled;
    unsigned char ground_limbs; // plant limbs 2 and 3 on the ground
    MotionLimb limbs[MOTION_LIMBS];
    MotionTurn turns[MOTION_TURNS];
    float blend_length; // in steps
    short blend_left; // freeze the clock until this reaches zero
    // initial blend_left for a motion started by MOTION_REQUEST_BLEND after
    // this one ends
    short blend_next;
    unsigned char blend_pending; // set until motion_blend_start begins it
    unsigned char request; // initial motion_request or 0
    unsigned char blend_state; // a MOTION_BLEND_ value
    unsigned char started; // set on the first step
    char pad_264c[4];
};

extern Motion motions[MOTIONS];
// motion_select uses the same index for both arrays
extern Motion *motion_current;
extern unsigned char motion_current_index;
extern Unit *motion_current_unit;
// indexed by unit record. for objects and items this points at an unrelated
// character
extern CharacterInfo *motion_current_info;
extern unsigned char motion_mark; // the unit's motion_mark for this step
extern Matrix motion_scratch_matrix;

// update characters, objects and items in that order, then attach characters to
// their carriers. units need both a model and a motion file. this task never
// returns.
//
// objects and items advance only in UNIT_MOTION_PLAYING. after a hold or the
// end of playback, only MOTION_REQUEST_START can restart them
void motions_task(void);

// key set source
#define MOTION_SOURCE_OWN 0
#define MOTION_SOURCE_COMMON 1
#define MOTION_SOURCE_PARTNER 2
#define MOTION_SOURCE_SLOT_0 3 // the item in the player's slot 0
#define MOTION_SOURCE_SLOT_1 4
#define MOTION_SOURCE_SLOT_2 5
// return the key set source for a unit whose record equals index. only CHAR_RYU
// distinguishes partner and slot files from MOTION_SOURCE_OWN
int motion_key_set_source(unsigned char index);

// these functions and those in pose.h operate on motion_current

// start the requested motion, restart the current one or advance the clock.
// starting a motion fades afterimages, stops unit routines and clears character
// invulnerability. morphs also fade unless blending
void motion_advance(void);
// round the clock to the nearest frame and run due commands. requires a
// non-null command pointer. one-step holds expire first. looping defers
// execution until the next step. MOTION_COMMAND_KEY_SET waits for the initial
// blend
void motion_commands_step(void);
// motion_place_angles and motion_place_marked advance the first assigned turn
// per part. motion_place_limbs advances only turns[0] when assigned to part 1
//
// in motion_place_limbs, a failed unit_can_act check with ground_limbs set
// writes past the limb array into turns and the next motion
void motion_place_limbs(void);
void motion_place_angles(void);
void motion_place_marked(void);

#endif
