// transition bytecode. see transition_flags.h for TRANSITION_COMMAND_FLAG
#ifndef CHARACTER_TRANSITION_COMMANDS_H
#define CHARACTER_TRANSITION_COMMANDS_H

// commands start with a one-byte opcode. operands are bytes unless marked as
// little-endian words. a test can fail. commands that only set state always
// succeed.
//
// heights and distances use tenths of a world unit. _REACH and _ABOVE include
// the lower bound, _PAST excludes it, and _WITHIN includes the upper bound.
// tests without a suffix usually require equality.
//
// _FORWARD sets transition_search_forward on success. _LISTED specifies a move
// or action list in the character file.
//
// linked unit queries take a kind or KIND_ANY as a word. _MOVE adds a move
// number as a word. _ACTION adds an action byte. see character/links.h for the
// four directions.
//   HUNG_FROM          current_hung_from
//   RELEASED_FROM      current_released_from
//   HANGING            unit_hung_from_current
//   RELEASED_HANGING   unit_released_from_current
//
// item queries search this character's slots before linked units. _CLASS takes
// a class_id word, _COMPONENT a component, and other queries a slot for
// current_slot_item. SLOT_PRESSED and SLOT_HELD test the slot key. these tests
// require current_item_usable and move_item_take, as do TAKE_ITEM_CLASS,
// TAKE_ITEM_COMPONENT and TAKE_SLOT_ITEM. TAKE_ITEM_IN_HAND_ skips the
// usability check
//
// successful PRESSED tests set transition_key_taken for both keys and slots.
//
// @hack link: making the _COMPONENT commands and TRANSITION_COMMAND_CHARGE_BAND
// enumerators instead of macros changes current_links_and_tallies_update,
// drop_trail_queue and trail_blade_ribbon_queue
enum TransitionCommand {
    TRANSITION_COMMAND_END = 0,
    // invert the next result. two inversions cancel
    TRANSITION_COMMAND_NOT = 2,
    // run alternatives until one succeeds, then resume after ALTERNATIVES_END.
    // stop the program if none succeeds
    TRANSITION_COMMAND_ALTERNATIVE = 3,
    TRANSITION_COMMAND_ALTERNATIVES_END = 4,
    // _NEXT makes ACTION and ACTION_LISTED test action_next. on a miss,
    // _PREVIOUS also checks previous_action[1] or previous_action_next[1]. both
    // ACTION_NEXT tests use the latter. SNAPSHOT_ACTION reads snapshot.action
    // separately.
    //
    // both settings last until program end. a pending hit or
    // transition_guard_held blocks them. a tallied parry lets _NEXT ignore the
    // guard check
    TRANSITION_COMMAND_ACTION_TESTS_NEXT = 5,
    TRANSITION_COMMAND_ACTION_TESTS_PREVIOUS = 6,
    TRANSITION_COMMAND_PASS = 7, // unused operand
    TRANSITION_COMMAND_CHOOSE = 8, // move number (word)
    TRANSITION_COMMAND_CHOOSE_AGAIN = 9, // repeat current move
    // use current_blow_resolve's result and any move it selects
    TRANSITION_COMMAND_BLOW = 10,
    // select rule_move. the loader mistakenly discards a program that relies on
    // this command alone to choose a move
    TRANSITION_COMMAND_CHOOSE_RULE_MOVE = 11,
    TRANSITION_COMMAND_TAKE_ITEM_CLASS = 12,
#define TRANSITION_COMMAND_TAKE_ITEM_COMPONENT 13
    TRANSITION_COMMAND_TAKE_SLOT_ITEM = 14, // the slot
    TRANSITION_COMMAND_EFFECT = 15, // for move_event, on the unit
    TRANSITION_COMMAND_KIND = 16, // a word
    TRANSITION_COMMAND_MOVE = 17, // a word
    TRANSITION_COMMAND_SUBCLASS = 18,
    TRANSITION_COMMAND_ACTION = 19,
    TRANSITION_COMMAND_MOVE_LISTED = 20,
    TRANSITION_COMMAND_ACTION_LISTED = 21,
    TRANSITION_COMMAND_MOVE_BEFORE = 22, // a word
    TRANSITION_COMMAND_SNAPSHOT_ACTION = 23,
    TRANSITION_COMMAND_MOVE_BEFORE_LISTED = 24,
    TRANSITION_COMMAND_SNAPSHOT_ACTION_LISTED = 25,
    TRANSITION_COMMAND_PREVIOUS_MOVE = 26, // a word
    TRANSITION_COMMAND_PREVIOUS_MOVE_ACTION = 27,
    TRANSITION_COMMAND_PREVIOUS_MOVE_LISTED = 28,
    TRANSITION_COMMAND_NEXT_MOVE = 29, // successor move (word)
    TRANSITION_COMMAND_NEXT_MOVE_ACTION = 30,
    TRANSITION_COMMAND_HUNG_FROM_MOVE = 31,
    TRANSITION_COMMAND_HUNG_FROM_ACTION = 32,
    TRANSITION_COMMAND_RELEASED_FROM_MOVE = 33,
    TRANSITION_COMMAND_RELEASED_FROM_ACTION = 34,
    TRANSITION_COMMAND_HANGING_MOVE = 35,
    TRANSITION_COMMAND_HANGING_ACTION = 36,
    TRANSITION_COMMAND_RELEASED_HANGING_MOVE = 37,
    TRANSITION_COMMAND_RELEASED_HANGING_ACTION = 38,
    // class_id and move, both words. test the first owned item of that class
    TRANSITION_COMMAND_OWNED_ITEM_MOVE = 39,
    // require UNIT_MOTION_HELD. _TURN also tests chain.turns
    TRANSITION_COMMAND_MOTION_HELD_FORWARD = 40,
    TRANSITION_COMMAND_MOTION_HELD = 41,
    TRANSITION_COMMAND_MOTION_HELD_TURN_FORWARD = 42,
    TRANSITION_COMMAND_MOTION_HELD_TURN = 43,
    TRANSITION_COMMAND_SEARCH_FORWARD = 44,
    TRANSITION_COMMAND_STICK_BAND = 45, // STICK_ bits
    TRANSITION_COMMAND_STICK_HEADING = 46, // a word of sectors
    // gesture code and, for _WITHIN, maximum age in steps. success sets
    // transition_history_restart
    TRANSITION_COMMAND_GESTURE = 47,
    TRANSITION_COMMAND_GESTURE_WITHIN = 48,
    TRANSITION_COMMAND_RESTART_HISTORY = 49,
    // minimum steps in a single stick band. a stand-in only needs to be off
    // center
    TRANSITION_COMMAND_STICK_STEADY = 50,
    // key code. _IN adds limit and skip. _TOWARD adds bands and a sector mask
    // (word)
    TRANSITION_COMMAND_PRESSED = 51,
    TRANSITION_COMMAND_PRESSED_IN = 52,
    TRANSITION_COMMAND_TAKE_KEY = 53, // sets transition_key_taken
    TRANSITION_COMMAND_PRESSED_TOWARD = 54,
    TRANSITION_COMMAND_HELD = 55, // a key, and the steps for current_held
    TRANSITION_COMMAND_HAS_ITEM_CLASS = 56,
#define TRANSITION_COMMAND_HAS_ITEM_COMPONENT 57
    // the item is in the unit's hand (item_unit_owner_holds), usable or not
    TRANSITION_COMMAND_TAKE_ITEM_IN_HAND_CLASS = 58,
#define TRANSITION_COMMAND_TAKE_ITEM_IN_HAND_COMPONENT 59
    // item selector followed by the equivalent key query operands
    TRANSITION_COMMAND_SLOT_PRESSED_CLASS = 60,
    TRANSITION_COMMAND_SLOT_PRESSED_IN_CLASS = 61,
    TRANSITION_COMMAND_SLOT_PRESSED_TOWARD_CLASS = 62,
    TRANSITION_COMMAND_SLOT_HELD_CLASS = 63,
#define TRANSITION_COMMAND_SLOT_PRESSED_COMPONENT 64
#define TRANSITION_COMMAND_SLOT_PRESSED_IN_COMPONENT 65
#define TRANSITION_COMMAND_SLOT_PRESSED_TOWARD_COMPONENT 66
#define TRANSITION_COMMAND_SLOT_HELD_COMPONENT 67
    TRANSITION_COMMAND_SLOT_PRESSED = 68,
    TRANSITION_COMMAND_SLOT_PRESSED_IN = 69,
    TRANSITION_COMMAND_SLOT_PRESSED_TOWARD = 70,
    TRANSITION_COMMAND_SLOT_HELD = 71,
    TRANSITION_COMMAND_CAN_SPEND_CLASS = 72, // unit_can_spend_item
#define TRANSITION_COMMAND_CAN_SPEND_COMPONENT 73
    TRANSITION_COMMAND_FLAG = 74, // a TRANSITION_FLAG_
    // TRANSITION_HEADING_ and allowed sectors (word)
    TRANSITION_COMMAND_HEADING = 75,
    TRANSITION_COMMAND_MOVE_STEPS = 76,
    TRANSITION_COMMAND_MOVE_STEPS_REACH = 77,
    TRANSITION_COMMAND_MOVE_STEPS_WITHIN = 78,
    TRANSITION_COMMAND_CLASS_STEPS_REACH = 79,
    TRANSITION_COMMAND_ACTION_STEPS_REACH = 80,
    TRANSITION_COMMAND_BLOW_STEPS_REACH = 81,
    TRANSITION_COMMAND_MOTION_HELD_STEPS_REACH_FORWARD = 82,
    TRANSITION_COMMAND_MOTION_HELD_STEPS_REACH = 83,
    TRANSITION_COMMAND_SURFACE_TILT = 84, // ANGLE_BAND_ bits
    TRANSITION_COMMAND_SURFACE_HEADING = 85, // a word of sectors
    TRANSITION_COMMAND_TRAVEL = 86, // a TRANSITION_TRAVEL_
    TRANSITION_COMMAND_SNAPSHOT_PITCH = 87, // a TRANSITION_PITCH_
    TRANSITION_COMMAND_LEVEL_GROUND_HEIGHT_REACH = 88,
    TRANSITION_COMMAND_GROUND_HEIGHT_REACH = 89,
    TRANSITION_COMMAND_AHEAD_DISTANCE_REACH = 90, // minimum distance (word)
    TRANSITION_COMMAND_AHEAD_TILT = 91, // ANGLE_BAND_ bits
    TRANSITION_COMMAND_HEADROOM_REACH = 92,
    // height of the hold target above level ground or the unit. use the origin
    // if there is no target
    TRANSITION_COMMAND_HOLD_TARGET_ABOVE_GROUND = 93,
    TRANSITION_COMMAND_HOLD_TARGET_ABOVE = 94,
    // signed height. see PARTNER_OR_STRUCK in transition_flags.h
    TRANSITION_COMMAND_PARTNER_OR_STRUCK_ABOVE = 95,
    TRANSITION_COMMAND_MARK = 96, // the state's program_mark
    TRANSITION_COMMAND_MARK_REACH = 97,
    // part index. the selected local axis must point in the given direction or
    // at right angles to it
    TRANSITION_COMMAND_PART_Z_UP = 98,
    TRANSITION_COMMAND_PART_Y_UP = 99,
    TRANSITION_COMMAND_PART_X_AHEAD = 100,
    // two parts. require first.z >= second.z in unit space
    TRANSITION_COMMAND_PART_AHEAD = 101,
    // TRANSITION_SPEED_ and minimum speed in hundredths
    TRANSITION_COMMAND_SPEED = 102,
    TRANSITION_COMMAND_HIGHEST_POINT_ABOVE = 103, // height above unit
    TRANSITION_COMMAND_PREVIOUS_LEDGE_HEIGHT_REACH = 104, // ledges[1].point.y
    TRANSITION_COMMAND_CARRIED_MOVES_REACH = 105,
    TRANSITION_COMMAND_ANGLED_JUMPS_REACH = 106,
    TRANSITION_COMMAND_WATER_DISTANCE = 107, // signed
    TRANSITION_COMMAND_CHAINS_STARTED_REACH = 108,
    TRANSITION_COMMAND_CHAINS_ENDED_REACH = 109,
    TRANSITION_COMMAND_MOVE_REPEATS = 110,
    TRANSITION_COMMAND_MOVE_REPEATS_REACH = 111,
    TRANSITION_COMMAND_SNAPSHOT_MOVE_REPEATS = 112,
    TRANSITION_COMMAND_SNAPSHOT_MOVE_REPEATS_REACH = 113,
    // remainder followed by divisor for the unit number
    TRANSITION_COMMAND_NUMBER_MODULO = 114,
    TRANSITION_COMMAND_HUNG_FROM = 115,
    TRANSITION_COMMAND_RELEASED_FROM = 116,
    TRANSITION_COMMAND_HANGING = 117,
    TRANSITION_COMMAND_RELEASED_HANGING = 118,
    // the linked unit must be in the current unit's contact pairs
    TRANSITION_COMMAND_RELEASED_FROM_PAIRED = 119,
    TRANSITION_COMMAND_RELEASED_HANGING_PAIRED = 120,
    TRANSITION_COMMAND_CONTROL_STEPS_REACH = 121, // pad_control.action_steps
    TRANSITION_COMMAND_ENABLED_STEPS_REACH = 122, // while enabled
    TRANSITION_COMMAND_MENU_DONE_STEPS_REACH = 123,
    TRANSITION_COMMAND_MOVE_TIMED_STEPS_REACH = 124, // while move_timed
    TRANSITION_COMMAND_CHAIN_OPEN_STEPS_PAST = 125,
    TRANSITION_COMMAND_CHAIN_CLOSED_STEPS_PAST = 126,
    // STICK_ mask for unit_mash_band. PARTNER_ tests the hold partner and fails
    // without one
    TRANSITION_COMMAND_MASH_BAND = 127,
    TRANSITION_COMMAND_PARTNER_MASH_BAND = 128,
    // slot and expected character_slot_value
    TRANSITION_COMMAND_SLOT_VALUE = 129,
    TRANSITION_COMMAND_SLOT_VALUE_REACH = 130,
#define TRANSITION_COMMAND_CHARGE_BAND 131 // TRANSITION_CHARGE_ bits
    TRANSITION_COMMAND_CLASS = 132,
    TRANSITION_COMMAND_NEXT_CLASS = 133, // the class of the next move
    // move number (word) and target class. require a living DEALT_TOOK target
    // in this class that the move can hold, with no pending hit. save its index
    // in hold_partner_index
    TRANSITION_COMMAND_CAN_HOLD_STRUCK = 134,
    // only PAD_KEY_ATTACK presses may precede this key. pad_queue_steps_to must
    // exceed transition_drop_steps and replaces it on success
    TRANSITION_COMMAND_TAKE_KEY_THROUGH_ATTACK = 135,
    // allow any preceding keys and leave transition_drop_steps unchanged
    TRANSITION_COMMAND_KEY_QUEUED_BEYOND = 136,
    TRANSITION_COMMAND_CHAIN_OPEN_STEPS_KEPT_PAST = 137,
    TRANSITION_COMMAND_CHAIN_IDLE_STEPS_PAST = 138,
    // require goal_set on the linked unit
    TRANSITION_COMMAND_RELEASED_HANGING_GOAL = 139,
    TRANSITION_COMMAND_KEY_ITEM = 140, // a use, for unit_key_item_allows
    TRANSITION_COMMAND_TURNS_REACH = 141, // chain.turns
    // chain.turns exceeds the operand or equals it while motion is free
    TRANSITION_COMMAND_TURN_ENDED = 142,
    // high byte of a signed angle. minimum elevation of body z above level
    TRANSITION_COMMAND_BODY_PITCH_REACH = 143,
    TRANSITION_COMMAND_ACTION_NEXT = 144,
    TRANSITION_COMMAND_ACTION_NEXT_LISTED = 145,
    // test whether the move can hold the undefeated partner. the move takes one
    // byte, but the test reads the next opcode as its high byte. without a hold
    // it may read a previous partner or null. success saves the negated partner
    // index
    TRANSITION_COMMAND_CAN_HOLD_PARTNER = 146
};

