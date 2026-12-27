#include <math.h>
#ifdef NGB_ARM64
#include "flash_step_hooks.h"
#include "transition_observer.h"
#endif
#include "character/actions.h"
#include "ai/aim.h"
#include "camera/rig.h"
#include "character/blow.h"
#include "character/current.h"
#include "character/decision_block.h"
#include "character/file.h"
#include "character/hand.h"
#include "character/heading.h"
#include "character/hold.h"
#include "character/info.h"
#include "character/input.h"
#include "character/links.h"
#include "character/move.h"
#include "character/query.h"
#include "character/snapshot.h"
#include "character/state.h"
#include "character/targets.h"
#include "character/touch.h"
#include "character/transition.h"
#include "character/transition_commands.h"
#include "character/transition_flags.h"
#include "character/vitals.h"
#include "collision/mesh.h"
#include "game/pad_control.h"
#include "game/pads.h"
#include "game/world.h"
#include "input/pad_queue.h"
#include "input/rumble.h"
#include "item/carried.h"
#include "item/level.h"
#include "item/table.h"
#include "item/unit.h"
#include "map/map.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/vector.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "scene/scene.h"
#include "unit/kinds.h"
#include "unit/lookup.h"
#include "unit/unit.h"

inline int group_kind(unsigned short face)
{
    return face & SURFACE_GROUP_KIND;
}

// these lists overlap. only list A is tested on all three ground probes
// @hack spelling: each comparison reads the face group again
#define FACE_IN_LIST_A(face)                                                   \
    (group_kind(face) == 0x4 || group_kind(face) == 0x8 ||                     \
     group_kind(face) == 0xc || group_kind(face) == 0x14)
#define FACE_IN_LIST_B(face)                                                   \
    (group_kind(face) == 0x7 || group_kind(face) == 0x8 ||                     \
     group_kind(face) == 0x9 || group_kind(face) == 0xa ||                     \
     group_kind(face) == 0x11 || group_kind(face) == 0x1a)
#define FACE_IN_LIST_C(face)                                                   \
    (group_kind(face) == 0xb || group_kind(face) == 0xc ||                     \
     group_kind(face) == 0xd || group_kind(face) == 0xe ||                     \
     group_kind(face) == 0x12 || group_kind(face) == 0x1b)
#define FACE_IN_LIST_D(face)                                                   \
    (group_kind(face) == 0x13 || group_kind(face) == 0x14 ||                   \
     group_kind(face) == 0x15 || group_kind(face) == 0x17 ||                   \
     group_kind(face) == 0x16 || group_kind(face) == 0x1c)
#define FACE_IN_LIST_E(face)                                                   \
    (group_kind(face) == 0x6 || group_kind(face) == 0xa ||                     \
     group_kind(face) == 0xe || group_kind(face) == 0x17)

// little-endian operand at byte offset i
inline unsigned short program_word(const unsigned char *command, int i)
{
    return command[i] | command[i + 1] << 8;
}

unsigned char transition_command_lengths[TRANSITION_COMMANDS] = {
#include "character/transition/transition_command_lengths.inc"
};

int transition_next_inverted;

short current_pad;

int transition_action_tests_previous;
int transition_action_tests_next;

int transition_guard_held;

int transition_alternatives_open;

int transition_key_taken;

// last item accepted by CAN_SPEND. never read
int transition_spendable_item;

int transition_search_forward;

MoveEvent move_event;

int move_event_rumble;

MoveItems move_items;

struct PlayPad play_pads[PAD_PORTS];

int move_event_pending;

int move_event_pending_unit;

int move_event_pending_part;

int transition_drop_steps;

int transition_history_restart;

int reaction_rumble;

int hold_partner_index;

unsigned short transition_program_run(const unsigned char *command);
int transition_command_run(unsigned short *move, const unsigned char *command);

void transition_state_reset()
{
    transition_next_inverted = 0;
    transition_alternatives_open = 0;
    transition_action_tests_next = 0;
    transition_action_tests_previous = 0;
    transition_search_forward = 0;
    transition_history_restart = 0;
    transition_key_taken = 0;
    transition_drop_steps = 0;
    move_items.count = 0;
    for (int i = 0; i < MOVE_ITEMS; i++) {
        move_items.items[i] = ITEM_NONE;
        move_items.numbers[i] = MOVE_ITEM_ANY_NUMBER;
    }
    move_event.effect = MOVE_EVENT_NONE;
    move_event.unit = UNITS;
    move_event.part = 0;
    move_event.rumble = RUMBLE_NONE;
    transition_spendable_item = ITEM_NONE;
    hold_partner_index = UNITS;
}

// UNIT_TRANSITIONS stores the common list first, then one list per class
#define TRANSITION_LIST_COMMON 0
#define TRANSITION_LIST_CLASSES 1

// guard delay in steps after a hit
#define HELD_AFTER_BLOW_STEPS 10

