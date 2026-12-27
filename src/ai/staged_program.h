// cutscenes can replace a character's AI with a staged program. it supplies
// controller input, facing, aim and a movement goal
#ifndef AI_STAGED_PROGRAM_H
#define AI_STAGED_PROGRAM_H

#include "math/vector.h"

// STAGED_NONE clears the face point or goal even if face_point_kept or
// goal_kept is set
#define STAGED_POINTS 5
#define STAGED_POINT_STICK 0 // stick points toward this target
#define STAGED_POINT_FACE 1
// only assigning the source updates aim. moving the point leaves aim unchanged.
// assigning STAGED_NONE resets it
#define STAGED_POINT_AIM 2
#define STAGED_POINT_FROM 3 // source for STAGED_COMMAND_POINT_STILL
#define STAGED_POINT_GOAL 4

// STAGED_NONE, missing units and missing point lists resolve to the world
// origin
#define STAGED_NONE 0
// one step from the character in heading_space
#define STAGED_DIRECTION 1
#define STAGED_LISTED 2 // listed[value]
#define STAGED_UNIT 3 // unit index in value
#define STAGED_UNIT_KIND 4 // character selected by kind and number
#define STAGED_STILL 5 // fixed point stored in the source

// each named axis contributes one unit. the same code also works in the high
// byte. unknown codes default to +z
#define STAGED_STEP_X 0x2
#define STAGED_STEP_BACK_Z 0x4
#define STAGED_STEP_BACK_X 0x8
#define STAGED_STEP_X_Z 0x10
#define STAGED_STEP_X_BACK_Z 0x20
#define STAGED_STEP_BACK_X_BACK_Z 0x40
#define STAGED_STEP_BACK_X_Z 0x80
#define STAGED_STEP_SHIFT 8

// operands follow the opcode byte. opcode 0 stops command execution but the
// points stay active until staged_program_start ends the program
enum StagedCommand {
    STAGED_COMMAND_WAIT = 1, // wait steps, including this one
    STAGED_COMMAND_CALL, // label index
    STAGED_COMMAND_RETURN,
    STAGED_COMMAND_LOOP, // iterations, 0 for unlimited
    STAGED_COMMAND_LOOP_END,
    STAGED_COMMAND_LEAVE, // exit the innermost loop
    STAGED_COMMAND_STICK_BANDS_SET,

    // the first operand selects the point source
    STAGED_COMMAND_POINT_CLEAR, // STAGED_NONE
    STAGED_COMMAND_POINT_DIRECTION,
    STAGED_COMMAND_POINT_LISTED,
    STAGED_COMMAND_POINT_UNIT,
    STAGED_COMMAND_POINT_UNIT_KIND,
    // copy the current position of STAGED_POINT_FROM. copying it to itself sets
    // it to the world origin
    STAGED_COMMAND_POINT_STILL,
    // both commands leave a fixed point. MOVE takes a direction other than
    // DECISION_DIRECTION_RANDOM and a distance in tenths. OFFSET takes three
    // signed bytes in tenths
    //
    // HEADING points +z toward the target in the horizontal plane. UNIT uses a
    // character's rotation, defaulting to world axes. OFFSET_UNIT_KIND starts
    // reading the offset one byte early, at the unit number
    STAGED_COMMAND_POINT_MOVE_HEADING,
    STAGED_COMMAND_POINT_MOVE_UNIT,
    STAGED_COMMAND_POINT_MOVE_UNIT_KIND,
    STAGED_COMMAND_POINT_OFFSET_HEADING,
    STAGED_COMMAND_POINT_OFFSET_UNIT,
    STAGED_COMMAND_POINT_OFFSET_UNIT_KIND,

    // same operations as the corresponding DECISION_COMMAND_ codes
    STAGED_COMMAND_AIM_TURN,
    STAGED_COMMAND_AIM_TILT,
    STAGED_COMMAND_AIM_REACH,
    STAGED_COMMAND_AIM_PERIOD,
    STAGED_COMMAND_GESTURE,
    STAGED_COMMAND_PRESS,
    STAGED_COMMAND_SLOT_PRESS_CLASS,
    STAGED_COMMAND_SLOT_PRESS_COMPONENT,
    STAGED_COMMAND_HOLD,
    STAGED_COMMAND_SLOT_HOLD_CLASS,
    STAGED_COMMAND_SLOT_HOLD_COMPONENT,

