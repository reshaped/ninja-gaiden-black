#ifndef AI_DECISION_COMMAND_CODES_H
#define AI_DECISION_COMMAND_CODES_H

// each command starts with an opcode byte. a code operand selects a unit, point
// or value as defined in decision.h
enum DecisionCommand {
    DECISION_COMMAND_STOP, // ends the run, even in a called program
    DECISION_COMMAND_CALL, // program index
    DECISION_COMMAND_RETURN,
    DECISION_COMMAND_NOTHING,
    DECISION_COMMAND_LEVEL_WAIT, // keeps this run from setting level_ready
    DECISION_COMMAND_RAISE, // sets DecisionBlock.raised
    DECISION_COMMAND_TAG_SET,
    DECISION_COMMAND_PROGRAM_MARK_SET,
    // operate on all health words or one selected word. ADD uses
    // unit_health_add_unguarded
    DECISION_COMMAND_HEALTH_FILL,
    DECISION_COMMAND_HEALTH_WORD_FILL,
    DECISION_COMMAND_HEALTH_WORD_ADD,
    DECISION_COMMAND_OTHER_SET, // select other by DecisionOther

    // variable indices occupy one byte and constants two. RANDOM excludes its
    // upper bound
    DECISION_COMMAND_COPY,
    DECISION_COMMAND_SET,
    DECISION_COMMAND_RANDOM,
    DECISION_COMMAND_ADD,
    DECISION_COMMAND_SUBTRACT,
    DECISION_COMMAND_MULTIPLY,
    DECISION_COMMAND_DIVIDE,
    DECISION_COMMAND_REMAINDER,
    DECISION_COMMAND_CLEAR,
    // borrow a variable for this command's saved value. a new site starts at 0.
    // no effect if the variable stack is full or no site is available
    DECISION_COMMAND_SITE_TAKE,
    // save the result at the most recent open site and restore the variable
    DECISION_COMMAND_SITE_STORE,
    DECISION_COMMAND_UNLATCH, // next latch starts at 0
    DECISION_COMMAND_LATCH, // restores or clears DECISION_VARIABLE_LATCH
    DECISION_COMMAND_MEASURE, // calls decision_code_measure

    // controller input for the current step
    DECISION_COMMAND_STICK_TOWARD, // toward the specified point
    DECISION_COMMAND_STICK_BANDS_SET,
    DECISION_COMMAND_GESTURE,
    DECISION_COMMAND_PRESS,
    DECISION_COMMAND_SLOT_PRESS_CLASS,
    DECISION_COMMAND_SLOT_PRESS_COMPONENT,
    DECISION_COMMAND_HOLD,
    DECISION_COMMAND_SLOT_HOLD_CLASS,
    DECISION_COMMAND_SLOT_HOLD_COMPONENT,

    DECISION_COMMAND_ACTION_COUNTDOWN_END, // sets action_countdown_over

    // POINT commands copy a point from the selected formation or facing list. a
    // byte or a variable supplies the index. a missing point leaves the value
    // unchanged
    DECISION_COMMAND_VALUE_COPY,
    DECISION_COMMAND_VALUE_FORMATION_POINT,
    DECISION_COMMAND_VALUE_FACING_POINT,
    DECISION_COMMAND_VALUE_FORMATION_POINT_BY_VARIABLE,
    // same operation as VALUE_FORMATION_POINT_BY_VARIABLE
    DECISION_COMMAND_FORMATION_BY_VARIABLE_ALT,
    // keep the current position with y set to the formation point's height
    DECISION_COMMAND_VALUE_FORMATION_HEIGHT,
    // resetting DECISION_VALUE_AIM also resets the character's aim
    DECISION_COMMAND_VALUE_RESET,
    DECISION_COMMAND_VALUE_MOVE, // distance in tenths of a world unit
    DECISION_COMMAND_VALUE_MOVE_RANDOM, // upper bound in tenths
    DECISION_COMMAND_VALUE_OFFSET, // xyz in tenths
    DECISION_COMMAND_VALUE_KEEP, // freeze the current position

