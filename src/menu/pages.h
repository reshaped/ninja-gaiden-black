// shared by the inventory parts: the backdrop behind them, their transitions
// and state that one part's draw leaves for another. each step draws the
// backdrop, the tabs, the tab's page, the item view and the band, in that order
#ifndef MENU_PAGES_H
#define MENU_PAGES_H

#include "menu/message_bar.h"
#include "menu/tabs.h"
#include "menu/transition.h"
#include "menu/tween.h"

// stop the page of tab, and take ITEM_NAMES_KEY (ui/bank_slots.h) for any page
// but the cards'. MENU_TAB_PAGELESS has no page, and changes nothing
void menu_tab_page_reset(unsigned short tab);
// take a step of the backdrop by *command, a TRANSITION_ or MENU_TABS_ move or
// 0, and draw it. it returns 1 while a move runs, but 0 on its last step.
//
// call it before the pages draw, since it sets page_record_pending and
// item_detail_shown for them.
//
// TRANSITION_ENTER and MENU_TABS_ENTER_HIDDEN reset every page and hold play.
// they close play's texts and message windows, clear the screen's overlay and
// tints, and give the life meter the menu's layout. the last step of
// TRANSITION_LEAVE or MENU_TABS_LEAVE_HIDDEN gives the meter play's layout,
// calls screen_fill_begin (screen/screen.h) and has tint 0 skip its next start.
// play stays held
int page_backdrop_step_draw(const unsigned short *command);

// the pages of tabs 0 to 4
extern Transition equip_page_transition;
extern Transition ninpo_page_transition;
extern Transition usable_page_transition;
extern Transition cards_page_transition;
extern Transition maps_page_transition;
extern MenuTabs menu_tabs;

extern Transition item_view_transition;
extern int item_view_steps; // the steps that the glow of a count pulses by
// brings in the next item's picture once a raise spends the last of an item
extern Fade item_picture_fade;
inline void item_picture_fade_rest(void)
{
    item_picture_fade.left = 0;
    item_picture_fade.length = 0;
    item_picture_fade.level = 1.0F;
    item_picture_fade.mode = FADE_NONE;
}

extern Transition menu_band_transition;
extern MessageBar menu_band_message;

extern float menu_alpha; // the alpha of the rows and the text cards, 0 to 1
extern int menu_steps; // the steps the pages' marks pulse by
// whether the cursor is in the page rather than on the tabs. the tabs' draw
// sets it, and keeps its last value in menu_page_focused_before
extern int menu_page_focused;
extern int menu_page_focused_before;
// the draw_list_color_scale of a page that isn't focused
#define PAGE_UNFOCUSED_SCALE 0.6F
// cleared where a change of tab cuts another short. the status header then
// jumps to its place instead of sliding
extern short tabs_change_from_rest;
// cleared where a change of tab or of row cuts a move short, or a change of
// list gives the page focus. the rows then stay in place instead of sliding,
// but they still slide in from MENU_TAB_PAGELESS. a change to MENU_TAB_MAPS
// leaves it as it was
extern short page_change_from_rest;
extern short item_view_change_from_rest; // nothing reads it
// the state asked of the tabs in this step
extern short menu_tabs_request_asked;
// the state asked of them in their last step at rest. nothing reads it
extern short menu_tabs_request_settled;

// set each step. a page at rest then records its request, and clears this
extern short page_record_pending;
// set once a page has asked for its text's letters, so that it asks once
extern int text_key_taken;
extern int description_key_taken; // the same for DESCRIPTION_KEY
extern int equip_techniques_open; // tab 0 shows techniques in place of rows
// whether the list last drawn has a row to pick. MENU_TAB_PAGELESS clears it
extern int list_has_rows;
// set each step, and cleared by a page whose text covers the item's detail
extern int item_detail_shown;
// the row under the cursor is INVENTORY_MARK_NOT_USED
extern int row_marked_not_used;
// clear it to dim the sprites beside the tabs. their next draw sets it again
extern int tabs_sides_lit;

// the raise of the points gauge (menu/status.h)
extern unsigned short gauge_raise_active; // 0 or 1
extern unsigned int gauge_raise_steps;

// the level-up (menu/item_view.h)
extern int level_up_steps;
extern int level_up_lit; // the new level has lit. nothing reads it
// the item the level-up raises. nothing reads it
extern unsigned short level_up_raised_item;

#endif
