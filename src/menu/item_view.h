// the item view: the picture and the detail of the item a page or the shop
// points at. the level-up is drawn over it. it spends one item to raise the
// level of another
#ifndef MENU_ITEM_VIEW_H
#define MENU_ITEM_VIEW_H

// hide the picture and let item_detail_shown control the details. while
// changing items the view ignores both settings and draws pictures and details
// together
#define ITEM_VIEW_PICTURE_HIDDEN 0x13

// the level of an item without levels, to the view and the band
#define ITEM_LEVEL_NONE 0xff

// ItemViewRequest.mode. any but ITEM_VIEW_LIT dims the view
#define ITEM_VIEW_DIMMED 1
#define ITEM_VIEW_LIT 2

// what a page or the shop asks of the view each step
struct ItemViewRequest {
    // the move to start: a TRANSITION_ (menu/transition.h), a PAGE_
    // (menu/list_page.h) or a SHOP_TRANSITION_ (menu/shop.h). 0 and
    // ITEM_VIEW_PICTURE_HIDDEN start none
    unsigned short transition_kind;
    unsigned short mode; // an ITEM_VIEW_ mode
    // a SHOP_LIST_ (menu/shop.h) gives the view the shop's images, and it
    // doesn't slide in or out. tab 0's page sets its choice here. the other
    // pages leave it unset
    unsigned short kind;
    // the row's list, an INVENTORY_CHOICE_ (menu/inventory.h), or
    // SHOP_LIST_REWARDS on the shop's rewards. tabs 1, 2 and 4 leave it unset,
    // and their view may then not draw
    unsigned short choice;
    unsigned short item; // the item under the cursor
    // the item before that, which only TRANSITION_ENTER reads
    unsigned short item_before;
    // nothing reads these four: the two items' levels, and their counts or
    // INVENTORY_FLAG_HELD
    unsigned char level;
    unsigned char level_before;
    unsigned char held;
    unsigned char held_before;
};

extern unsigned short item_shown; // the item the view shows
extern unsigned short
    item_shown_before; // the item shown before the last change

// stop the view's move and leave the view at rest
void item_view_reset(void);
// advance and draw the item view. return 1 during entry and exit except on the
// last step.
//
// INVENTORY_CHOICE_CHAPTER and INVENTORY_CHOICE_TITLE skip the draw.
// item_detail_shown controls details except during item changes. shop lists set
// the flag. dimmed views restore draw_list_color_scale to 1
int item_view_step_draw(ItemViewRequest *request);

// the middle of the picture at rest, in pixels. the level-up starts there
#define ITEM_PICTURE_X 511
#define ITEM_PICTURE_Y 225
#define ITEM_PICTURE_WIDESCREEN_SQUEEZE 0.8F // scale_x on widescreen

// the row of an item's levels at rest, in pixels. it has a piece for each level
// from 0 to the item's item_chain_top_level. every row ends at the same place.
// a shorter one starts further right, by a spacing for each level it lacks
#define ITEM_LEVEL_FIRST_X 525 // the first piece in the longest row
#define ITEM_LEVEL_SPACING 25
#define ITEM_LEVELS_Y 323 // the pieces' middle
#define ITEM_TOP_LEVEL_MOST 5
#define ITEM_LEVEL_LIT_IMAGE 0x1dc // the piece of a level reached

// the level-up's modes
#define ITEM_LEVEL_UP_NONE 0
// the picture of the item to spend pulses over the item view
#define ITEM_LEVEL_UP_SHOWN 1
// that picture flies to the new level's place
#define ITEM_LEVEL_UP_RUNNING 2
extern unsigned short item_level_up_mode;
// show image, the picture of the item to spend
void item_level_up_prepare(unsigned short image);
// run the prepared level-up on item_shown. it changes nothing if the item has
// no level left to rise
void item_level_up_start(void);
// advance and draw the upgrade, clearing tabs_sides_lit. return 1 until the
// last step. that step calls inventory_sublist_return to upgrade the selected
// item and spend the usable item, then returns 0
int item_level_up_step_draw(void);

#endif