    // random aim shifts take one exclusive upper bound. the other randomized
    // aim settings use two bounds
    DECISION_COMMAND_AIM_TURN,
    DECISION_COMMAND_AIM_TURN_RANDOM,
    DECISION_COMMAND_AIM_TILT,
    DECISION_COMMAND_AIM_TILT_RANDOM,
    DECISION_COMMAND_AIM_REACH,
    DECISION_COMMAND_AIM_REACH_RANDOM,
    DECISION_COMMAND_AIM_LIFT,
    DECISION_COMMAND_AIM_LIFT_RANDOM,
    DECISION_COMMAND_AIM_PERIOD,
    DECISION_COMMAND_AIM_SPREAD_SHIFT,
    DECISION_COMMAND_AIM_SPREAD_SHIFT_RANDOM,
    DECISION_COMMAND_AIM_SPREAD_STEP,
    DECISION_COMMAND_AIM_SPREAD_STEP_RANDOM,
    DECISION_COMMAND_AIM_LIFT_FROM,
    DECISION_COMMAND_LIFT_SHIFT,
    DECISION_COMMAND_LIFT_SHIFT_RANDOM,
    DECISION_COMMAND_LIFT_STRIDE,
    DECISION_COMMAND_LIFT_STRIDE_RANDOM,

    // set route_point to the next waypoint or detour. use the destination
    // itself if group_route_toward returns 0
    DECISION_COMMAND_ROUTE_TOWARD,