    STAGED_COMMAND_STEPS_UP_CLEAR,
    STAGED_COMMAND_STEPS_DOWN_SET, // 16-bit countdown
    // tests pause the program until they pass. these compare the counters to a
    // 16-bit operand
    STAGED_COMMAND_TEST_STEPS_UP_REACHED,
    STAGED_COMMAND_TEST_STEPS_DOWN_REACHED,
    // tests on the current unit
    STAGED_COMMAND_TEST_HELD, // motion_state == UNIT_MOTION_HELD
    STAGED_COMMAND_TEST_MOVE_CLASS,
    STAGED_COMMAND_TEST_MOVE_SUBCLASS,
    STAGED_COMMAND_TEST_MOVE,
    STAGED_COMMAND_TEST_ACTION,

    STAGED_COMMAND_SCENE_CAMERA_ALLOWED_SET,
    STAGED_COMMAND_PAD_RECENTRE, // request PAD_CONTROL_RECENTRE
    // operands two and three set model_camera_settings_index and
    // event_entry_selected. a zero first operand resets them to 0 and
    // EVENT_ENTRY_NONE
    STAGED_COMMAND_EVENT_ENTRY_SELECT,

    // same aim controls as the decision program. SPREAD corresponds to
    // AIM_SPREAD
    STAGED_COMMAND_AIM_LIFT,
    STAGED_COMMAND_AIM_LIFT_RANDOM,
    STAGED_COMMAND_SPREAD_SHIFT,
    STAGED_COMMAND_SPREAD_SHIFT_RANDOM,
    STAGED_COMMAND_SPREAD_STEP,
    STAGED_COMMAND_SPREAD_STEP_RANDOM,
    STAGED_COMMAND_AIM_LIFT_FROM,
    STAGED_COMMAND_LIFT_SHIFT,
    STAGED_COMMAND_LIFT_SHIFT_RANDOM,
    STAGED_COMMAND_LIFT_STRIDE,
    STAGED_COMMAND_LIFT_STRIDE_RANDOM,
    STAGED_COMMAND_PROGRAM_MARK_SET,

    STAGED_COMMAND_55, // zero length. hangs the interpreter
    STAGED_COMMANDS
};

struct StagedPoint {
    unsigned char kind; // STAGED_NONE to STAGED_STILL
    unsigned char number; // for STAGED_UNIT_KIND
    unsigned short value; // direction, index or character kind
    char pad_4[0xc];
    float point[4]; // for STAGED_STILL
};

#define STAGED_STACK_DEPTH 16
#define STAGED_STACK_CALL 0xffff // stack count reserved for calls

struct StagedStackEntry {
    unsigned char *at; // resume here, or null
    // STAGED_STACK_CALL, wait steps left or iterations left. 0 repeats forever
    unsigned short count;
    char pad_6[2];
};

struct StagedProgram {
    unsigned char running; // 1 while it replaces the decision program
    unsigned char started; // set by every run. nothing reads it
    unsigned char aim_changed; // aim source assigned this step
    unsigned char stick_bands; // copied to the stand-in each step
    // 0 disables RULE_KIND_CAMERA_SCRIPT during cutscenes
    unsigned short scene_camera_allowed;
    unsigned short steps_up; // runs since reset, capped at 0xffff
    unsigned short steps_down; // decreases to 0
    char pad_a[6];
    StagedPoint points[STAGED_POINTS];
    Vector *listed; // borrowed array for STAGED_LISTED
    unsigned char **labels; // or null for no program
    unsigned char *at; // the next command, or null
    StagedStackEntry stack[STAGED_STACK_DEPTH];
    int depth;
};

// stop execution and reset all sources to STAGED_NONE and the stick to
// STICK_REST
void staged_program_reset(StagedProgram *program);
// advance the current character's staged program one step and apply its points.
// no effect if inactive
void staged_program_run(void);
// start at labels[entry] with PAD_STAND_IN. this preserves the previous stack,
// points and counters. keep labels alive until the program ends. invalid
// characters are ignored
//
// pass null for labels to end the program. a bug then assigns the player to
// port 0 regardless of the active controller
void staged_program_start(int index, int entry, unsigned char **labels);
// supply the STAGED_LISTED array for a running program. the array must outlive
// the program. no effect if inactive
void staged_program_points_set(int index, Vector *points);

#endif
