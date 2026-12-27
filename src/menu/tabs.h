// the row of tabs over the inventory's pages
#ifndef MENU_TABS_H
#define MENU_TABS_H

#include "menu/transition.h"

#define MENU_TAB_EQUIP 0
#define MENU_TAB_NINPO 1
#define MENU_TAB_USABLE 2 // with the status header under the tabs
#define MENU_TAB_CARDS 3
#define MENU_TAB_MAPS 4
#define MENU_TAB_PAGELESS 5
#define MENU_TABS_MAX 6

// a PageRequest's states for the tabs and backdrop, beside TRANSITION_ moves
#define MENU_TABS_SLIDE 4 // slide the tabs across. nothing asks for it
#define MENU_TABS_PICKED 5 // no move. the tab under the cursor was picked
#define MENU_TABS_CHANGE 9 // change to the tab the cursor has gone to
#define MENU_TABS_ENTER_HIDDEN 17 // TRANSITION_ENTER, with the tabs away
// TRANSITION_LEAVE, with the tabs away. nothing asks for it
#define MENU_TABS_LEAVE_HIDDEN 18
// the steps of a move in or out. MENU_TABS_CHANGE takes TRANSITION_STEPS
#define MENU_TABS_MOVE_STEPS 15

// the tabs and the status header. transition.drop is how far down both are
// drawn, below 0 while they are out of sight
struct MenuTabs {
    Transition transition;
    unsigned int glow; // the steps drawn, which the status header pulses by
    float fade; // of MENU_TAB_NINPO, 0 to 1. nothing reads it
    float darkness; // of the status header's panel, 0 to 1
    short slide_left; // set for MENU_TABS_SLIDE to go left. always 0
    short unk_36; // always 0
    short tab_x[MENU_TABS_MAX]; // in pixels
    short offset_y; // the status header's own drop, in pixels
};

// put tabs at rest, each in its place
void menu_tabs_reset(MenuTabs *tabs);
// advance the transition and draw request->items tabs. MENU_TAB_USABLE also
// draws the status header and fades hud_level with the tab. return nonzero
// during entry and exit or while the header is busy (menu/status.h).
//
// menu_page_focused is 1 if any kind is ROW_KIND_FOCUSED, otherwise 0.
// MENU_TAB_PAGELESS sets item_shown to ITEM_NONE and clears list_has_rows
int menu_tabs_step_draw(PageRequest *request);

// the tab under the cursor, as the tabs last came in or came to rest
extern unsigned short menu_tab;
// the list page's INVENTORY_CHOICE_ (menu/inventory.h), as the page last came
// in or came to rest
extern unsigned short list_page_choice_settled;

#endif