    // test opcodes start at FIRST_TEST and end just before INVERT. FROM
    // includes the threshold and PAST excludes it. BY_DIFFICULTY supplies one
    // operand per difficulty
    //
    // most unit tests pass if the code resolves to no unit. a missing point
    // belongs to no area and has a zeroed DecisionMeasure
    DECISION_COMMAND_FIRST_TEST, // always passes
    DECISION_COMMAND_TEST_NEVER,
    DECISION_COMMAND_TEST_NOT_STARTED,
    DECISION_COMMAND_TEST_NOT_SETTLED,
    DECISION_COMMAND_TEST_DECISION_BYTE, // CharacterInfo.decision_byte
    DECISION_COMMAND_TEST_KIND, // fails for a missing unit
    // unit number modulo operand 2 must equal operand 1
    DECISION_COMMAND_TEST_NUMBER_REMAINDER,
    DECISION_COMMAND_TEST_TAG,
    DECISION_COMMAND_TEST_PROGRAM_MARK,
    DECISION_COMMAND_TEST_PROGRAM_MARK_FROM,
    // compare to an area index. IN_AREA accepts any area except ROUTE_NONE
    DECISION_COMMAND_TEST_AREA,
    DECISION_COMMAND_TEST_IN_AREA,
    // requires a point but no waypoint toward it
    DECISION_COMMAND_TEST_NO_WAYPOINT,
    // HELD checks for UNIT_MOTION_HELD. TURNS compares chain.turns to a byte
    // and TURNED requires at least one turn
    DECISION_COMMAND_TEST_HELD,
    DECISION_COMMAND_TEST_HELD_CHAIN_TURNS,
    DECISION_COMMAND_TEST_NOT_HELD_CHAIN_TURNED,
    DECISION_COMMAND_TEST_NOT_HELD_CHAIN_TURNS,
    // counters in the selected character's state
    DECISION_COMMAND_TEST_MOVE_STEPS,
    DECISION_COMMAND_TEST_MOVE_STEPS_FROM,
    DECISION_COMMAND_TEST_CLASS_STEPS_FROM,
    DECISION_COMMAND_TEST_ACTION_STEPS_FROM,
    DECISION_COMMAND_TEST_BLOW_STEPS_FROM,
    // the current unit's motion_held_steps
    DECISION_COMMAND_TEST_HELD_STEPS_FROM,
    DECISION_COMMAND_TEST_VARIABLE,
    DECISION_COMMAND_TEST_VARIABLE_FROM,
    // search the unit's equipment and its linked units by class or component.
    // HOLDS also requires item_unit_owner_holds for the current unit. the code
    // must resolve to a unit
    DECISION_COMMAND_TEST_SLOT_ITEM_CLASS,
    DECISION_COMMAND_TEST_SLOT_ITEM_COMPONENT,
    DECISION_COMMAND_TEST_HOLDS_SLOT_ITEM_CLASS,
    DECISION_COMMAND_TEST_HOLDS_SLOT_ITEM_COMPONENT,
    // compare absolute turn and tilt. TURN_FROM, TILT_FROM, TURN_PLUS_X and
    // DISTANCE_FROM pass for codes at or above DECISION_MEASURES
    DECISION_COMMAND_TEST_TURN_FROM,
    DECISION_COMMAND_TEST_TILT_FROM,
    // angle from the second unit's heading to the first point, defaulting to
    // the origin. a bug counts a small turn across -z as nearly a full turn
    DECISION_COMMAND_TEST_OFF_FACING_FROM,
    DECISION_COMMAND_TEST_TURN_PLUS_X, // turn >= 0
    DECISION_COMMAND_TEST_DISTANCE_FROM, // horizontal distance
    // compare total health or a single word. SHARE uses hundredths of the
    // corresponding maximum
    DECISION_COMMAND_TEST_HEALTH_FROM,
    DECISION_COMMAND_TEST_HEALTH_WORD_FROM,
    DECISION_COMMAND_TEST_HEALTH_SHARE_FROM,
    DECISION_COMMAND_TEST_HEALTH_WORD_SHARE_FROM,
    // the BEFORE and SNAPSHOT tests read the previous step. LISTED checks
    // membership in a move or action list
    DECISION_COMMAND_TEST_MOVE_CLASS,
    DECISION_COMMAND_TEST_MOVE_SUBCLASS,
    DECISION_COMMAND_TEST_MOVE,
    DECISION_COMMAND_TEST_ACTION,
    DECISION_COMMAND_TEST_MOVE_LISTED,
    DECISION_COMMAND_TEST_ACTION_LISTED,
    DECISION_COMMAND_TEST_ACTION_NEXT,
    DECISION_COMMAND_TEST_MOVE_CLASS_BEFORE,
    DECISION_COMMAND_TEST_MOVE_SUBCLASS_BEFORE,
    DECISION_COMMAND_TEST_MOVE_BEFORE,
    DECISION_COMMAND_TEST_SNAPSHOT_ACTION,
    DECISION_COMMAND_TEST_MOVE_BEFORE_LISTED,
    DECISION_COMMAND_TEST_SNAPSHOT_ACTION_LISTED,
    DECISION_COMMAND_TEST_PART_USED, // the current unit's part_used
    // the ahead_distance or headroom of the current state's surroundings
    DECISION_COMMAND_TEST_AHEAD_DISTANCE_FROM,
    DECISION_COMMAND_TEST_HEADROOM_FROM,
    // probe from points[0] along local x. distance is in tenths of a world
    // unit. CLEAR requires a miss and BLOCKED a hit. GROUP_KIND_PASSED_OVER
    // fails both. a miss can also fail CLEAR
    DECISION_COMMAND_TEST_CLEAR_MINUS_X,
    DECISION_COMMAND_TEST_BLOCKED_MINUS_X,
    DECISION_COMMAND_TEST_CLEAR_PLUS_X,
    DECISION_COMMAND_TEST_BLOCKED_PLUS_X,
    // chain_open_steps or chain_closed_steps
    DECISION_COMMAND_TEST_CHAIN_OPEN_STEPS_PAST,
    DECISION_COMMAND_TEST_CHAIN_CLOSED_STEPS_PAST,
    // probe between the two units' points[0] with probe_segment_pass_8_to_13
    DECISION_COMMAND_TEST_CLEAR_LINE,
    // angle from the second unit's z axis toward the first unit
    DECISION_COMMAND_TEST_OFF_Z_AXIS_FROM,
    // test visibility at points[0] for units, otherwise at the selected point
    // or the origin if missing. camera-faded units always fail
    DECISION_COMMAND_TEST_VISIBLE,
    // height of the first point above the second, in signed tenths. missing
    // either point passes the test
    DECISION_COMMAND_TEST_ABOVE_FROM,
    // compare the two points along a direction in the second unit's body space.
    // the first must be ahead of or level with the second. missing either point
    // passes the test
    DECISION_COMMAND_TEST_NOT_BEHIND,
    // last contact was CONTACT_STRUCK by an item matching this class or
    // component
    DECISION_COMMAND_TEST_STRUCK_BY_ITEM_CLASS,
    DECISION_COMMAND_TEST_STRUCK_BY_ITEM_COMPONENT,
    // health_total has fallen since two steps ago
    DECISION_COMMAND_TEST_HEALTH_LOST,
    // test a DecisionCondition. fails for a missing unit
    DECISION_COMMAND_TEST_CONDITION,
    DECISION_COMMAND_TEST_CHANCE_BY_DIFFICULTY, // in hundredths
    // move_steps of the selected unit
    DECISION_COMMAND_TEST_MOVE_STEPS_BY_DIFFICULTY,
    DECISION_COMMAND_TEST_MOVE_STEPS_FROM_BY_DIFFICULTY,
    DECISION_COMMAND_TEST_VARIABLE_BY_DIFFICULTY,
    DECISION_COMMAND_TEST_VARIABLE_FROM_BY_DIFFICULTY,
    DECISION_COMMAND_TEST_DIFFICULTY, // the saved game's difficulty
    DECISION_COMMAND_TEST_DIFFICULTY_FROM,
    DECISION_COMMAND_TEST_MAP, // map_current
    DECISION_COMMAND_TEST_GROUP, // current_info->group
    DECISION_COMMAND_TEST_STRUCK_AHEAD,
    DECISION_COMMAND_TEST_AIMING, // aim state other than AIM_NONE
    DECISION_COMMAND_INVERT, // invert the next test

