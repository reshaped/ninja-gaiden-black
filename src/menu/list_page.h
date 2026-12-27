// each inventory tab draws a sliding list and requests the images and
// glyphs for its rows from ui/bank_slots.h
#ifndef MENU_LIST_PAGE_H
#define MENU_LIST_PAGE_H

#include "menu/map_view.h"
#include "menu/transition.h"
#include "ui/bank_slots.h"

// a page's moves, PageRequest.state, besides those of menu/transition.h
#define PAGE_ROW_CHANGE 4
#define PAGE_PICK 5 // the row is picked. only the band acts on it
#define PAGE_LIST_CHANGE 7
#define PAGE_TAB_CHANGE 9
#define PAGE_LEVEL_UP_OPEN 15 // tab 2: a slot's list opens over the usable
#define PAGE_LEVEL_UP_CLOSE 16
// TRANSITION_ENTER and TRANSITION_LEAVE with tab 4's map open. nothing asks for
// PAGE_LEAVE_MAP_OPEN
#define PAGE_ENTER_MAP_OPEN 17
#define PAGE_LEAVE_MAP_OPEN 18

// a page's Transition.offset, in pixels
#define ROWS_IN_OFFSET 82 // wholly in
#define ROWS_SLIDE 100 // how far left of that it is when wholly out

// row changes and moves from MENU_TAB_PAGELESS take one half move.
// other tab changes, list changes and upgrades slide out and back in
#define PAGE_HALF_MOVE_STEPS 18
#define PAGE_PICTURE_WAIT 10 // the steps before a move takes its pictures
// input delay for row, tab and list changes and closing an upgrade
#define PAGE_BUSY_STEPS 3

// hold level, a float lvalue, from 0 to 1
#define LEVEL_CLAMP_IN_PLACE(level)                                            \
    do {                                                                       \
        level = (level) > 1.0F ? 1.0F : (level);                               \
        level = 0.0F > (level) ? 0.0F : (level);                               \
    } while (0)

// advance and draw a tab. return 1 while input is blocked. entry and
// exit block until the last step. other moves block for PAGE_BUSY_STEPS
// except PAGE_LEVEL_UP_OPEN, which accepts input immediately. tab 2
// also blocks input while collection_raise_active is set.
//
// the caller draws an open technique list on tab 0 or description on tab 3
// in place of the rows. the page clears item_detail_shown and tabs_sides_lit
int equip_page_step_draw(PageRequest *request);
int ninpo_page_step_draw(PageRequest *request);
int usable_page_step_draw(PageRequest *request);
int cards_page_step_draw(PageRequest *request);
// tab 4 accepts input during row changes and while maps open or close.
// INVENTORY_CHOICE_MAPS draws the list and item view. INVENTORY_CHOICE_MAP
// and INVENTORY_CHOICE_MAP_ALT draw the map
int maps_page_step_draw(PageRequest *request);

// only tabs 0 and 3 have smaller tabs above the list
void list_page_tabs_draw(const Transition *transition,
                         const PageRequest *request);
// start at request->first. skip rows of kind 0 or INVENTORY_MARK_EMPTY
// without leaving gaps. choices outside the lists draw nothing.
// set list_has_rows and, on a focused page, row_marked_not_used for the
// row under the cursor (menu/pages.h)
void list_rows_draw(const Transition *transition, const PageRequest *request);

// reserve one picture slot for the previous item or the item spent on an
// upgrade. the other three hold list entries starting at the cursor when
// possible. a null ids pointer skips the whole request.
//
// on lists longer than three, either of the last two rows puts ids[count]
// in the final slot. lists under three leave unused slots uninitialized
void list_pictures_take(unsigned short *ids, unsigned short count,
                        unsigned short at);

// load the selected map into the large slot (ui/bank_slots.h). an invalid
// map ID reuses the previous picture
//
// @hack link: __forceinline keeps this call inline in list_page_step and
// map_page_step
__forceinline void map_picture_take(const PageRequest *request)
{
    if (request->ids[request->index] < MAP_PICTURES) {
        large_slot_map_image = request->ids[request->index];
    }
    item_slots_take(0, CATALOG_MAP_IMAGE, 0, 1);
}

// last request recorded while the page was at rest. nothing reads it
extern PageRequest list_page_request;
// the choice of the page last drawn
extern unsigned short list_page_choice;
// upgrades consume ITEM_NIN_UP for slot 2 and ITEM_GRW_WEP for slot 0
extern unsigned short level_up_spent_item;

#endif
