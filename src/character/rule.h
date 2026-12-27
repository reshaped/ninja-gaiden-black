// rules test the current state or the previous step's snapshot and _before
// fields. hit records, hold rules and state scales use the same conditions
#ifndef CHARACTER_RULE_H
#define CHARACTER_RULE_H

#include "character/file.h"
#include "math/vector.h"

struct Blow;
struct Unit;

// override the unit kind with word_a for unit_taken_kind
#define RULE_KIND_TAKEN_KIND 0x1
// float_a through float_c give the local origin for this move class
#define RULE_KIND_CLASS_OFFSET 0x2
#define RULE_KIND_PART 0x3 // byte_a selects rule_part
#define RULE_KIND_MOVE_PART 0x4 // byte_a selects move_part
// preserve root offset and matrix at motion start
#define RULE_KIND_KEEPS_ROOT_OFFSET 0x5
// float_a through float_c set the initial root offset
#define RULE_KIND_ROOT_OFFSET 0x6
// preserve the matrix at motion start
#define RULE_KIND_KEEPS_MATRIX 0x7
// float_a sets the search radius for collision/column_rest.h
#define RULE_KIND_LEDGE_REACH 0x8
#define RULE_KIND_BRINK_REACH 0x9
// byte_a selects a SURFACE_RULE_ (character/surface.h). float_a divides the
// turn angle for each step
#define RULE_KIND_SURFACE 0xa
// rotate by word_a about the AXIS_ or TURN_AXIS_ in byte_a
#define RULE_KIND_START_TURN 0xc // at move start
// apply in the movement pass when the motion starts
#define RULE_KIND_STEP_TURN 0xd
#define RULE_KIND_BODY_TURN 0xe // unit space to body space
// unit_move_turn also updates the up vector for these axes
#define TURN_AXIS_X_UP 3
#define TURN_AXIS_Y_UP 4
#define TURN_AXIS_Z_UP 5
// shift by float_a through float_c in local space
#define RULE_KIND_START_SHIFT 0xf // at move start
// apply in the movement pass when the motion starts
#define RULE_KIND_STEP_SHIFT 0x10
// snap to the point on part byte_a at move start
#define RULE_KIND_SHIFT_TO_PART 0x11
#define RULE_KIND_HEADING 0x12 // heading in word_a
#define RULE_KIND_TURN_RATE 0x13 // turn limit per step in word_a
#define RULE_KIND_MOTION_RATE 0x14 // set motion_rate from float_a
// at move step word_a, adopt the successor's class or action
#define RULE_KIND_NEXT_CLASS_STEP 0x15
#define RULE_KIND_NEXT_ACTION_STEP 0x16
// reach the goal at move step word_a
#define RULE_KIND_GOAL_STEPS 0x17
// word_a sets the action step threshold for transitions
#define RULE_KIND_ACTION_STEPS 0x18
#define RULE_KIND_DROP_STEP 0x19 // call unit_drop at move step word_a
#define RULE_KIND_MOVE 0x1a // word_a sets rule_move
// jump height in float_a and range in float_b
#define RULE_KIND_JUMP 0x1b
// support search depth in float_a and wall reach in float_b
#define RULE_KIND_SURFACE_REACH 0x1c
// initial velocity in local coordinates, float_a through float_c
#define RULE_KIND_VELOCITY 0x1d
// add the local offset in float_a through float_c, divided by word_a if nonzero
#define RULE_KIND_AHEAD_POINT 0x1e
// forward speed is float_a at move step word_a and changes by float_b per step.
// clamp the reference step to at least 1
#define RULE_KIND_AHEAD_SPEED 0x1f
// maximum speed, acceleration and deceleration in float_a through float_c
#define RULE_KIND_SPEEDS 0x20
// float_a through float_c give a target for another character in this unit's
// local space (current_face_by_rules)
#define RULE_KIND_FACING_GOAL 0x21 // target position
#define RULE_KIND_FACING_DIRECTION 0x22 // facing vector
#define RULE_KIND_LOSS_SCALE 0x23 // damage multiplier in float_a
// byte_a selects the reaction key for the specified part and byte_b its health
// word. words outside HEALTH_WORDS prevent direct damage to the part. 0xff also
// excludes it from strike targeting
#define RULE_KIND_PART_HEALTH 0x24
#define RULE_KIND_LOSS_SHARE 0x25 // see unit_rule_loss
#define RULE_KIND_MOVE_COUNT 0x26 // byte_a indexes move_counts
// pull toward the strike target from move step word_a through word_b
#define RULE_KIND_PULL_STEPS 0x27
// byte_a selects the blow stance rule, byte_b the position mode
#define RULE_KIND_STANCE_AND_OFFSET 0x28
// byte_a selects the response to the specified item kind
#define RULE_KIND_UNSTRUCK_ITEM_ANSWER 0x29 // no hit
#define RULE_KIND_PARRY_ITEM_ANSWER 0x2a // parried hit
// fallback when neither response applies
#define RULE_KIND_ITEM_ANSWER 0x2b
// byte_a == 1 disables unit_ground_below
#define RULE_KIND_GROUND_PROBE 0x2c
// select a LINK_MOVE_ mode in byte_a and a move in word_a based on the other
// character's unit_taken_kind
#define RULE_KIND_HUNG_MOVE 0x2d // hanging character
#define RULE_KIND_RELEASED_MOVE 0x2e // released character
#define LINK_MOVE_START 1 // start the specified move
// inherit the carrier's motion with the specified move
#define LINK_MOVE_TAKE_OVER 3
// byte_a == 0 aligns heading_up with the ground normal. 1 also aligns body_up
#define RULE_KIND_AXES 0x2f
// word_a selects a camera request script. byte_a == 1 blocks it in
// PAD_CONTROL_STICK, PAD_CONTROL_STICK_ALT, PAD_CONTROL_KEEP_ORBIT and
// PAD_CONTROL_MOVE
#define RULE_KIND_CAMERA_SCRIPT 0x30
#define RULE_KIND_LOOK 0x31 // look target mode in byte_a

