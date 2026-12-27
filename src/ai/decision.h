// AI scripts generate stick and button input each step. UNIT_DECISIONS lists a
// character's programs, main first. a one-byte DecisionCommand precedes each
// set of operands
#ifndef AI_DECISION_H
#define AI_DECISION_H

#include "ai/decision_command_codes.h"
#include "math/vector.h"

struct DecisionBlock;

// little-endian word at byte offset i
inline int command_word(const unsigned char *command, int i)
{
    return command[i] | command[i + 1] << 8;
}
// distances use tenths of a world unit and angles use 256ths of a turn
#define COMMAND_TENTH 0.1F
#define COMMAND_ANGLE_SHIFT 8

// limit on nested calls and on variables saved by sites
#define DECISION_STACK_DEPTH 32

#define DECISION_MODE_RUN 1
#define DECISION_MODE_HOLD 2 // hold guard. never set

extern unsigned char decision_command_lengths[DECISION_COMMANDS]; // in bytes

// the low nibble selects a unit, point or value. the high nibble selects a
// point on a unit or the ground below any point
#define DECISION_CODE_THING 0x0f
#define DECISION_CODE_POINT 0xf0
// the target is always the player. struck_ahead overrides the target point with
// struck_from, regardless of the high bits. held_point.on takes second priority
// and uses held_point.point
#define DECISION_CODE_TARGET 0
#define DECISION_CODE_SELF 1 // the current unit
#define DECISION_CODE_OTHER 2 // DecisionBlock.other
// destination of DECISION_COMMAND_ROUTE_TOWARD
#define DECISION_CODE_ROUTE_POINT 3
#define DECISION_CODE_START_POINT 4 // where the unit last restarted
// last position inside the group's route graph. a unit starting outside uses
// formation point 0 if available, otherwise its start point
#define DECISION_CODE_AREA_POINT 5
// only valid in a DecisionValue. use its stored point
#define DECISION_CODE_KEPT 6
#define DECISION_CODE_NONE 14

// other high nibbles default to the unit's position
#define DECISION_CODE_PART_0 0x20 // points[0]
// unit_class_point with MOVE_CLASS_ALOFT
#define DECISION_CODE_ALOFT 0x40
// probe 10 world units down from the point (points[0] for units). use the first
// hit on the stage or an object, or the end of the probe on a miss
//
// MOVE_CLASS_GROUND and MOVE_CLASS_KEPT_ON_REST use rest_point instead, falling
// back to unit_offset_point if surroundings.found is clear.
// ACTION_COLUMN_ALONG_HEADING_UP forces the probe
#define DECISION_CODE_GROUND 0x80

// code c selects values[c - DECISION_VALUE_FIRST] in the current block
#define DECISION_VALUE_FIRST 7
#define DECISION_VALUES 7
#define DECISION_VALUE_FORMATION 8 // group destination
// the main program updates these points after each run. DECISION_CODE_NONE
// resets aim and clears the face point or goal unless its kept flag is set
#define DECISION_VALUE_AIM 9
#define DECISION_VALUE_FACE 10
#define DECISION_VALUE_GOAL 11

// programs can use the unnamed 16-bit variables freely
#define DECISION_VARIABLES 13
// a SET or COPY to the group variable clears settled. if the variable already
// contains DECISION_GROUP_KEEP, SET leaves both fields alone
#define DECISION_VARIABLE_GROUP 0
#define DECISION_GROUP_KEEP 14
// zero-based rank assigned by group_members_rank
#define DECISION_VARIABLE_RANK 1
// starts at 0. the first LATCH restores the previous run's value only if that
// run last latched at this same command
#define DECISION_VARIABLE_LATCH 4
#define DECISION_VARIABLE_CALLED 5 // cleared on call
// the main program increments UP and decrements DOWN once per run. they stop at
// 0xffff and 0
#define DECISION_VARIABLE_UP 8
#define DECISION_VARIABLE_DOWN 9
// steps outside the group's route graph, capped at 0xffff
#define DECISION_VARIABLE_OUTSIDE 10
// each visit counts once per run, stopping at 0xffff for SITE_UP and 0 for
// SITE_DOWN
#define DECISION_VARIABLE_SITE_UP 11
#define DECISION_VARIABLE_SITE_DOWN 12

#define DECISION_SITES 32

// positive results from decision_command_run index UNIT_DECISIONS without a
// bounds check. a null entry or a full call stack skips the call
#define DECISION_RUN_NEXT 0
// resume after the call. in the main program, continue to the next command
#define DECISION_RUN_RETURN (-1)
// skip through the OR, ELSE_IF or END that closes the failed test
#define DECISION_RUN_FAILED (-2)
// skip the remaining tests and enter the body
#define DECISION_RUN_PAST_ORS (-3)
#define DECISION_RUN_PAST_ELSE_IF (-4) // skip through END

// DecisionValue.offset_mode also accepts DECISION_DIRECTION_ codes
#define DECISION_OFFSET_NONE 0
#define DECISION_OFFSET_POINT 1

