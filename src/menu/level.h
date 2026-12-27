// pages and items for a menu request, and the levels the request opens them
// on, one page per level. each step, menu_run moves the cursor on every open
// level, reads the pad for the item under the cursor and calls the handler
// for that item
#ifndef MENU_LEVEL_H
#define MENU_LEVEL_H

struct MenuItem;
struct MenuLevel;

// next_mode keeps this value until a handler ends the request
#define MENU_NEXT_MODE_NONE (-1)

// an item's handler. it returns the choice that ends the request, or
// MENU_NEXT_MODE_NONE to go on
typedef int (*MenuHandler)(struct MenuLevel *level);

#define MENU_ANY_KEY 0xfe // a MenuItem.key that stands for every key
#define MENU_END_KEY 0xff // ends a list of pages or items

// how an item takes the pad. MENU_BINDING_ kinds are in menu/pad_bindings.h
struct MenuItemInput {
    unsigned char kind; // the MENU_BINDING_ of its commands
    unsigned char alternate; // set to use menu_alternate_bindings
    char unk_2[2]; // nothing reads them
    // the range of the setting the item moves. nothing reads either end
    int low;
    int high;
    int wrap; // set where the setting wraps round its range
};

struct MenuItem {
    unsigned char key;
    union {
        char action; // copied to MenuLevel.code on confirmation
        unsigned char action_unsigned;
    };
    char opens_page; // nothing reads it
    unsigned char opens; // the key of the page it opens on the second level
    struct MenuItemInput input;
    MenuHandler handler;
    char unk_18[4]; // nothing reads it
};

#define MENU_LIST_LAST 0xff // a MenuPage.last that stands for list_last
#define MENU_CODE_NONE 0xff // a MenuLevel.code that no command gave
#define MENU_BACK_NONE 0xff // the back_page of a page with no way back

struct MenuPage {
    unsigned char key;
    unsigned char first; // the lowest item the cursor moves to
    unsigned char last; // the highest, or MENU_LIST_LAST
    unsigned char wrap; // set where the cursor wraps round
    unsigned char kind; // the MENU_BINDING_ that moves the cursor
    unsigned char alternate; // set to use menu_alternate_bindings for it
    // the way back puts these two in the level's code and back_item
    unsigned char back_page;
    unsigned char back_item;
    unsigned char next_mode; // the choice that ends a request left from here
    unsigned char bindings; // the MENU_BINDING_ of the way back
    char pad_a[2];
    struct MenuItem *items;
    char unk_10[8]; // nothing reads it
};

// MenuLevel.flags. any of them stops the cursor
#define MENU_LEVEL_PAUSED 0x1 // a player's slot loads, or a game is saved
#define MENU_LEVEL_OPENING 0x2 // the level has just opened its page
// the flags that clear once MenuLevel.wait is 0
#define MENU_LEVEL_WAITING (MENU_LEVEL_PAUSED | MENU_LEVEL_OPENING)
// the flags that stop commands too, unless confirm_pending is set. the draws
// set bits 8 to 15, by menu_level_flag_bits
#define MENU_LEVEL_BUSY 0x7fffffff
#define MENU_LEVEL_CURSOR_STILL 0x80000000 // stops the cursor alone

// one level of a request: the page it shows, where its cursor stands and what
// the pad asked this step. a _before field holds the value of a step ago
struct MenuLevel {
    union {
        unsigned char page; // the page's key
        char page_signed;
    };
    unsigned char item; // the key of the item under the cursor
    unsigned char item_before;
    // row in the current list, or quantity on the shop's buy page
    unsigned char row;
    unsigned char row_before;
    char pad_5;
    // a value of the page's own:
    //
    // inventory tab 0  the techniques' scroll, in pixels
    // inventory tab 4  which of the map item's words is shown
    // shop rewards     the part of the page
    // code menu        the count of letters entered
    // choices          the item the cursor last moved from, with the row it
    //                  last moved from in page_value_before
    unsigned short page_value;
    unsigned short page_value_before;
    // 0 in the page's list, or a state of the page's own
    unsigned char state;
    unsigned char state_before;
    // the item's action once it is confirmed, the page's back_page on the way
    // back, or MENU_CODE_NONE
    union {
        unsigned char code;
        char code_signed;
    };
    unsigned char back; // set on the way back
    // the page's back_item when going back. a completed request can leave the
    // starting item for MENU_REQUEST_CHOICES here
    unsigned char back_item;
    // set by a mode to have MENU_REQUEST_CHOICES start at back_item. every
    // request clears it, and nothing runs MENU_REQUEST_CHOICES
    unsigned char restore_item;
    signed char delta; // what the setting moves by: 1, -1, 2 or -2
    // the steps until MENU_LEVEL_WAITING clears. it stays at 1 while a player's
    // slot loads
    unsigned char wait;
    // MENU_COMMAND_NEXT_CONFIRM and MENU_COMMAND_PREVIOUS_CONFIRM set this even
    // if the cursor cannot move. menu_command_take clears it and confirms the
    // item unless its binding is an _UNHELD kind
    unsigned char confirm_pending;
    // set when opening a page. only the inventory reads this flag. while set,
    // the tabs count down their wait and the new page starts a list change. the
    // page handler clears the flag
    unsigned char opened;
    unsigned char first_row; // the first row the list shows
    char pad_15[3];
    int flags; // MENU_LEVEL_ bits
    // the choice to end the request by, taken once flags is 0. an options page
    // under the top one keeps the page to go to here
    int next_mode;
    float description_scroll; // the inventory's, in pixels
    float description_scroll_before;
    struct MenuPage *page_entry; // the page shown
    struct MenuItem *item_entry; // the item under the cursor
};