    // all tests joined by AND must pass. OR separates alternatives. only the
    // first passing branch normally runs. STOP and RETURN can interrupt a skip
    // and let a failed or later branch run too
    //
    // each test opens a block. AND, OR, ELSE_IF and END each close one
    DECISION_COMMAND_AND,
    DECISION_COMMAND_OR,
    DECISION_COMMAND_ELSE_IF,
    DECISION_COMMAND_END,
    DECISION_COMMANDS
};

// OTHER_SET only replaces other on a successful lookup. KIND_ANY accepts any
// kind except in KIND_NUMBER mode
enum DecisionOther {
    DECISION_OTHER_PLAYER,
    DECISION_OTHER_SELF,
    // the first two select a carrier. the SELF variants select a unit attached
    // to or released from the current one
    DECISION_OTHER_HUNG_FROM,
    DECISION_OTHER_RELEASED_FROM,
    DECISION_OTHER_HUNG_FROM_SELF,
    DECISION_OTHER_RELEASED_FROM_SELF,
    // match kind and number. KIND_ANY finds nothing
    DECISION_OTHER_KIND_NUMBER,
    DECISION_OTHERS
};

// the WITHIN modes limit distance from screen center. a signed byte gives the
// limit in hundredths of the distance to the edge. CLEAR also requires an
// unobstructed probe_segment_pass_8_to_13. unknown modes fail
enum DecisionVisible {
    DECISION_VISIBLE_SCREEN_CLEAR,
    DECISION_VISIBLE_WITHIN_CLEAR,
    DECISION_VISIBLE_SCREEN,
    DECISION_VISIBLE_WITHIN
};

// TEST_CONDITION fails for a missing unit but accepts unknown conditions
enum DecisionCondition {
    DECISION_CONDITION_FACE_POINT_SET,
    DECISION_CONDITION_GOAL_SET,
    // global countdown check, independent of the unit
    DECISION_CONDITION_COUNTDOWNS_ALL_RUNNING,
    DECISION_CONDITION_SKINNED_PASS, // by unit_has_skinned_pass
    // test the corresponding bit in contact_normals[0]
    DECISION_CONDITION_NORMAL_MINUS_Z,
    DECISION_CONDITION_NORMAL_PLUS_Z,
    DECISION_CONDITION_NORMAL_MINUS_X,
    DECISION_CONDITION_NORMAL_PLUS_X,
    DECISION_CONDITION_NORMAL_DOWN,
    DECISION_CONDITION_NORMAL_UP,
    DECISION_CONDITION_NORMAL_LEVEL,
    // global check. no CHAR_YONIN may be in motion 0x19a or 0x19b and every
    // ITEM_HITODAMA must be in EFFECT_HITODAMA_FADE_MOVE
    DECISION_CONDITION_YONIN_AND_HITODAMA_CLEAR,
    // clear probe_segment_pass_8_to_13 between the two units' points[0]
    DECISION_CONDITION_CLEAR_LINE,
    DECISION_CONDITION_SURROUNDINGS_FOUND,
    DECISION_CONDITION_HEADING_IN_RANGE, // surroundings heading
    DECISION_CONDITION_ENABLED, // by unit_enabled
    DECISION_CONDITION_INVULNERABLE // nonzero invulnerable_steps
};

#endif