#define UNIT_RULE_KINDS 50

// unit_state_meets compares value against the requested state. conditions from
// UNIT_CONDITION_PART_USED onward always read live state
enum UnitCondition {
    UNIT_CONDITION_ALWAYS,
    UNIT_CONDITION_MOVE_CLASS,
    UNIT_CONDITION_MOVE_SUBCLASS,
    UNIT_CONDITION_MOVE,
    UNIT_CONDITION_ACTION, // CharacterState.action
    UNIT_CONDITION_MOVE_LISTED, // move list index
    UNIT_CONDITION_NEXT_MOVE, // successor move
    UNIT_CONDITION_MOVE_NOW, // current move, always fails for STATE_BEFORE
    UNIT_CONDITION_PART_USED, // part_used index
    // high byte indexes decision.move_counts. low byte gives the expected count
    UNIT_CONDITION_MOVE_COUNT,
    // match an equipped item by class or component, including linked units
    UNIT_CONDITION_SLOT_ITEM_CLASS,
    UNIT_CONDITION_SLOT_ITEM_COMPONENT,
    // newly pressed key, specified directly or by slot
    UNIT_CONDITION_PRESSED,
    UNIT_CONDITION_SLOT_PRESSED,
    // held key, specified directly or by slot
    UNIT_CONDITION_HELD,
    UNIT_CONDITION_SLOT_HELD,
    // test unit_striker_carrier_gone or its inverse. ignore value
    UNIT_CONDITION_STRIKER_CARRIER_GONE,
    UNIT_CONDITION_STRIKER_CARRIER_THERE,
    UNIT_CONDITION_KIND, // the unit's kind
    // end of hit, hold rule and state scale tables
    UNIT_CONDITION_END
};

#define UNIT_CONDITION_MASK 0xff // low byte selects UnitCondition
// UnitRuleMode can restrict the search to marked or unmarked rules
#define UNIT_CONDITION_MARK 0x8000