unsigned short transition_choose(int common)
{
    CharacterState *state = current_state;
    unsigned short move = MOVE_NONE;
    current_pad = state->pad;
    transition_state_reset();
    Unit *unit = current_unit;
    transition_guard_held = 0;
    move_event_pending = MOVE_EVENT_NONE;
    move_event_pending_unit = UNITS;
    move_event_pending_part = 0;
    reaction_rumble = RUMBLE_NONE;
    move_event_rumble = RUMBLE_NONE;
    unsigned char ***lists =
        (unsigned char ***)unit_section(unit, UNIT_TRANSITIONS);
    if (lists) {
        unsigned char **programs;
        if (common == TRANSITION_CHOOSE_COMMON) {
            programs = lists[TRANSITION_LIST_COMMON];
        } else {
            programs = lists[TRANSITION_LIST_CLASSES + unit->move_class];
        }
        if (programs) {
            // @hack spelling: keep the one-step guard check in each of five
            // branches instead of sharing it
            if ((unit_has_trait(unit, TRAIT_GUARD_HELD) &&
                 current_held(PAD_KEY_GUARD, 1)) ||
                (unit_has_trait(unit, TRAIT_GUARD_HELD_SOME) &&
                 (state->action_next == ACTION_IDLE ||
                  state->action_next == ACTION_LEAN_STEER_OPEN ||
                  state->action_next == ACTION_LEAN_STEER_CAMERA_BEHIND ||
                  state->action_next == ACTION_FACE_POINT_OPEN ||
                  state->action_next == ACTION_GROUND_OPEN ||
                  state->action_next == ACTION_PARRY ||
                  state->action_next == ACTION_TALLIED_PARRY_BY_MOVE ||
                  state->action_next == ACTION_ADVANCE_GUARD_INPUT ||
                  state->action_next == ACTION_TALLIED_PARRY_BY_COMPONENT) &&
                 current_held(PAD_KEY_GUARD, 1)) ||
                (unit_has_trait(unit, TRAIT_GUARD_HELD_MORE) &&
                 (state->action_next == ACTION_IDLE ||
                  state->action_next == ACTION_GUARD_HELD_MORE ||
                  state->action_next == ACTION_LEAN_STEER_OPEN ||
                  state->action_next == ACTION_LEAN_STEER_CAMERA_BEHIND ||
                  state->action_next == ACTION_FACE_POINT_OPEN ||
                  state->action_next == ACTION_STEER_08 ||
                  state->action_next == ACTION_STEER_09 ||
                  state->action_next == ACTION_FOLLOW_DIRECTION ||
                  state->action_next == ACTION_FACE_POINT_GUARD_HELD_MORE ||
                  state->action_next == ACTION_UPRIGHT_ADVANCE ||
                  state->action_next == ACTION_GROUND_OPEN ||
                  state->action_next == ACTION_PARRY ||
                  state->action_next == ACTION_TALLIED_PARRY_BY_MOVE ||
                  state->action_next == ACTION_HIT_67 ||
                  state->action_next == ACTION_HIT_68 ||
                  state->action_next == ACTION_HIT_6A ||
                  state->action_next == ACTION_STRAIGHT_GUARD_HELD_MORE ||
                  state->action_next == ACTION_AIM_PLAYER_GUARD_HELD_MORE ||
                  state->action_next == ACTION_AIM_MOVE ||
                  state->action_next == ACTION_ADVANCE_GUARD_INPUT ||
                  state->action_next == ACTION_TALLIED_PARRY_BY_COMPONENT) &&
                 current_held(PAD_KEY_GUARD, 1)) ||
                ((unit->kind == CHAR_RYU || unit->kind == CHAR_E_RYU) &&
                 unit->move_subclass == MOVE_SUBCLASS_STRIKE &&
                 state->chain_closed_steps >= 1 && !state->blow.pending &&
                 !state->hold.state && current_held(PAD_KEY_GUARD, 1)) ||
                ((unit->kind == CHAR_RYU || unit->kind == CHAR_E_RYU) &&
                 (unit->move_subclass == MOVE_SUBCLASS_STRUCK ||
                  state->action == ACTION_FULL_PARRY_TURN ||
                  state->action == ACTION_FULL_PARRY_NO_TURN) &&
                 state->blow_steps >= HELD_AFTER_BLOW_STEPS &&
                 !state->blow.pending && !state->hold.state &&
                 current_held(PAD_KEY_GUARD, 1) &&
                 // after a full parry, a continuous hold since the hit
                 // doesn't count for this test
                 ((state->action != ACTION_FULL_PARRY_TURN &&
                   state->action != ACTION_FULL_PARRY_NO_TURN) ||
                  !current_held(PAD_KEY_GUARD, state->blow_steps)))) {
                transition_guard_held = 1;
            }
            for (; *programs; programs++) {
                move = transition_program_run(*programs);
#ifdef NGB_ARM64
                if (ngb::observe_transition) {
                    ngb::observe_transition(common, programs, move);
                }
#endif
                if (move != MOVE_NONE) {
                    // @hack redundant: unit and state still point to the
                    // current character
                    Move *entry = unit_move(current_unit, move);
                    // handle a hold here. the caller skips move startup even
                    // if the hold has already ended
                    if (entry && entry->action == ACTION_TAKE_HOLD) {
                        if (current_state->hold.state) {
                            hold_take_in_move(move, &current_state->hold,
                                              current_state->hold.partner);
                        }
                        move = MOVE_NONE;
                    }
                    break;
                }
                transition_state_reset();
            }
        }
    }
    return move;
}

// return the last move selected, or MOVE_NONE. failed alternatives keep
// the selected move, items and input flags for the next branch
unsigned short transition_program_run(const unsigned char *command)
{
    unsigned short move = MOVE_NONE;
    while (*command) {
        if (!transition_command_run(&move, command)) {
            if (!transition_alternatives_open) {
                break;
            }
            // reaching ALTERNATIVE here means the previous branch succeeded
            if (*command == TRANSITION_COMMAND_ALTERNATIVE) {
                do {
                    command += transition_command_lengths[*command];
                } while (*command != TRANSITION_COMMAND_ALTERNATIVES_END);
                transition_alternatives_open = 0;
            } else {
                // @hack spelling: advance a copy instead of command
                const unsigned char *next = command;
                while (*next != TRANSITION_COMMAND_ALTERNATIVE &&
                       *next != TRANSITION_COMMAND_ALTERNATIVES_END) {
                    next += transition_command_lengths[*next];
                }
                command = next;
                if (*command == TRANSITION_COMMAND_ALTERNATIVES_END) {
                    break;
                }
            }
        }
        command += transition_command_lengths[*command];
    }
    return move;
}

#define TENTH 0.1F // distance and height units
#define HUNDREDTH 0.01F // speed units

