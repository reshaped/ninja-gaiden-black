// the lists of bindings that turn the player's pad into the menus' commands. a
// menu page or item takes its list by a binding kind
#ifndef MENU_PAD_BINDINGS_H
#define MENU_PAD_BINDINGS_H

// the commands a binding gives
#define MENU_COMMAND_AND 0 // extra button required by the previous binding
#define MENU_COMMAND_NEXT 1
#define MENU_COMMAND_PREVIOUS 2
#define MENU_COMMAND_NEXT_FAR 3
#define MENU_COMMAND_PREVIOUS_FAR 4
// move the cursor if it can move, and confirm the item it is then on, unless
// the item's binding kind is an _UNHELD one
#define MENU_COMMAND_NEXT_CONFIRM 5
#define MENU_COMMAND_PREVIOUS_CONFIRM 6
#define MENU_COMMAND_CONFIRM 7
// the page's way back, while its MenuLevel's row and state are 0
#define MENU_COMMAND_BACK_FROM_ROW 8
// a page's way back, while its MenuLevel's item, item_before and state are 0
#define MENU_COMMAND_BACK_FROM_TOP 9
#define MENU_COMMAND_NONE 14 // also ends a list of bindings

// the ways to test a button
#define MENU_BUTTON_HELD 0
#define MENU_BUTTON_PRESSED 1
#define MENU_BUTTON_REPEATED 2 // any other mode tests as this one

// a binding gives its command when its button passes its test, and the button
// of every MENU_COMMAND_AND binding right after it passes too
struct PadBinding {
    unsigned short command; // a MENU_COMMAND_
    unsigned short mode; // a MENU_BUTTON_ way
    int button; // one PAD_ bit
};

// the kinds that code names. a direction is the pad's or the left stick's
#define MENU_BINDING_LEFT_RIGHT 0 // right for next, left for previous
#define MENU_BINDING_UP_DOWN 1 // down for next, up for previous
#define MENU_BINDING_START 13 // MENU_COMMAND_BACK_FROM_ROW for PAD_START
// these give MENU_COMMAND_CONFIRM, for any one of their buttons
#define MENU_BINDING_CONFIRM 2 // PAD_A, PAD_START or PAD_X
#define MENU_BINDING_CONFIRM_UNHELD 15 // PAD_A, PAD_START or PAD_X
#define MENU_BINDING_CONFIRM_OR_DOWN 14 // PAD_A, PAD_START, PAD_X or down
#define MENU_BINDING_A_X 5
#define MENU_BINDING_A_X_UNHELD 11
#define MENU_BINDING_DOWN_CONFIRM 18 // down, and no button
#define MENU_BINDING_BACK 3 // PAD_B or PAD_BACK, to go back

#define MENU_BINDING_KINDS 19
#define MENU_BINDING_NONE MENU_BINDING_KINDS // no list
// the lists by kind, each ended by MENU_COMMAND_NONE. menu_alternate_bindings
// tests for MENU_BUTTON_REPEATED in place of MENU_BUTTON_PRESSED. only
// MENU_BINDING_CONFIRM_OR_DOWN and MENU_BINDING_CONFIRM_UNHELD have the same
// list in both
extern struct PadBinding *menu_bindings[MENU_BINDING_KINDS];
extern struct PadBinding *menu_alternate_bindings[MENU_BINDING_KINDS];

// return the command of the first binding in the list that passes, or
// MENU_COMMAND_NONE. it tests by menu_button_test_and_hold_back, and so holds
// directions back too
int pad_bindings_command(struct PadBinding *binding);

// test one PAD_ bit on the player's port using a MENU_BUTTON_ mode. return the
// bit or 0. thumb clicks never pass.
//
// the D-pad and two sticks give six inputs per axis. a MENU_BUTTON_REPEATED
// match resets the repeat delay of the other five on that axis. the reset
// always targets pads[0], regardless of the player's port
int menu_button_test_and_hold_back(int button, int mode);

#endif
