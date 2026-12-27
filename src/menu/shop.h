// the shop (MENU_REQUEST_SHOP). its first level shows three tabs. its second
// shows the buy list, the upgrade list or the rewards page
#ifndef MENU_SHOP_H
#define MENU_SHOP_H

struct ItemViewRequest;
struct MenuLevel;

// the file of the shop screen's images, and their bank. stage_shop_run frees
// the menus' images (map/suspend.h) and loads these in their place
#define SHOP_SCREEN_FILE 0x64c
#define SHOP_SCREEN_BANK 8

#define SHOP_ROWS 24 // the most rows of a list

// the first level's tabs, MenuLevel.item
#define SHOP_BUY_TAB 0
#define SHOP_UPGRADE_TAB 1
#define SHOP_REWARDS_TAB 2
#define SHOP_TABS 3

// a row's flags, in the buy and upgrade lists
#define SHOP_ROW_LISTED 0x1 // set in every row
#define SHOP_ROW_SOLD_OUT 0x2
#define SHOP_ROW_TOO_DEAR 0x4 // its price is above saved_game.money
#define SHOP_ROW_BUYING 0x8 // the shop asks whether to buy it
#define SHOP_ROW_NEW 0x10 // newly on sale
#define SHOP_ROW_TOP_LEVEL 0x20 // it has no next level
#define SHOP_ROW_IN_SLOT_0 0x40 // it is in the player's slot_items[0]
#define SHOP_ROW_AMBER 0x80 // its name is amber. no list sets it

// the shop's pages, MenuLevel.page. the first level is on SHOP_PAGE_TABS, or on
// SHOP_PAGE_TABS_OPEN while the second level shows a tab's page
#define SHOP_PAGE_TABS 0
#define SHOP_PAGE_TABS_OPEN 2
#define SHOP_PAGE_REWARDS 4
#define SHOP_PAGE_BUY 5
#define SHOP_PAGE_UPGRADE 6

// a row's kind, from its entry's ShopStockState.kind
#define SHOP_KIND_SOLD_OUT 3
// both block purchases. shop_fill only restocks kind 3 for ITEM_GRW_HP_S
#define SHOP_KIND_SOLD_OUT_ALT 4
#define SHOP_KIND_UNLOCKED 0xff // put on sale by shop_entries_unlock
// on the live story maps, MAP_LIVE_STORY_00 to MAP_LIVE_STORY_03, each sale
// lowers the count of a row of the four kinds below. shop_fill counts the last
// three there, from the player's gauges and items
#define SHOP_KIND_COUNTED 0xfa
#define SHOP_KIND_LEVELS_LEFT 0xfb // levels left to three lines of items
#define SHOP_KIND_POINTS_RAISES 0xfc // raises left to points_max
#define SHOP_KIND_HEALTH_RAISES 0xfd // raises left to health_max[0]

#define SHOP_LEFT_ENDLESS 0xff // the shop_row_left of an endless row

// the buy list's rows, which shop_fill makes from the entries on sale
extern unsigned short shop_row_ids[SHOP_ROWS]; // ITEM_NONE past the last
extern unsigned int shop_row_prices[SHOP_ROWS]; // of one
extern unsigned char shop_row_left[SHOP_ROWS]; // the count left to sell
extern unsigned short shop_row_kinds[SHOP_ROWS]; // SHOP_KIND_ kinds
extern unsigned char shop_row_flags[SHOP_ROWS]; // SHOP_ROW_ flags
extern unsigned short shop_row_new_marks[SHOP_ROWS]; // the entry's new_mark
extern int shop_row_count; // the rows filled

// build the buy list from the stock selected by menu_request_value. more than
// SHOP_ROWS entries overrun the list. a computed count of zero marks both the
// row and saved stock sold out, with shop_row_left set to 1
void shop_fill(void);
// put on sale each locked entry of menu_request_value's list whose condition
// holds, and mark it new
void shop_entries_unlock(void);
// subtract level->row items from the stock at level->item. mark the row and
// saved stock SHOP_KIND_SOLD_OUT if the row held only one item or the sale
// exhausted it
void shop_stock_take(const MenuLevel *level);
// finish the shop's request: clear its entries' new marks and end the stream
// sounds
void shop_finish(void);

// return indices into saved_game.shop_stock. pass menu_request_value as the
// list number on live story maps. elsewhere zero selects the first list for the
// current difficulty and any other value selects the second
unsigned short *shop_list_entries(int which);
unsigned short shop_list_count(int which); // that list's length