// return whether the command succeeds. a move selection updates *move
int transition_command_run(unsigned short *move, const unsigned char *command)
{
    int result = 0;
    int inverts_next = 0;
    switch (command[0]) {
    case TRANSITION_COMMAND_NOT:
        transition_next_inverted = !transition_next_inverted;
        result = 1;
        inverts_next = 1;
        break;
    case TRANSITION_COMMAND_ALTERNATIVE:
        if (!transition_alternatives_open) {
            transition_alternatives_open = 1;
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_ALTERNATIVES_END:
        if (transition_alternatives_open) {
            transition_alternatives_open = 0;
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_ACTION_TESTS_NEXT:
        if (!current_state->blow.pending &&
            (!transition_guard_held ||
             ACTION_IS_TALLIED_PARRY(current_state->action))) {
            transition_action_tests_next = 1;
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_ACTION_TESTS_PREVIOUS:
        if (!current_state->blow.pending && !transition_guard_held) {
            transition_action_tests_previous = 1;
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_PASS:
        result = 1;
        break;
    case TRANSITION_COMMAND_CHOOSE:
        *move = program_word(command, 1);
        result = 1;
        break;
    case TRANSITION_COMMAND_CHOOSE_AGAIN:
        *move = current_unit->move;
        result = 1;
        break;
    case TRANSITION_COMMAND_BLOW:
        result = current_blow_resolve(move);
        break;
    case TRANSITION_COMMAND_CHOOSE_RULE_MOVE:
        *move = current_state->rule_move;
        result = 1;
        break;
    case TRANSITION_COMMAND_TAKE_ITEM_CLASS: {
        int value = program_word(command, 1);
        int item = unit_slot_item_with_class(current_unit, value);
        if (current_item_usable(item) && move_item_take(item)) {
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_TAKE_ITEM_COMPONENT: {
        int item = unit_slot_item_with_component(current_unit, command[1]);
        if (current_item_usable(item) && move_item_take(item)) {
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_TAKE_SLOT_ITEM: {
        int item = current_slot_item(command[1]);
        if (current_item_usable(item) && move_item_take(item)) {
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_EFFECT:
        move_event.effect = command[1];
        move_event.unit = current_index;
        move_event.part = 0;
        result = 1;
        break;
    case TRANSITION_COMMAND_KIND:
        if (program_word(command, 1) == current_unit->kind) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_MOVE:
        if (program_word(command, 1) == current_unit->move) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_SUBCLASS:
        if (command[1] == current_unit->move_subclass) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_ACTION: {
        unsigned char action = command[1];
        // @hack spelling: retest transition_action_tests_next for the snapshot
        // instead of grouping both reads by action
        if (transition_action_tests_next &&
            action == current_state->action_next) {
            result = 1;
            break;
        }
        if (!transition_action_tests_next && action == current_state->action) {
            result = 1;
        } else if (transition_action_tests_previous) {
            if (transition_action_tests_next) {
                if (action ==
                    current_state->decision.snapshot.previous_action_next[1]) {
                    result = 1;
                }
            } else if (action ==
                       current_state->decision.snapshot.previous_action[1]) {
                result = 1;
            }
        }
        break;
    }
    case TRANSITION_COMMAND_MOVE_LISTED:
        result = unit_move_listed(current_unit, current_unit->move, command[1]);
#ifdef NGB_ARM64
        // the port's flash step. the jump he left stands for his fall
        if (!result && ngb::flash_step) {
            result = ngb::flash_step->stands_for(command[1]);
        }
#endif
        break;
    case TRANSITION_COMMAND_ACTION_LISTED: {
        unsigned char list = command[1];
        if (transition_action_tests_next) {
            result = unit_action_listed(current_unit, list,
                                        current_state->action_next);
        } else {
            result =
                unit_action_listed(current_unit, list, current_state->action);
        }
        if (!result && transition_action_tests_previous) {
            if (transition_action_tests_next) {
                result = unit_action_listed(
                    current_unit, list,
                    current_state->decision.snapshot.previous_action_next[1]);
            } else {
                result = unit_action_listed(
                    current_unit, list,
                    current_state->decision.snapshot.previous_action[1]);
            }
        }
        break;
    }
    case TRANSITION_COMMAND_MOVE_BEFORE:
        if (program_word(command, 1) == current_unit->move_before) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_SNAPSHOT_ACTION:
        if (command[1] == current_state->decision.snapshot.action) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_MOVE_BEFORE_LISTED:
        result = unit_move_listed(current_unit, current_unit->move_before,
                                  command[1]);
        break;
    case TRANSITION_COMMAND_SNAPSHOT_ACTION_LISTED: {
        unsigned char list = command[1];
        result = unit_action_listed(current_unit, list,
                                    current_state->decision.snapshot.action);
        break;
    }
    case TRANSITION_COMMAND_PREVIOUS_MOVE:
        if (program_word(command, 1) == current_state->previous_move) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_PREVIOUS_MOVE_ACTION: {
        unsigned char action = command[1];
        if (action ==
            unit_move_action(current_unit, current_state->previous_move)) {
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_PREVIOUS_MOVE_LISTED:
        result = unit_move_listed(current_unit, current_state->previous_move,
                                  command[1]);
        break;
    case TRANSITION_COMMAND_NEXT_MOVE:
        if (program_word(command, 1) ==
            unit_move_next(current_unit, current_unit->move)) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_NEXT_MOVE_ACTION: {
        unsigned char action = command[1];
        if (action == unit_move_action(
                          current_unit,
                          unit_move_next(current_unit, current_unit->move))) {
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_HUNG_FROM_MOVE: {
        Unit *other;
        if (current_hung_from(&other, program_word(command, 1)) &&
            program_word(command, 3) == other->move) {
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_HUNG_FROM_ACTION: {
        Unit *other;
        if (current_hung_from(&other, program_word(command, 1))) {
            unsigned char action = command[3];
            if (action == unit_move_action(other, other->move)) {
                result = 1;
            }
        }
        break;
    }
    case TRANSITION_COMMAND_RELEASED_FROM_MOVE: {
        Unit *other;
        if (current_released_from(&other, program_word(command, 1)) &&
            program_word(command, 3) == other->move) {
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_RELEASED_FROM_ACTION: {
        Unit *other;
        if (current_released_from(&other, program_word(command, 1))) {
            unsigned char action = command[3];
            if (action == unit_move_action(other, other->move)) {
                result = 1;
            }
        }
        break;
    }
    case TRANSITION_COMMAND_HANGING_MOVE: {
        Unit *other;
        if (unit_hung_from_current(&other, program_word(command, 1)) &&
            program_word(command, 3) == other->move) {
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_HANGING_ACTION: {
        Unit *other;
        if (unit_hung_from_current(&other, program_word(command, 1))) {
            unsigned char action = command[3];
            if (action == unit_move_action(other, other->move)) {
                result = 1;
            }
        }
        break;
    }
    case TRANSITION_COMMAND_RELEASED_HANGING_MOVE: {
        Unit *other;
        if (unit_released_from_current(&other, program_word(command, 1)) &&
            program_word(command, 3) == other->move) {
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_RELEASED_HANGING_ACTION: {
        Unit *other;
        if (unit_released_from_current(&other, program_word(command, 1))) {
            unsigned char action = command[3];
            if (action == unit_move_action(other, other->move)) {
                result = 1;
            }
        }
        break;
    }
    case TRANSITION_COMMAND_OWNED_ITEM_MOVE: {
        Unit *other;
        int value = program_word(command, 1);
        if (item_unit_owned_by_current(
                &other, unit_slot_item_with_class(current_unit, value)) &&
            program_word(command, 3) == other->move) {
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_MOTION_HELD_FORWARD:
        if (current_unit->motion_state == UNIT_MOTION_HELD) {
            transition_search_forward = 1;
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_MOTION_HELD:
        if (current_unit->motion_state == UNIT_MOTION_HELD) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_MOTION_HELD_TURN_FORWARD:
        if (current_unit->motion_state == UNIT_MOTION_HELD &&
            command[1] == current_state->chain.turns) {
            transition_search_forward = 1;
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_MOTION_HELD_TURN:
        if (current_unit->motion_state == UNIT_MOTION_HELD &&
            command[1] == current_state->chain.turns) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_SEARCH_FORWARD:
        transition_search_forward = 1;
        result = 1;
        break;
    case TRANSITION_COMMAND_STICK_BAND:
        if (command[1] & current_state->stick.band) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_STICK_HEADING:
        result = angle_in_sectors(current_state->stick.heading,
                                  program_word(command, 1));
        break;
    case TRANSITION_COMMAND_GESTURE:
        result = current_has_gesture(command[1]);
        if (result) {
            transition_history_restart = 1;
        }
        break;
    case TRANSITION_COMMAND_GESTURE_WITHIN:
        result = current_has_gesture_within(command[1], command[2]);
        if (result) {
            transition_history_restart = 1;
        }
        break;
    case TRANSITION_COMMAND_RESTART_HISTORY:
        transition_history_restart = 1;
        result = 1;
        break;
    case TRANSITION_COMMAND_STICK_STEADY:
        if (current_pad >= 0 && current_pad < PAD_PORTS) {
            if (command[1] <= play_pads[current_pad].band_steps) {
                result = 1;
            }
        } else if (current_state->stand_in.stick_bands & STICK_OFF_REST) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_PRESSED:
        result = current_pressed(command[1]);
        if (result) {
            transition_key_taken = 1;
        }
        break;
    case TRANSITION_COMMAND_PRESSED_IN: {
        unsigned char key = command[1];
        unsigned char limit = command[2];
        result = current_pressed_in(key, limit, command[3]);
        if (result) {
            transition_key_taken = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_TAKE_KEY:
        transition_key_taken = 1;
        result = 1;
        break;
    case TRANSITION_COMMAND_PRESSED_TOWARD: {
        unsigned short sectors = program_word(command, 3);
        result = current_pressed_toward(command[1], command[2], sectors);
        if (result) {
            transition_key_taken = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_HELD:
        result = current_held(command[1], command[2]);
        break;
    case TRANSITION_COMMAND_HAS_ITEM_CLASS: {
        int value = program_word(command, 1);
        int item = unit_slot_item_with_class(current_unit, value);
        if (item >= 0 && item < ITEM_NONE) {
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_HAS_ITEM_COMPONENT: {
        int item = unit_slot_item_with_component(current_unit, command[1]);
        if (item >= 0 && item < ITEM_NONE) {
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_TAKE_ITEM_IN_HAND_CLASS: {
        int value = program_word(command, 1);
        int item = unit_slot_item_with_class(current_unit, value);
        if (item >= 0 && item < ITEM_NONE &&
            item_unit_owner_holds(current_index, item) &&
            move_item_take(item)) {
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_TAKE_ITEM_IN_HAND_COMPONENT: {
        int item = unit_slot_item_with_component(current_unit, command[1]);
        if (item >= 0 && item < ITEM_NONE &&
            item_unit_owner_holds(current_index, item) &&
            move_item_take(item)) {
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_SLOT_PRESSED_CLASS: {
        int class_id = program_word(command, 1);
        int item = current_slot_pressed(SLOT_MATCH_CLASS, class_id);
        if (current_item_usable(item) && move_item_take(item)) {
            transition_key_taken = 1;
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_SLOT_PRESSED_IN_CLASS: {
        unsigned char limit = command[3];
        unsigned char skip = command[4];
        int class_id = program_word(command, 1);
        int item =
            current_slot_pressed_in(SLOT_MATCH_CLASS, class_id, limit, skip);
        if (current_item_usable(item) && move_item_take(item)) {
            transition_key_taken = 1;
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_SLOT_PRESSED_TOWARD_CLASS: {
        int class_id = program_word(command, 1);
        unsigned short sectors = program_word(command, 4);
        int item = current_slot_pressed_toward(SLOT_MATCH_CLASS, class_id,
                                               command[3], sectors);
        if (current_item_usable(item) && move_item_take(item)) {
            transition_key_taken = 1;
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_SLOT_HELD_CLASS: {
        int item = current_slot_held(SLOT_MATCH_CLASS, command[3],
                                     program_word(command, 1));
        if (current_item_usable(item) && move_item_take(item)) {
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_SLOT_PRESSED_COMPONENT: {
        int item = current_slot_pressed(SLOT_MATCH_COMPONENT, command[1]);
        if (current_item_usable(item) && move_item_take(item)) {
            transition_key_taken = 1;
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_SLOT_PRESSED_IN_COMPONENT: {
        unsigned char limit = command[2];
        int item = current_slot_pressed_in(SLOT_MATCH_COMPONENT, command[1],
                                           limit, command[3]);
        if (current_item_usable(item) && move_item_take(item)) {
            transition_key_taken = 1;
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_SLOT_PRESSED_TOWARD_COMPONENT: {
        unsigned short sectors = program_word(command, 3);
        int item = current_slot_pressed_toward(SLOT_MATCH_COMPONENT, command[1],
                                               command[2], sectors);
        if (current_item_usable(item) && move_item_take(item)) {
            transition_key_taken = 1;
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_SLOT_HELD_COMPONENT: {
        int item =
            current_slot_held(SLOT_MATCH_COMPONENT, command[2], command[1]);
        if (current_item_usable(item) && move_item_take(item)) {
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_SLOT_PRESSED: {
        int item = current_slot_pressed(SLOT_MATCH_ITEM,
                                        current_slot_item(command[1]));
        if (current_item_usable(item) && move_item_take(item)) {
            transition_key_taken = 1;
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_SLOT_PRESSED_IN: {
        unsigned char limit = command[2];
        unsigned char skip = command[3];
        int slot_item = current_slot_item(command[1]);
        int item =
            current_slot_pressed_in(SLOT_MATCH_ITEM, slot_item, limit, skip);
        if (current_item_usable(item) && move_item_take(item)) {
            transition_key_taken = 1;
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_SLOT_PRESSED_TOWARD: {
        int slot_item = current_slot_item(command[1]);
        unsigned short sectors = program_word(command, 3);
        int item = current_slot_pressed_toward(SLOT_MATCH_ITEM, slot_item,
                                               command[2], sectors);
        if (current_item_usable(item) && move_item_take(item)) {
            transition_key_taken = 1;
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_SLOT_HELD: {
        int item = current_slot_held(SLOT_MATCH_ITEM, command[2],
                                     current_slot_item(command[1]));
        if (current_item_usable(item) && move_item_take(item)) {
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_CAN_SPEND_CLASS: {
        int value = program_word(command, 1);
        int item = unit_slot_item_with_class(current_unit, value);
        if (item >= 0 && item < ITEM_NONE &&
            unit_can_spend_item(current_unit, item)) {
            transition_spendable_item = item;
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_CAN_SPEND_COMPONENT: {
        int item = unit_slot_item_with_component(current_unit, command[1]);
        if (item >= 0 && item < ITEM_NONE &&
            unit_can_spend_item(current_unit, item)) {
            transition_spendable_item = item;
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_FLAG: {
        unsigned char flag = command[1];
        switch (flag & ~TRANSITION_INVERT) {
        case TRANSITION_FLAG_ACTION_COUNTDOWN_OVER:
            if (current_state->action_countdown_over) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_NO_HEALTH:
            if (current_info->health_total == 0) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_DEALT_TOOK:
            if (current_state->dealt & DEALT_TOOK) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_SNAPSHOT_DEALT_TOOK:
            if (current_state->decision.snapshot.dealt & DEALT_TOOK) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_CONTACT:
            if (current_state->contact.kind) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_BLOW_PENDING:
            if (current_state->blow.pending) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_BLOW_BY_ITEM:
            if (current_state->blow.attacker_family == UNIT_ITEM) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_TOUCH:
            if (current_state->touch.state) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_RESTING:
            if (current_state->surroundings.found) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_WALL_MET:
            if (current_state->wall_met) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_POLE:
            if (current_state->hold_target.found &&
                current_state->hold_target.kind == OBJECT_CLASS_POLE) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_WIRE:
            if (current_state->hold_target.found &&
                current_state->hold_target.kind == OBJECT_CLASS_WIRE) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_EDGE_ALONG_X:
            if (current_state->hold_target.found &&
                current_state->hold_target.kind == HOLD_TARGET_EDGE &&
                current_state->hold_target.mode == HOLD_EDGE_ALONG_X) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_EDGE_AGAINST_X:
            if (current_state->hold_target.found &&
                current_state->hold_target.kind == HOLD_TARGET_EDGE &&
                current_state->hold_target.mode == HOLD_EDGE_AGAINST_X) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_LEDGE_FOUND:
            if (current_state->ledges[1].found) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_BRINK_FOUND:
            if (current_state->brinks[1].found) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_BRINK_CLEAR_ABOVE:
            if (current_state->brinks[1].clear_above) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_EDGE_PUSHES_BACK:
            if (current_state->ledges[1].pushes_back ||
                current_state->brinks[1].pushes_back ||
                (current_state->contact_normals[0] & NORMAL_MINUS_Z)) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_NO_FRESH_TARGET:
            if (!current_state->hold_target.found ||
                current_state->hold_target.kept) {
                result = 1;
            }
            break;
        // @hack spelling: TARGET_FIRST breaks numeric flag order
        case TRANSITION_FLAG_TARGET_FIRST:
            if (current_state->hold_target.found &&
                current_state->hold_target.first) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_HEADING_IN_RANGE:
            if (current_state->surroundings.heading_in_range) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_GROUND_PROBED:
            if (current_state->surroundings.ground_probed) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_REST_LIST_A:
            if (FACE_IN_LIST_A(current_state->surroundings.rest_face)) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_LEVEL_GROUND_LIST_A:
            if (FACE_IN_LIST_A(current_state->surroundings.level_ground_face)) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_AHEAD_LIST_A:
            if (FACE_IN_LIST_A(current_state->surroundings.ahead_face)) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_REST_LIST_B:
            if (FACE_IN_LIST_B(current_state->surroundings.rest_face)) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_REST_LIST_C:
            if (FACE_IN_LIST_C(current_state->surroundings.rest_face)) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_REST_LIST_D:
            if (FACE_IN_LIST_D(current_state->surroundings.rest_face)) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_REST_BRINK_GROUP:
            if (group_kind(current_state->surroundings.rest_face) ==
                GROUP_BRINK_BEYOND) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_REST_LIST_E:
            if (FACE_IN_LIST_E(current_state->surroundings.rest_face)) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_ON_PASSED_OVER:
            if (current_state->surroundings.on_passed_over) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_SLOPE_OR_JUMP:
            if (current_state->slope_or_jump) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_WATER_BELOW:
            if (current_state->water_below) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_WATER_BELOW_COPY:
            if (current_state->water_below_copy) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_WATER_FAR_BELOW:
            if (current_state->water_far_below) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_TOWARD_POINT_SET:
            if (current_state->toward_point_set) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_NEVER_SET:
            if (current_state->unused_transition) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_HOLD:
            if (current_state->hold.state) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_AIM:
            if (current_state->aim.state) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_RULE_ACTION_STEPS_DONE:
            if (current_info->health_total != 0 &&
                current_state->rule_action_steps <=
                    current_state->action_steps) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_CONTROL_FROM_STICK:
            if (pad_control.from_stick) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_CONTROL_STICK: {
            int control = pad_control.action;
            if (control == PAD_CONTROL_STICK ||
                control == PAD_CONTROL_STICK_ALT ||
                control == PAD_CONTROL_KEEP_ORBIT) {
                result = 1;
            }
            break;
        }
        case TRANSITION_FLAG_KOTEI:
            if (current_state->kotei == KOTEI_PLACED) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_PARTNER_OR_STRUCK_NO_HEALTH:
            if (current_state->hold.state) {
                if (character_infos[current_state->hold.unit->record]
                        .health_total == 0) {
                    result = 1;
                }
            } else if (current_state->dealt) {
                if (character_infos[current_state->dealt_unit->record]
                        .health_total == 0) {
                    result = 1;
                }
            }
            break;
        case TRANSITION_FLAG_ALOFT_OR_PREVIOUS_OFFSET:
            if (current_unit->move_class == MOVE_CLASS_ALOFT ||
                current_state->decision.snapshot.position_mode ==
                    POSITION_APPLY_OFFSETS) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_GOAL:
            if (current_state->goal_set) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_PARTNER_OR_STRUCK_GOAL:
            if (current_state->hold.state) {
                if (character_states[current_state->hold.unit->record]
                        .goal_set) {
                    result = 1;
                }
            } else if (current_state->dealt) {
                if (character_states[current_state->dealt_unit->record]
                        .goal_set) {
                    result = 1;
                }
            }
            break;
        case TRANSITION_FLAG_NORMAL_MINUS_Z:
            if (current_state->contact_normals[0] & NORMAL_MINUS_Z) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_NORMAL_PLUS_Z:
            if (current_state->contact_normals[0] & NORMAL_PLUS_Z) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_NORMAL_MINUS_X:
            if (current_state->contact_normals[0] & NORMAL_MINUS_X) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_NORMAL_PLUS_X:
            if (current_state->contact_normals[0] & NORMAL_PLUS_X) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_NORMAL_DOWN:
            if (current_state->contact_normals[0] & NORMAL_DOWN) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_NORMAL_UP:
            if (current_state->contact_normals[0] & NORMAL_UP) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_NORMAL_LEVEL:
            if (current_state->contact_normals[0] & NORMAL_LEVEL) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_PARTNER_OR_STRUCK_NORMAL_LEVEL:
            if (current_state->hold.state) {
                if (character_states[current_state->hold.unit->record]
                        .contact_normals[0] &
                    NORMAL_LEVEL) {
                    result = 1;
                }
            } else if (current_state->dealt) {
                if (character_states[current_state->dealt_unit->record]
                        .contact_normals[0] &
                    NORMAL_LEVEL) {
                    result = 1;
                }
            }
            break;
        case TRANSITION_FLAG_CAMERA_SCRIPT:
            if (camera_rig_mode == CAMERA_MODE_SCRIPT) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_UNDERWATER_STICK_INVERTED:
            if (system_save.underwater_stick_inverted == 1) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_BRINK_GROUP_BEYOND:
            if (current_state->brinks[1].brink_group_beyond) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_DEALT_PARRIED:
            if (current_state->dealt & DEALT_PARRIED) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_SNAPSHOT_DEALT_PARRIED:
            if (current_state->decision.snapshot.dealt & DEALT_PARRIED) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_CONTROL_WAS_STICK: {
            int control = pad_control.action_before;
            if (control == PAD_CONTROL_STICK ||
                control == PAD_CONTROL_STICK_ALT ||
                control == PAD_CONTROL_KEEP_ORBIT) {
                result = 1;
            }
            break;
        }
        case TRANSITION_FLAG_LOSS_CARRIED:
            if (current_state->loss_carried > 0.0F) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_RULE_ACTION_STEPS:
            if (current_state->rule_action_steps != 0) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_RULE_MOVE:
            if (current_state->rule_move != MOVE_NONE) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_INVULNERABLE:
            if (current_info->invulnerable) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_DEALT_MOVE:
            if (current_state->dealt & DEALT_MOVE) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_NO_HOLD:
            if (!current_state->hold.state &&
                !current_state->decision.snapshot.hold_state) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_LEVEL_RUNNING:
            if (saved_game.level_state == LEVEL_STATE_RUNNING) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_SCENE_AS_IN_PLAY:
            if (scene_is_playing() && scene_as_in_play == 1) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_STRUCK_AHEAD:
            if (current_state->struck_ahead) {
                result = 1;
            }
            break;
        case TRANSITION_FLAG_MAP_OVER:
            if (map_state == MAP_STATE_OVER) {
                result = 1;
            }
            break;
        }
        if (flag & TRANSITION_INVERT) {
            result = !result;
        }
        break;
    }
    case TRANSITION_COMMAND_HEADING: {
        int heading = 0;
        unsigned short sectors = program_word(command, 2);
        switch (command[1]) {
        case TRANSITION_HEADING_STICK:
            heading = current_state->stick.heading;
            break;
        case TRANSITION_HEADING_SURFACE:
            heading = current_state->surroundings.heading;
            break;
        case TRANSITION_HEADING_STICK_FROM_SURFACE:
            heading = current_state->stick.heading -
                      current_state->surroundings.heading;
            break;
        case TRANSITION_HEADING_STICK_FROM_TRAVEL: {
            int stick = current_state->stick.heading;
            heading = stick - current_smoothed_travel_heading();
            break;
        }
        case TRANSITION_HEADING_TRAVEL_FROM_SURFACE:
            heading = current_smoothed_travel_heading() -
                      current_state->surroundings.heading;
            break;
        case TRANSITION_HEADING_PAD_STICK:
            if (current_pad >= 0 && current_pad < PAD_PORTS) {
                heading = play_pads[current_pad].stick_angle;
            }
            break;
        case TRANSITION_HEADING_PUSH:
            heading = current_state->stick.push_heading;
            break;
        case TRANSITION_HEADING_PUSH_FROM_SURFACE:
            heading = current_state->stick.push_heading -
                      current_state->surroundings.heading;
            break;
        case TRANSITION_HEADING_CARRIED:
            heading = current_state->carried_heading;
            break;
        case TRANSITION_HEADING_PAD_STICK_FROM_CARRIED_STICK:
            if (current_pad >= 0 && current_pad < PAD_PORTS) {
                heading = play_pads[current_pad].stick_angle -
                          current_state->carried_stick_angle;
            } else {
                heading = -current_state->carried_stick_angle;
            }
            break;
        case TRANSITION_HEADING_PUSH_FROM_CARRIED_STICK:
            heading = current_state->stick.push_heading -
                      current_state->carried_stick_angle;
            break;
        // @hack spelling: PUSH_FROM_KOTEI follows PUSH_FROM_CARRIED_STICK
        // instead of appearing in numeric order
        case TRANSITION_HEADING_PUSH_FROM_KOTEI: {
            int push = current_state->stick.push_heading;
            heading = push - current_kotei_heading();
            break;
        }
        case TRANSITION_HEADING_HOLD_WAY:
            heading = current_hold_way_heading();
            break;
        case TRANSITION_HEADING_LEDGE:
            heading = current_ledge_heading();
            break;
        case TRANSITION_HEADING_BRINK:
            heading = current_brink_heading();
            break;
        case TRANSITION_HEADING_AWAY:
            heading = current_away_direction_heading();
            break;
        case TRANSITION_HEADING_STICK_FROM_AWAY: {
            int stick = current_state->stick.heading;
            heading = stick - current_away_direction_heading();
            break;
        }
        case TRANSITION_HEADING_AIM:
            heading = current_aim_heading();
            break;
        default:
            // @hack spelling: goto in place of an earlier range check
            goto done;
        }
        result = angle_in_sectors(heading, sectors);
        break;
    }
    case TRANSITION_COMMAND_MOVE_STEPS:
        if (command[1] == current_state->move_steps) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_MOVE_STEPS_REACH:
        if (command[1] <= current_state->move_steps) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_MOVE_STEPS_WITHIN:
        if (command[1] >= current_state->move_steps) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_CLASS_STEPS_REACH:
        if (command[1] <= current_state->class_steps) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_ACTION_STEPS_REACH:
        if (command[1] <= current_state->action_steps) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_BLOW_STEPS_REACH:
        if (command[1] <= current_state->blow_steps) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_MOTION_HELD_STEPS_REACH_FORWARD:
        if (command[1] <= current_state->motion_held_steps) {
            transition_search_forward = 1;
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_MOTION_HELD_STEPS_REACH:
        if (command[1] <= current_state->motion_held_steps) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_SURFACE_TILT:
        result = angle_in_bands(current_state->surroundings.tilt, command[1]);
        break;
    case TRANSITION_COMMAND_SURFACE_HEADING:
        result = angle_in_sectors(current_state->surroundings.heading,
                                  program_word(command, 1));
        break;
    case TRANSITION_COMMAND_TRAVEL:
        switch (command[1]) {
        case TRANSITION_TRAVEL_STILL:
            if (0.0F == current_state->smoothed_travel.x &&
                0.0F == current_state->smoothed_travel.y &&
                0.0F == current_state->smoothed_travel.z) {
                result = 1;
            }
            break;
        case TRANSITION_TRAVEL_RISING:
            if (current_state->smoothed_travel.y > 0.0F) {
                result = 1;
            }
            break;
        case TRANSITION_TRAVEL_FALLING:
            if (current_state->smoothed_travel.y < 0.0F) {
                result = 1;
            }
            break;
        case TRANSITION_TRAVEL_AHEAD:
            if (vector_dot(&current_state->smoothed_travel,
                           (Vector *)&current_state->heading_space._31) >
                0.0F) {
                result = 1;
            }
            break;
        case TRANSITION_TRAVEL_BACK:
            if (vector_dot(&current_state->smoothed_travel,
                           (Vector *)&current_state->heading_space._31) <
                0.0F) {
                result = 1;
            }
            break;
        }
        break;
    case TRANSITION_COMMAND_SNAPSHOT_PITCH: {
        float rise = current_state->decision.snapshot.unit_matrix._32;
        switch (command[1]) {
        case TRANSITION_PITCH_LEVEL:
            if (0.0F == rise) {
                result = 1;
            }
            break;
        case TRANSITION_PITCH_UP:
            if (rise > 0.0F) {
                result = 1;
            }
            break;
        case TRANSITION_PITCH_DOWN:
            if (rise < 0.0F) {
                result = 1;
            }
            break;
        }
        break;
    }
    case TRANSITION_COMMAND_LEVEL_GROUND_HEIGHT_REACH:
        if (current_state->surroundings.level_ground_height >=
            command[1] * TENTH) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_GROUND_HEIGHT_REACH:
        if (current_state->surroundings.ground_height >= command[1] * TENTH) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_AHEAD_DISTANCE_REACH:
        // @hack type: assemble an int instead of calling program_word
        if (current_state->surroundings.ahead_distance >=
            (command[1] | command[2] << 8) * TENTH) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_AHEAD_TILT: {
        Vector *normal = &current_state->surroundings.ahead_normal;
        result = angle_in_bands(
            (int)(atan2(sqrt(normal->z * normal->z + normal->x * normal->x),
                        normal->y) *
                  RADIANS_TO_ANGLE),
            command[1]);
        break;
    }
    case TRANSITION_COMMAND_HEADROOM_REACH:
        if (current_state->surroundings.headroom >= command[1] * TENTH) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_HOLD_TARGET_ABOVE_GROUND:
        if (command[1] * TENTH <=
            current_state->hold_target.point.y - current_unit->position[1] +
                current_state->surroundings.level_ground_height) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_HOLD_TARGET_ABOVE:
        if (command[1] * TENTH <=
            current_state->hold_target.point.y - current_unit->position[1]) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_PARTNER_OR_STRUCK_ABOVE: {
        float height = (signed char)command[1] * TENTH;
        if (current_state->hold.state) {
            if (current_state->hold.unit->position[1] -
                    current_unit->position[1] >=
                height) {
                result = 1;
            }
        } else if (current_state->dealt) {
            if (current_state->dealt_unit->position[1] -
                    current_unit->position[1] >=
                height) {
                result = 1;
            }
        }
        break;
    }
    case TRANSITION_COMMAND_MARK:
        if (command[1] == current_state->program_mark) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_MARK_REACH:
        if (command[1] <= current_state->program_mark) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_PART_Z_UP: {
        unsigned char part = command[1];
        if (current_unit
                ->matrices[UNIT_OWN_MATRICES + (part & ~TRANSITION_INVERT)]
                ._32 >= 0.0F) {
            result = 1;
        }
        if (part & TRANSITION_INVERT) {
            result = !result;
        }
        break;
    }
    case TRANSITION_COMMAND_PART_Y_UP: {
        unsigned char part = command[1];
        if (current_unit
                ->matrices[UNIT_OWN_MATRICES + (part & ~TRANSITION_INVERT)]
                ._22 >= 0.0F) {
            result = 1;
        }
        if (part & TRANSITION_INVERT) {
            result = !result;
        }
        break;
    }
    case TRANSITION_COMMAND_PART_X_AHEAD: {
        unsigned char part = command[1];
        if (current_unit
                ->matrices[UNIT_OWN_MATRICES + (part & ~TRANSITION_INVERT)]
                ._13 >= 0.0F) {
            result = 1;
        }
        if (part & TRANSITION_INVERT) {
            result = !result;
        }
        break;
    }
    case TRANSITION_COMMAND_PART_AHEAD:
        if (current_unit->matrices[UNIT_OWN_MATRICES + command[1]]._43 >=
            current_unit->matrices[UNIT_OWN_MATRICES + command[2]]._43) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_SPEED: {
        float limit = command[2] * HUNDREDTH;
        switch (command[1]) {
        case TRANSITION_SPEED_TRAVEL:
            if (vector_length(&current_state->smoothed_travel) >= limit) {
                result = 1;
            }
            break;
        case TRANSITION_SPEED_INTO_SURFACE:
            if (-vector_dot(&current_state->smoothed_travel,
                            &current_state->surroundings.normal) >= limit) {
                result = 1;
            }
            break;
        case TRANSITION_SPEED_ALONG_SURFACE: {
            Vector along;
            // @hack spelling: pass a copy of smoothed_travel to
            // vector_scale_along instead of the field itself
            vector_copy3(&along, &current_state->smoothed_travel);
            vector_scale_along(&along, &along,
                               &current_state->surroundings.normal, 0.0F);
            if (vector_length(&along) >= limit) {
                result = 1;
            }
            break;
        }
        }
        break;
    }
    case TRANSITION_COMMAND_HIGHEST_POINT_ABOVE:
        if (command[1] * TENTH <= current_state->decision.highest_point.y -
                                      current_unit->position[1]) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_PREVIOUS_LEDGE_HEIGHT_REACH:
        if (current_state->ledges[1].found &&
            current_state->ledges[1].point.y >= command[1] * TENTH) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_CARRIED_MOVES_REACH:
        if (command[1] <= current_state->carried_moves) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_ANGLED_JUMPS_REACH:
        if (command[1] <= current_state->angled_jump_moves) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_WATER_DISTANCE:
        if (current_state->water_distance >= (signed char)command[1] * TENTH) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_CHAINS_STARTED_REACH:
        if (command[1] <= current_state->chain.started) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_CHAINS_ENDED_REACH:
        if (command[1] <= current_state->chain.ended) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_MOVE_REPEATS:
        if (command[1] == current_state->move_repeats) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_MOVE_REPEATS_REACH:
        if (command[1] <= current_state->move_repeats) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_SNAPSHOT_MOVE_REPEATS:
        if (command[1] == current_state->decision.snapshot.move_repeats) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_SNAPSHOT_MOVE_REPEATS_REACH:
        if (command[1] <= current_state->decision.snapshot.move_repeats) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_NUMBER_MODULO:
        if (command[1] == current_unit->number % command[2]) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_HUNG_FROM:
        if (current_hung_from(0, program_word(command, 1))) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_RELEASED_FROM:
        if (current_released_from(0, program_word(command, 1))) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_HANGING: {
        int kind = program_word(command, 1);
        if (unit_hung_from_current(0, kind)) {
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_RELEASED_HANGING: {
        int kind = program_word(command, 1);
        if (unit_released_from_current(0, kind)) {
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_RELEASED_FROM_PAIRED: {
        Unit *other;
        if (current_released_from(&other, program_word(command, 1)) &&
            current_paired_with(unit_index(other))) {
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_RELEASED_HANGING_PAIRED: {
        Unit *other;
        if (unit_released_from_current(&other, program_word(command, 1)) &&
            current_paired_with(unit_index(other))) {
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_CONTROL_STEPS_REACH:
        if (command[1] <= pad_control.action_steps) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_ENABLED_STEPS_REACH:
        if (current_state->enabled &&
            command[1] <= current_state->enabled_steps) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_MENU_DONE_STEPS_REACH:
        if (command[1] <= current_state->menu_done_steps) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_MOVE_TIMED_STEPS_REACH:
        if (current_state->move_timed &&
            command[1] <= current_state->move_timed_steps) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_CHAIN_OPEN_STEPS_PAST:
        // @hack spelling: increment before <= instead of using <
        if (command[1] + 1 <= current_state->chain_open_steps) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_CHAIN_CLOSED_STEPS_PAST:
        // @hack spelling: increment before <= instead of using <
        if (command[1] + 1 <= current_state->chain_closed_steps) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_MASH_BAND: {
        unsigned char bands = command[1];
        if (bands & unit_mash_band(current_unit)) {
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_PARTNER_MASH_BAND: {
        unsigned char bands = command[1];
        if (current_state->hold.state &&
            (bands & unit_mash_band(current_state->hold.unit))) {
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_SLOT_VALUE:
        if (command[2] == character_slot_value(current_unit, command[1])) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_SLOT_VALUE_REACH:
        if (command[2] <= character_slot_value(current_unit, command[1])) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_CHARGE_BAND: {
        unsigned char bands = command[1];
        unsigned short value = saved_game.charge;
        int band;
        if (value == 0) {
            band = TRANSITION_CHARGE_NONE;
        } else {
            band = value < item_level_word(current_info->slot_items[0])
                       ? TRANSITION_CHARGE_RISING
                       : TRANSITION_CHARGE_FULL;
        }
        if (band & bands) {
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_CLASS:
        if (command[1] == current_unit->move_class) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_NEXT_CLASS: {
        unsigned char move_class = command[1];
        if (move_class ==
            unit_move_next_class(current_unit, current_unit->move)) {
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_CAN_HOLD_STRUCK:
        if (!current_state->blow.pending &&
            (current_state->dealt & DEALT_TOOK)) {
            Unit *other = current_state->dealt_unit;
            if (other->move_class == command[3] &&
                !character_states[other->record].defeat) {
                // hold_find reads the move from the unit
                int kept = current_unit->move;
                current_unit->move = program_word(command, 1);
                // @hack redundant: other already holds dealt_unit
                if (hold_find(0, current_unit, current_state->dealt_unit)) {
                    hold_partner_index = current_state->dealt_index;
                    result = 1;
                }
                current_unit->move = kept;
            }
        }
        break;
    // @hack spelling: CAN_HOLD_PARTNER breaks numeric opcode order
    case TRANSITION_COMMAND_CAN_HOLD_PARTNER:
        // @bug memory: without a hold.state check, hold.unit may still point to
        // a previous partner or be null after hold_reset
        if (!character_states[current_state->hold.unit->record].defeat) {
            int kept = current_unit->move;
            // @bug logic: the move operand occupies one byte. reading a word
            // includes the next opcode as its high byte, zero only at the end
            // of the program
            current_unit->move = program_word(command, 1);
            if (hold_find(0, current_unit, current_state->hold.unit)) {
                // @bug logic: reversed subtraction negates the partner index.
                // hold_partner_mirror can only find unit 0
                hold_partner_index = units - current_state->hold.unit;
                result = 1;
            }
            current_unit->move = kept;
        }
        break;
    case TRANSITION_COMMAND_TAKE_KEY_THROUGH_ATTACK: {
        unsigned char key = command[1];
        int steps = 0;
        if (current_pad >= 0 && current_pad < PAD_PORTS) {
            steps = pad_queue_steps_to(0, current_pad, PAD_KEY_ATTACK, key);
        }
        if (steps > transition_drop_steps) {
            transition_drop_steps = steps;
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_KEY_QUEUED_BEYOND: {
        unsigned char key = command[1];
        int steps = 0;
        if (current_pad >= 0 && current_pad < PAD_PORTS) {
            steps = pad_queue_steps_to(0, current_pad, 0, key);
        }
        if (steps > transition_drop_steps) {
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_CHAIN_OPEN_STEPS_KEPT_PAST:
        // @hack spelling: increment before <= instead of using <
        if (command[1] + 1 <= current_state->chain_open_steps_kept) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_CHAIN_IDLE_STEPS_PAST:
        // @hack spelling: increment before <= instead of using <
        if (command[1] + 1 <= current_state->chain_idle_steps) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_RELEASED_HANGING_GOAL: {
        Unit *other;
        if (unit_released_from_current(&other, program_word(command, 1)) &&
            character_states[other->record].goal_set) {
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_KEY_ITEM:
        if (unit_key_item_allows(current_unit, command[1])) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_TURNS_REACH:
        if (command[1] <= current_state->chain.turns) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_TURN_ENDED:
        if ((command[1] == current_state->chain.turns &&
             current_unit->motion_state != UNIT_MOTION_HELD) ||
            command[1] < current_state->chain.turns) {
            result = 1;
        }
        break;
    case TRANSITION_COMMAND_BODY_PITCH_REACH: {
        Matrix *body = &current_state->body_space;
        short pitch =
            ANGLE_TURN / 4 -
            (int)(atan2(sqrt(body->_33 * body->_33 + body->_31 * body->_31),
                        body->_32) *
                  RADIANS_TO_ANGLE);
        if ((short)(command[1] << 8) <= pitch) {
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_ACTION_NEXT: {
        unsigned char action = command[1];
        if (action == current_state->action_next) {
            result = 1;
        } else if (transition_action_tests_previous &&
                   action == current_state->decision.snapshot
                                 .previous_action_next[1]) {
            result = 1;
        }
        break;
    }
    case TRANSITION_COMMAND_ACTION_NEXT_LISTED: {
        unsigned char list = command[1];
        result =
            unit_action_listed(current_unit, list, current_state->action_next);
        if (!result && transition_action_tests_previous) {
            result = unit_action_listed(
                current_unit, list,
                current_state->decision.snapshot.previous_action_next[1]);
        }
        break;
    }
    }
done:
    if (transition_next_inverted && !inverts_next) {
        transition_next_inverted = 0;
        return !result;
    }
    return result;
}