// a BACK direction reverses the axis
#define DECISION_DIRECTION_Z 2
#define DECISION_DIRECTION_BACK_Z 3
#define DECISION_DIRECTION_X 4
#define DECISION_DIRECTION_BACK_X 5
#define DECISION_DIRECTION_Y 6
#define DECISION_DIRECTION_BACK_Y 7
#define DECISION_DIRECTION_RANDOM 8 // random horizontal direction

// the offset transforms as a point, so a part's matrix adds its translation.
// unknown spaces and missing units or points use the identity matrix
#define DECISION_SPACE_BASE 0
// horizontal, with +z toward the value's base point
#define DECISION_SPACE_HEADING 1
// horizontal, with +z toward the target. a bug leaves the heading undefined
// when struck_ahead or held_point.on is set
#define DECISION_SPACE_TARGET_HEADING 2
// use matrices[0] of the selected unit. TARGET uses struck_from_matrix when
// struck_ahead is set
#define DECISION_SPACE_TARGET 3
#define DECISION_SPACE_SELF 4
#define DECISION_SPACE_OTHER 5
// use the saved rotation of the carrier found by current_hung_from or
// current_released_from. if carrier_part selects a part, multiply by that
// part's matrix too
#define DECISION_SPACE_HUNG_FROM 6
#define DECISION_SPACE_RELEASED_FROM 7
#define DECISION_SPACE_NONE 8 // identity for a value with no offset

// a value adds an offset to a base point. the base can be another value.
// resolving a cycle recurses forever
struct DecisionValue {
    unsigned char code; // base point. DECISION_CODE_KEPT uses point
    unsigned char space; // a DECISION_SPACE_
    unsigned char offset_mode; // a DECISION_OFFSET_ or a DECISION_DIRECTION_
    char pad_3[0xd];
    float point[4];
    float offset[3];
    float offset_w; // nothing reads it
};

// change the base and clear the stored point and offset
inline void decision_value_stand_on(DecisionValue *value, unsigned char code)
{
    value->space = DECISION_SPACE_NONE;
    value->offset_mode = DECISION_OFFSET_NONE;
    floats4_clear(value->point);
    value->offset[0] = 0.0F;
    value->offset[1] = 0.0F;
    value->offset[2] = 0.0F;
    value->offset_w = 0.0F;
    value->code = code;
}

// each SITE_TAKE command can save one value between runs. a run that misses the
// command frees its site
struct DecisionSite {
    unsigned char reached; // set on this run
    unsigned char variable; // last variable to receive the value
    unsigned short value;
    const unsigned char *command; // or null for a free site
};

// original value of a variable temporarily assigned to a site
struct SavedVariable {
    unsigned char site;
    unsigned char variable;
    unsigned short value;
};

// one measure per code below DECISION_CODE_NONE
#define DECISION_MEASURES DECISION_CODE_NONE

// position relative to the current unit in heading_space
struct DecisionMeasure {
    int tilt; // up from level, from -ANGLE_TURN / 4 to ANGLE_TURN / 4
    // from ahead toward +x, from -ANGLE_HALF_TURN to ANGLE_HALF_TURN - 1
    int turn;
    float distance; // horizontal distance
    char pad_c[4];
    float point[4]; // world coordinates
    float local[4];
};

// current interpreter state
extern DecisionBlock *decision_block_current;
extern SavedVariable decision_saved[DECISION_STACK_DEPTH];
extern SavedVariable *decision_saved_top;
// nesting depth in the current program
extern int decision_open_count;
// last LATCH command and final latch value from the previous run. the pointer
// is null if no LATCH ran
extern const unsigned char *decision_latch_before;
extern unsigned short decision_latch_value;
extern int decision_latch_taken; // set once this run has latched
extern int decision_invert_next; // invert the next test
extern int decision_level_waits; // set by DECISION_COMMAND_LEVEL_WAIT
extern DecisionMeasure decision_measures[DECISION_MEASURES];

// the low nibble of code indexes decision_measures without a bounds check
inline void decision_measure_clear(int code)
{
    DecisionMeasure *measure = &decision_measures[code & DECISION_CODE_THING];
    measure->tilt = 0;
    measure->turn = 0;
    measure->distance = 0.0F;
    floats4_clear(measure->point);
    floats4_clear(measure->local);
}

// reset the call and variable stacks, block depth, test flags and measures
void decision_reset(void);
// clear the unused counters and tables in members.cpp
void members_unread_clear(void);
// run one step of the current character's AI. skip characters assigned to a
// player pad. otherwise reset stand_in and raised, even for a disabled
// character or one without a program. a staged program takes precedence over
// the main program, which sets the aim, face point and goal
void decision_update(void);
// execute one command. return a DECISION_RUN_ code or a program number to call.
// keep variable indices below DECISION_VARIABLES and divisors nonzero.
// arithmetic commands skip both checks
int decision_command_run(const unsigned char *command);
// p points just past the command that returned mode. return the next command
// after the skipped block, or null to continue at p if mode skips nothing or
// STOP or RETURN intervenes
unsigned char *decision_block_skip(unsigned char *p, int mode);

#endif