// invert a flag test or a PART_Z_UP, PART_Y_UP or PART_X_AHEAD test by adding
// this bit to the flag or part number
#define TRANSITION_INVERT 0x80

// charge reaches full at the item_level_word of the item in slot 0
#define TRANSITION_CHARGE_NONE 1
#define TRANSITION_CHARGE_RISING 2
#define TRANSITION_CHARGE_FULL 4

// A_FROM_B means A minus B. STICK, SURFACE and TRAVEL use stick, surroundings
// and smoothed_travel headings. PUSH uses push_heading. PAD_STICK reads
// stick_angle or 0 without a pad. see character/heading.h for the others
enum TransitionHeading {
    TRANSITION_HEADING_STICK,
    TRANSITION_HEADING_SURFACE,
    TRANSITION_HEADING_STICK_FROM_SURFACE,
    TRANSITION_HEADING_STICK_FROM_TRAVEL,
    TRANSITION_HEADING_TRAVEL_FROM_SURFACE,
    TRANSITION_HEADING_PAD_STICK,
    TRANSITION_HEADING_PUSH,
    TRANSITION_HEADING_PUSH_FROM_SURFACE,
    TRANSITION_HEADING_PUSH_FROM_KOTEI,
    TRANSITION_HEADING_CARRIED, // carried_heading
    // CARRIED_STICK is carried_stick_angle
    TRANSITION_HEADING_PAD_STICK_FROM_CARRIED_STICK,
    TRANSITION_HEADING_PUSH_FROM_CARRIED_STICK,
    TRANSITION_HEADING_HOLD_WAY,
    TRANSITION_HEADING_LEDGE,
    TRANSITION_HEADING_BRINK,
    TRANSITION_HEADING_AWAY,
    TRANSITION_HEADING_STICK_FROM_AWAY,
    TRANSITION_HEADING_AIM
};

// AHEAD and BACK measure smoothed_travel along heading_space z
enum TransitionTravel {
    TRANSITION_TRAVEL_STILL,
    TRANSITION_TRAVEL_RISING,
    TRANSITION_TRAVEL_FALLING,
    TRANSITION_TRAVEL_AHEAD,
    TRANSITION_TRAVEL_BACK
};

// orientation of the snapshot's unit_matrix z axis
enum TransitionPitch {
    TRANSITION_PITCH_LEVEL,
    TRANSITION_PITCH_UP,
    TRANSITION_PITCH_DOWN
};

// components of smoothed_travel
enum TransitionSpeed {
    TRANSITION_SPEED_TRAVEL, // its length
    TRANSITION_SPEED_INTO_SURFACE, // component against the surface normal
    TRANSITION_SPEED_ALONG_SURFACE
};

#endif