// indices into saved_game.event_flags
#define EVENT_FLAG_SMOKEBOM 0x9a // an ITEM_SMOKEBOM has been given
// while set, the inventory lists ITEM_EX_SYURI even with none held
#define EVENT_FLAG_EX_SYURI 0x4b

// add amount of item, as inventory_add does. ITEM_ARW01 brings an ITEM_BOW01
// and ITEM_ARW03 an ITEM_BOW03, where none is held. ITEM_SMOKEBOM sets
// EVENT_FLAG_SMOKEBOM
void inventory_add_with_companion(unsigned short item, unsigned short amount);

#define REWARD_TOKENS_MOST 50 // of saved_game.reward_tokens

// turn each ITEM_CLLCT held into one of saved_game.reward_tokens, up to
// REWARD_TOKENS_MOST, and set shop_cllct_taken. with none held, do nothing
void shop_cllct_take(void);
// give the first reward due and return its item ID, or ITEM_KINDS if none is
// due. advance shop_tokens_rewarded to at least the reward threshold
unsigned short shop_reward_give_next(void);

// token count when the shop opened, raised to the highest threshold rewarded
// since then
extern unsigned char shop_tokens_rewarded;
// shop_tokens_rewarded as the shop opened, or as the rewards page last found no
// reward due
extern unsigned char shop_tokens_rewarded_seen;
// set by shop_cllct_take until the rewards page next looks for a reward
extern unsigned char shop_cllct_taken;

// a payment. each step takes a part of its money
extern int shop_paying; // set while it runs
extern int shop_payment_done; // the money taken so far
extern int shop_payment_total; // the price

// ShopRemark.order for the remarks on the player's tokens
#define REMARK_ORDER_TOKENS_SEEN 0
#define REMARK_ORDER_TOKENS_HELD 1

// ShopRemark.kind, when a remark applies. the rewards page itself tests
// REMARK_NONE_SEEN to REMARK_AT_MOST. shop_remark_applies tests the others
#define REMARK_ALWAYS 1
#define REMARK_NONE_SEEN 2 // shop_tokens_rewarded_seen is 0
#define REMARK_SEEN 3 // shop_tokens_rewarded_seen is above 0
#define REMARK_BELOW_MOST 4 // reward_tokens is below REWARD_TOKENS_MOST
#define REMARK_AT_MOST 5 // reward_tokens isn't below it
// REMARK_FLAGGED + k requires flags[k] in shop_remark_applies
#define REMARK_FLAGGED 7
#define REMARK_FLAGS 10

// one of the shopkeeper's remarks
struct ShopRemark {
    unsigned char kind; // a REMARK_ kind
    unsigned char text; // the text's id
    unsigned char order; // the lowest is said first
    unsigned char spoken; // set once said
};
#define SHOP_REMARKS 20
extern ShopRemark shop_remarks[SHOP_REMARKS];

// return the index of an unspoken remark that applies, the lowest order first
// and ties at random. the caller sets its spoken. once all that apply are
// spoken, they can be said again
int shop_remark_pick(void);
// return 1 if the remark at index applies, and otherwise 0. flags has
// REMARK_FLAGS bytes. with check set, a spoken remark doesn't apply
int shop_remark_applies(int index, const unsigned char *flags, int check);

// each handler advances and draws its level. while the top level is active,
// shop_tabs_handler calls the selected tab handler in draw-only mode.
//
// once level->flags clears, shop_tabs_handler and shop_upgrade_handler return
// level->next_mode. the other handlers return MENU_NEXT_MODE_NONE
int shop_tabs_handler(MenuLevel *level);
int shop_buy_handler(MenuLevel *level);
int shop_upgrade_handler(MenuLevel *level);
int shop_rewards_handler(MenuLevel *level);
int shop_prompt_handler(MenuLevel *level); // draws only the prompt

// 0 on the rewards tab, and otherwise 1. at 0 the band (menu/band.h) shows the
// prompt for SHOP_LIST_REWARDS, or while shop_remark_shown is set, the one for
// SHOP_LIST_REMARK
extern int shop_tab_not_rewards;
// set from a remark's start until the press that closes it
extern unsigned char shop_remark_shown;
extern unsigned char shop_list_page; // the page last drawn or filled

// a tab's kind, in ShopTabsRequest.kinds
#define SHOP_TAB_SHUT 2
#define SHOP_TAB_OPEN 3 // the second level shows its page