// optional second test against test_a and test_b. move_steps and the other
// unit's move come from the requested state. the caller supplies argument and
// other. unknown tests pass
#define UNIT_TEST_MASK 0x7f00
#define UNIT_TEST_STEPS_REACHED 0x100 // move_steps >= test_a
#define UNIT_TEST_STEPS 0x200 // move_steps == test_a
#define UNIT_TEST_ARGUMENT 0x300 // argument == test_a
// hits require chain.started == 0. rules always pass this test
#define UNIT_TEST_UNCHAINED 0x400
// argument lies between the low and high bytes of test_a, inclusive
#define UNIT_TEST_ARGUMENT_BETWEEN 0x500
// match the item named by argument against class_id or component test_b
#define UNIT_TEST_ITEM_CLASS 0x600
#define UNIT_TEST_ITEM_COMPONENT 0x700
// additionally require move_steps >= test_a
#define UNIT_TEST_STEPS_ITEM_CLASS 0x800
#define UNIT_TEST_STEPS_ITEM_COMPONENT 0x900
#define UNIT_TEST_RULE_ARGUMENT 0xa00 // same as UNIT_TEST_ARGUMENT
// other has kind test_a and move test_b
#define UNIT_TEST_OTHER_MOVE 0xb00
// require argument == test_a and the other unit's move in list test_b
#define UNIT_TEST_OTHER_MOVE_LISTED 0xc00
#define UNIT_TEST_DIFFICULTY 0xd00 // difficulty == test_b

// select a state and filter rules by mark
enum UnitRuleMode {
    UNIT_RULE_NOW,
    UNIT_RULE_BEFORE,
    UNIT_RULE_NOW_UNMARKED,
    UNIT_RULE_NOW_MARKED,
    UNIT_RULE_BEFORE_UNMARKED,
    // marked rules use the current state, unmarked rules the previous state
    UNIT_RULE_BY_MARK
};

// kind determines how to interpret the fields starting at byte_a
struct UnitRule {
    unsigned char kind; // a RULE_KIND_, or 0 for the end of the section
    char pad_1;
    // a UnitCondition, a UNIT_TEST_ and UNIT_CONDITION_MARK
    unsigned short condition;
    unsigned short value; // comparison value for UnitCondition
    unsigned short test_a;
    unsigned short test_b;
    char pad_a[2];
    unsigned char byte_a;
    unsigned char byte_b;
    unsigned short word_a;
    unsigned short word_b;
    char pad_12[2];
    float float_a;
    float float_b;
    float float_c;
};

// inclusive bounds for one rule kind. both pointers are null if absent
struct UnitRuleRange {
    UnitRule *first;
    UnitRule *last;
};

// rule kind in the low 32 bits and UnitRuleMode in the high 32 bits
// @hack type: one 64-bit key holds the kind and the mode. two int parameters
// can carry them separately
typedef unsigned __int64 UnitRuleKey;
#define UNIT_RULE_KEY(kind, mode) ((UnitRuleKey)(mode) << 32 | (kind))

// test only the primary condition against STATE_NOW or STATE_BEFORE
int unit_state_meets(Unit *unit, int previous, int condition, int value);
// match the blow's part_key, side, stance and unit_class and test the primary
// condition on the defender's current state
int reaction_group_applies(Blow *blow, ReactionGroup *group, Unit *unit);

// search in file order and return null if no rule matches

// first rule matching the kind and mode in key. argument and other supply the
// optional second test. tests that need other fail if it is null
UnitRule *unit_rule(Unit *unit, UnitRuleKey key, int argument = 0,
                    Unit *other = 0);
// use UNIT_RULE_NOW
static inline UnitRule *unit_rule_now(Unit *unit, int kind)
{
    return unit_rule(unit, UNIT_RULE_KEY(kind, UNIT_RULE_NOW));
}
// test a rule against the current or previous state
int unit_rule_applies_now(UnitRule *rule, Unit *unit, Unit *other,
                          int argument);
int unit_rule_applied_before(UnitRule *rule, Unit *unit, Unit *other,
                             int argument);
