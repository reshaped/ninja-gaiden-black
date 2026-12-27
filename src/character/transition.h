// a character's transition programs test input and game state to choose the
// next move. see transition_commands.h for the bytecode
#ifndef CHARACTER_TRANSITION_H
#define CHARACTER_TRANSITION_H

// opcode slots in the length table. 1 and 147 through 151 are unused
#define TRANSITION_COMMANDS 152
extern unsigned char transition_command_lengths[TRANSITION_COMMANDS];

// program selection for transition_choose
#define TRANSITION_CHOOSE_BY_CLASS 0
#define TRANSITION_CHOOSE_COMMON 1

// current_action_step applies these requests when a class program selects a
// move

// TAKE_KEY and successful PRESSED commands consume the queue. a forward search
// consumes only the oldest press and others within one step of it
extern int transition_key_taken;
// search oldest first and blend into the selected move
extern int transition_search_forward;
// drop presses within this many steps of the oldest, including the oldest
// itself. zero disables the drop
extern int transition_drop_steps;
// clear stick history
extern int transition_history_restart;

// set before running programs if the current action and state allow the guard
// button to count as held
extern int transition_guard_held;

// clear program flags, move_items, move_event and hold_partner_index before
// each program. pending hit effects and rumble survive until the next
// transition_choose call
void transition_state_reset(void);
// set current_pad and return the first move selected, or MOVE_NONE.
// TRANSITION_CHOOSE_COMMON selects programs shared by all classes.
// TRANSITION_CHOOSE_BY_CLASS uses the current move class.
//
// ACTION_TAKE_HOLD ends the search with MOVE_NONE. if the unit has a hold,
// renew it using the selected move
unsigned short transition_choose(int common);

#endif