// what the shop hands shop_tabs_draw
struct ShopTabsRequest {
    unsigned char *kinds; // a SHOP_TAB_ kind for each tab
    // @hack type: pad_4, pad_1c, pad_22 and pad_24 are ints and shorts,
    // though nothing reads or writes them. char arrays are the other choice
    // for this padding
    int pad_4[5];
    unsigned short mode; // the tab under the marker
    unsigned short from; // the tab before. the draw doesn't read it
    short pad_1c;
    // a TRANSITION_ kind or SHOP_TRANSITION_TAB. the draw doesn't read it
    unsigned short transition_kind;
    unsigned short count; // the tabs
    short pad_22;
    int pad_24[2];
};

// the shop's lists, ShopListRequest.kind and PromptRequest.list
#define SHOP_LIST_BUY 0x18
#define SHOP_LIST_UPGRADE 0x19
#define SHOP_LIST_REWARDS 0x1a
#define SHOP_LIST_REMARK 0x1b // only the band's, while a remark shows
// no request selects this list. the tab prompt would hide the pick command
#define SHOP_LIST_NO_PICK 0x26

// shop lists use their own band and item art. the band stays in place
inline bool shop_list_is(unsigned short list)
{
    return list == SHOP_LIST_BUY || list == SHOP_LIST_UPGRADE ||
           list == SHOP_LIST_REWARDS || list == SHOP_LIST_REMARK ||
           list == SHOP_LIST_NO_PICK;
}

// the questions the band asks of the row under the cursor,
// PromptRequest.message. it shows each, with no prompt, until it is answered
#define SHOP_BUY_ASKING_TEXT_ID 0x13
#define SHOP_UPGRADE_ASKING_TEXT_ID 0x1a

// ShopListRequest.bits, for a change of the amount
#define SHOP_AMOUNT_FELL 0x1 // light the arrow left of the amount
#define SHOP_AMOUNT_ROSE 0x2 // light the arrow right of it

// the moves of the list and item view, beside TRANSITION_ENTER and _LEAVE
#define SHOP_TRANSITION_ROW 4 // a change of row
#define SHOP_TRANSITION_TAB 9 // a change of tab
#define SHOP_TRANSITION_REMARK 0xe // a remark starts
#define SHOP_TRANSITION_PAY 5 // a payment starts. nothing moves for it

// what the shop's pages hand shop_page_step_draw
struct ShopListRequest {
    unsigned char *flags; // each row's SHOP_ROW_ flags
    unsigned short *ids; // each row's item id
    union {
        int *values; // row prices. hide zero and negative prices
        unsigned int *prices; // the same, as the buy list has it
    };
    unsigned char *left; // each row's count left, in the buy list
    unsigned char *levels; // inventory_leveled_levels. the draw reads none
    // @hack type: pad_14 is a short rather than char pad_14[2], though nothing
    // reads or writes it
    short pad_14;
    unsigned short kind; // a SHOP_LIST_ list
    unsigned short at; // the row under the cursor
    unsigned short at_before; // the row before. the draw doesn't read it
    unsigned short count; // the rows of the list
    unsigned short transition_kind; // a TRANSITION_ or SHOP_TRANSITION_
    unsigned short rows; // the rows shown at once
    unsigned short first; // the first row shown
    unsigned short text; // the remark's text to show, or 0
    unsigned short bits; // SHOP_AMOUNT_FELL, SHOP_AMOUNT_ROSE or 0
    unsigned short amount; // the count of the row's item to buy
};

// reset the shop screen and close the text boxes and message windows from play.
// request ITEM_NAMES_KEY for Japanese text
void shop_screen_reset(void);

// the draws of the shop's screen. while item_get_state is set, each draws
// nothing and returns 1

// draw the backdrop and return 0. call it once a step: the marks pulse by it
int shop_screen_step_draw(void);
// draw the tabs and return 0. sets or clears shop_tab_not_rewards
int shop_tabs_draw(ShopTabsRequest *request);
// step and draw the list, or the rewards page for SHOP_LIST_REWARDS. return 1
// while it moves in or out or shows a remark, and otherwise 0
int shop_page_step_draw(const ShopListRequest *request);
// return 1 while a pickup is active. otherwise set the view mode and
// request the picture unless the item is level 0. rewards set the item
// to ITEM_NONE first. return the result of item_view_step_draw
int shop_item_view_draw(ItemViewRequest *request);

#endif