// the rows a list shows, and where a moving cursor stops while the list scrolls
// under it. both places count from 0 at the window's top
struct ScrollWindow {
    unsigned char rows;
    unsigned char lower; // for a move down
    unsigned char upper; // for a move up
};

// return the top row after moving from previous to cursor. save the result in
// level->first_row for the next call. use only for lists longer than the
// window. after a list shrinks, cap first_row at count - window->rows or
// scrolling up can leave the window past the end
unsigned char list_scroll_top(struct MenuLevel *level,
                              struct ScrollWindow *window, unsigned char cursor,
                              unsigned char previous, unsigned char count);

// MenuLevels.phase. the draws move their screens in and out by it. menu_run
// goes back to MENU_PHASE_RUN after a step of either move
#define MENU_PHASE_ENTER 1
#define MENU_PHASE_RUN 2
#define MENU_PHASE_LEAVE 3

#define MENU_LEVELS 2

// the bank sounds the menus play, each with SOUND_NO_UNIT
#define MENU_MOVE_SOUND 1 // a cursor or a setting moves
#define MENU_BACK_SOUND 3
#define MENU_REFUSED_SOUND 3
#define MENU_CONFIRM_SOUND 5
#define MENU_ASK_SOUND 6 // a question opens

struct MenuLevels {
    int current; // the last open level. levels 0 to current take steps
    int stepping; // the level that menu_run is on
    int phase; // a MENU_PHASE_, or 0 since menu_levels_reset
    int list_last; // the last item of a MENU_LIST_LAST page
    struct MenuLevel levels[MENU_LEVELS];
};

#ifdef __cplusplus
extern "C" {
#endif
extern struct MenuLevels menu_levels;
#ifdef __cplusplus
}
#endif

// draw routines set bits 8 through 15 to block commands during transitions.
// mask 7 clears flag 4 instead of flag 7, but no caller uses index 7
extern unsigned int menu_level_flag_bits[8];
extern unsigned int menu_level_flag_masks[8];
// the index of each draw's flag
#define MENU_FLAG_TABS 0 // the tabs', or a whole screen's
#define MENU_FLAG_SHOP_TABS 1
#define MENU_FLAG_PAGE 2
#define MENU_FLAG_ITEM_VIEW 3
#define MENU_FLAG_BAND 4

// set flag index of level if on, else clear it. clearing a set flag also clears
// bits 24 to 31, MENU_LEVEL_CURSOR_STILL among them
void menu_level_set_flag(struct MenuLevel *level, int index, int on);

#ifdef __cplusplus
// count level's wait down, and clear MENU_LEVEL_WAITING at 0
inline void menu_level_wait_step(struct MenuLevel *level)
{
    if (level->wait) {
        level->wait--;
    }
    if (!level->wait) {
        level->flags &= ~MENU_LEVEL_WAITING;
    }
}

// set the flag in both levels if on is 1, otherwise clear it in both
// @hack link: __forceinline keeps the flag change inline when drawing the
// inventory, shop, save list, movie viewer and code menu
__forceinline void menu_levels_set_flag(int on, int index)
{
    if (on == 1) {
        // @hack redundant: copies menu_levels.levels[1].flags into second
        // before testing either level. both tests can read the flags in place
        unsigned int second = menu_levels.levels[1].flags;
        if (!(menu_levels.levels[0].flags & menu_level_flag_bits[index]) ||
            !(second & menu_level_flag_bits[index])) {
            menu_levels.levels[0].flags |= menu_level_flag_bits[index];
            menu_levels.levels[1].flags |= menu_level_flag_bits[index];
        }
    } else {
        if (menu_level_flag_bits[index] & menu_levels.levels[0].flags) {
            menu_levels.levels[0].flags &= menu_level_flag_masks[index];
        }
        if (menu_level_flag_bits[index] & menu_levels.levels[1].flags) {
            menu_levels.levels[1].flags &= menu_level_flag_masks[index];
        }
    }
}
#endif

// keep level's item in item_before, on every call. then move the cursor by its
// page's commands, unless a flag is set
void menu_cursor_step(struct MenuLevel *level);

// return the page keyed key, or null
struct MenuPage *menu_page_find(unsigned char key, struct MenuPage *pages);

// return the first item keyed key or MENU_ANY_KEY, or null
struct MenuItem *menu_item_find(unsigned char key, struct MenuItem *items);

// add delta to value. wrap at either end if wrap is set, otherwise clamp to the
// nearest end. the parameters take high before low
int value_move_in_range(int value, int delta, int wrap, int high, int low);

// check the page's back command before reading input for the selected item. a
// busy level skips input unless confirmation is pending. skipping resets code
// to MENU_CODE_NONE and delta to 0 but leaves back unchanged
void menu_command_take(struct MenuLevel *level);

#endif