// first rule of this kind regardless of condition
UnitRule *unit_rule_first(Unit *unit, int kind);
// first unconditional rule of this kind or one matching move_class through
// UNIT_CONDITION_MOVE_CLASS. ignore the second test
UnitRule *unit_rule_for_class(Unit *unit, int kind, unsigned short move_class);

// search unmarked rules in UNIT_RULE_NOW with no argument or other unit
// @hack link: __forceinline keeps this inline in unit_rule_move and
// unit_surface_rule
__forceinline UnitRule *unit_rule_unmarked(Unit *unit, int kind)
{
    UnitRule *last = 0;
    UnitRule *rule = (UnitRule *)unit_section(unit, UNIT_RULES);
    if (!rule) {
        return 0;
    }
    UnitRuleRange *ranges =
        (UnitRuleRange *)unit_section(unit, UNIT_RULE_RANGES);
    if (ranges) {
        rule = ranges[kind].first;
        if (!rule) {
            return 0;
        }
        last = ranges[kind].last;
    }
    // @hack spelling: clear rule after the loop instead of returning the first
    // match directly
    int found = 0;
    for (; rule->kind; rule++) {
        if (rule->kind != kind || (rule->condition & UNIT_CONDITION_MARK)) {
            continue;
        }
        found = unit_rule_applies_now(rule, unit, 0, 0);
        if (found || last == rule) {
            break;
        }
    }
    if (!found) {
        rule = 0;
    }
    return rule;
}

// first RULE_KIND_TAKEN_KIND override regardless of condition, or the unit's
// actual kind. null gives MOVE_PARTNER_NONE
int unit_taken_kind(Unit *unit);

// these lookups use the current state unless noted. outputs are optional.
// return 0 without writing if no rule applies
int unit_rule_heading(int *heading, Unit *unit);
int unit_rule_turn_rate(int *rate, Unit *unit);
int unit_rule_goal_steps(unsigned short *steps, Unit *unit);
int unit_rule_action_steps(unsigned short *steps, Unit *unit);
int unit_rule_move(Unit *unit, unsigned short *move); // unmarked rules only
int unit_rule_jump(float *height, float *distance, Unit *unit);
int unit_rule_surface_reach(float *depth, float *reach, Unit *unit);
int unit_rule_velocity(Vector *velocity, Unit *unit);
int unit_rule_speeds(float *fastest, float *gain, float *slowing, Unit *unit);
int unit_rule_loss_scale(Unit *unit, float *scale); // previous step
int unit_rule_part_health(unsigned char *part_key, unsigned char *word,
                          Unit *unit, unsigned short part);
// use last step's damage split. byte_a selects the affected part key. keep
// float_a of the damage here and transfer float_b to health word byte_b of the
// unit with kind word_a
int unit_rule_loss(unsigned char *part_key, Unit *unit,
                   unsigned short *taker_kind, unsigned char *word, float *kept,
                   float *taken);
int unit_rule_pull_steps(unsigned short *first, unsigned short *last,
                         Unit *unit, unsigned short argument);
// write the selected stance rule and position mode if the rule exists
int unit_rule_stance_and_offset(unsigned char *stance_rule,
                                unsigned char *position_mode, Unit *unit);
int unit_rule_unstruck_item_answer(unsigned char *answer, Unit *unit,
                                   unsigned short item_kind);
int unit_rule_parry_item_answer(unsigned char *answer, Unit *unit,
                                unsigned short item_kind);
int unit_rule_item_answer(unsigned char *answer, Unit *unit,
                          unsigned short item_kind);
// choose a move for a hanging or released character by its unit_taken_kind.
// *how receives the LINK_MOVE_ mode
int unit_rule_hung_move(unsigned char *how, unsigned short *move, Unit *unit,
                        int kind);
int unit_rule_released_move(unsigned char *how, unsigned short *move,
                            Unit *unit, int kind);

// remove motion along the surface rule's selected axes, defaulting to y. which
// selects UNIT_RULE_NOW or UNIT_RULE_BEFORE. to may alias from
void unit_axes_take_out(Unit *unit, Vector *to, const Vector *from, int which);

#endif
