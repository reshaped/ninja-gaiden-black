// the first menu level selects a tab. the second selects a list on that
// tab, then a row in the list
#ifndef MENU_INVENTORY_H
#define MENU_INVENTORY_H

struct ItemUse;
struct MenuLevel;

// MenuLevel.page
#define INVENTORY_PAGE_TABS 0 // cursor on the tabs
#define INVENTORY_PAGE_TABS_OPEN 1 // cursor on the page below
#define INVENTORY_PAGE_EQUIP 2
#define INVENTORY_PAGE_NINPO 3
#define INVENTORY_PAGE_USABLE 4
#define INVENTORY_PAGE_CARDS 5
#define INVENTORY_PAGE_MAPS 6

// MenuLevel.item on the equip and cards pages. these indices select
// lists within a tab. the third equipment list maps to player slot 7
#define EQUIP_WEAPONS 0
#define EQUIP_PROJECTILES 1
#define EQUIP_SLOT_7 2
#define CARDS_ITEMS 0
#define CARDS_CHAPTER 1
#define CARDS_TITLE 2
#define INVENTORY_FIRST_LIST 0
#define INVENTORY_LAST_LIST 2

// the second MenuLevel's state, by tab. at 0 the cursor moves in the list
#define INVENTORY_LOADING 2 // tabs 0 and 1: the player's new item loads
#define INVENTORY_TECHNIQUES 0x10 // tab 0: the row's techniques are shown
#define INVENTORY_ASKING 1 // tab 2: use the row's item?
#define INVENTORY_USING 2 // tab 2: never set
#define INVENTORY_USE_GOING_ON 3 // tab 2: a level-up runs
#define INVENTORY_USE_STAGES 0xe // any of these bits: a use runs
#define INVENTORY_DESCRIBED 1 // tab 3: the row's description is shown
#define INVENTORY_MAP_SHOWN 1 // tab 4: the row's map is shown
#define INVENTORY_MAP_LEAVING 0x80 // tab 4: a shown map's request ends
// tab 2: a slot's list is open over the usable list, to pick the item that
// gains a level. while its bit stands alone the cursor moves in that list.
// INVENTORY_ASKING or INVENTORY_USE_GOING_ON can join it
#define INVENTORY_SLOT_2_OPEN 0x80
#define INVENTORY_SLOT_0_OPEN 0x40
#define INVENTORY_LIST_OPEN (INVENTORY_SLOT_2_OPEN | INVENTORY_SLOT_0_OPEN)

// prompts in the band below the tabs
#define PROMPT_NONE 0
#define PROMPT_ASKING 1 // the page asks about the row
#define PROMPT_TAKEN 3 // tabs 0 and 1: the pick changed the slot
#define PROMPT_HELD 4 // tabs 0 and 1: the slot held the item already
#define PROMPT_TECHNIQUES 5 // tab 0: no message, as the techniques show
#define PROMPT_LIST_OPEN 2 // tab 2: a slot's list is open
#define PROMPT_NOT_USED 3 // tab 2: the item isn't used from here
#define PROMPT_LIST_ASKING 4 // tab 2: raise the row's item?

// the usable items tab has its own prompt text
#define INVENTORY_ASKING_TEXT_ID 2
#define INVENTORY_TAKEN_TEXT_ID 9
#define INVENTORY_HELD_TEXT_ID 8
#define INVENTORY_NINPO_LIST_OPEN_TEXT_ID 0xc // never said
#define INVENTORY_USABLE_ASKING_TEXT_ID 4
#define INVENTORY_LIST_OPEN_TEXT_ID 0xd
#define INVENTORY_NOT_USED_TEXT_ID 5
#define INVENTORY_LIST_ASKING_TEXT_ID 0xe

// PageRequest.choice and PromptRequest.list select the layout and prompts
#define INVENTORY_CHOICE_SLOT_0 1 // weapons
#define INVENTORY_CHOICE_SLOT_1 2 // projectiles
#define INVENTORY_CHOICE_SLOT_7 3
#define INVENTORY_CHOICE_USABLE 4 // includes the overlay for upgrades
#define INVENTORY_CHOICE_SLOT_2 5 // ninpo
#define INVENTORY_CHOICE_DESCRIBED 6
#define INVENTORY_CHOICE_DESCRIPTION 7 // prompt only
#define INVENTORY_CHOICE_TECHNIQUES 8
#define INVENTORY_CHOICE_NO_PICK 9 // unused, hides the pick prompt
#define INVENTORY_CHOICE_CHAPTER 0xa
#define INVENTORY_CHOICE_TITLE 0xb
#define INVENTORY_CHOICE_MAPS 0xc
#define INVENTORY_CHOICE_MAP_ALT 0xd // unused, also calls map_page_draw
#define INVENTORY_CHOICE_MAP 0xe
#define INVENTORY_CHOICE_LEAVING_TAB 0x27 // prompt only

// return MENU_NEXT_MODE_NONE until the level's flags clear, then the mode
// that ends the request
int inventory_tabs_handler(MenuLevel *level);
// menu_run calls these for the active page. inventory_tabs_handler also
// calls them to preview a page while the cursor is on the tabs. all return
// MENU_NEXT_MODE_NONE
int inventory_equip_handler(MenuLevel *level);
int inventory_ninpo_handler(MenuLevel *level);
int inventory_usable_handler(MenuLevel *level);
int inventory_cards_handler(MenuLevel *level);
int inventory_maps_handler(MenuLevel *level);
int inventory_empty_handler(MenuLevel *level); // the last tab's: only a band

// update and draw the tab's page and the item under the cursor. set at_first
// when the tabs have focus. both menu levels hold MENU_FLAG_PAGE during page
// transitions and MENU_FLAG_ITEM_VIEW during item transitions
void inventory_equip_draw(MenuLevel *level, int at_first);
void inventory_ninpo_draw(MenuLevel *level, int at_first);
void inventory_usable_draw(MenuLevel *level, int at_first);
void inventory_cards_draw(MenuLevel *level, int at_first);
// the pad pans and zooms a shown map. it sets no MENU_FLAG_ITEM_VIEW
void inventory_maps_draw(MenuLevel *level, int at_first);
// take a step of the band and draw it, with the message for event, a PROMPT_.
// both levels hold MENU_FLAG_BAND while menu_band_step_draw returns 1
// (menu/band.h)
void inventory_prompt_draw(unsigned char event);

// item_uses_run results
#define USES_RESTORED 0x80 // it restored health or points
#define USES_RAISED 0x90 // started increasing maximum health or points
#define USES_GOING_ON 2 // it began a level-up

// apply item effects for the current state. return the last successful
// USES_ result, 0 for no effect or -1 for an unknown kind. the caller
// spends the item after USES_RESTORED. inventory_sublist_return handles
// the cost of an upgrade
int item_uses_run(ItemUse *uses, MenuLevel *level);
// finish a raise that uses began. it never runs: inventory_usable_handler calls
// it only while item_uses_unfinished is 1, which nothing sets
void item_uses_finish(ItemUse *uses, MenuLevel *level);
// return whether any of the uses has an effect now. a level-up always does. a
// health piece does while the player's maximum health is below its limit, even
// if the player holds PIECES_MOST pieces
int item_uses_any(ItemUse *uses);

// open the ninpo or weapon list if the selected item upgrades that slot.
// return true even if the list opens empty. the caller sets level->state.
// the ninpo list can open with its cursor below the visible rows
int inventory_slot_2_list_open(MenuLevel *level);
int inventory_slot_0_list_open(MenuLevel *level);
// upgrade the selected item, return to the usable list and spend the
// usable item. with no list open, only spend the usable item.
//
// if the player carries the item, its slot takes the item of the new level.
// the second level then waits while that loads
void inventory_sublist_return(void);
// spend one of the usable item on level's row, and remove the row with the
// last of it. an emptied list makes the tabs current
void inventory_row_spend(MenuLevel *level);

// save the cursor and scroll position while the upgrade list is open
extern unsigned char inventory_slot_2_open_first_row;
extern unsigned char inventory_slot_2_open_row;
extern unsigned char inventory_slot_2_open_row_before;
extern unsigned char inventory_slot_0_open_first_row;
extern unsigned char inventory_slot_0_open_row;
extern unsigned char inventory_slot_0_open_row_before;

// the rows a page shows at once
#define INVENTORY_ROWS_SHOWN 7
#define INVENTORY_USABLE_ROWS_SHOWN 6 // tab 2's

// scroll to the equipped item or fall back to row 0. return that row.
// inventory_equip_cursor_to_ready also sets MenuLevel.item and
// kept_equip_list to the selected EQUIP_ list
unsigned char inventory_equip_cursor_to_ready(unsigned char list);
unsigned char inventory_ninpo_cursor_to_ready(void); // slot 2's list
unsigned char inventory_sublist_cursor_to_ready(void); // slot 0's, on tab 2

// where the cursor was on tabs 2 and 3, for when they open again
extern unsigned short inventory_usable_kept_id;
extern unsigned char inventory_usable_kept_row;
extern unsigned short inventory_described_kept_id;
extern unsigned char inventory_described_kept_row;
extern unsigned char inventory_cards_kept_list;

extern unsigned char item_uses_unfinished; // never set

// restore the last item, then try the saved row, then row 0. scroll to the
// row and return its index. this saves an ID from inventory_described_ids
// by mistake, so the next restore falls back to the row unless
// inventory_row_spend has saved a usable item in the meantime
unsigned char inventory_usable_cursor_restore(void);
// select and remember a CARDS_ list. only CARDS_ITEMS restores a saved row.
// the other two each have a single entry and return 0
unsigned char inventory_cards_cursor_restore(unsigned char list);

// scroll a list to an item and return its row, or -1 if the list lacks it.
// the cursor stays put. if the usable list is shorter than this list,
// the selected row can fall outside the visible window
int inventory_described_scroll_to_id(unsigned short id);
// scroll to the map that holds word. ITEM_WORD_NONE stands for the word of the
// mark box the player is in, mark_box_current. outside every box it returns
// inventory_map_count, a row past the last map
int inventory_maps_scroll_to_word(unsigned short word);
// show the map on the second level's row, with the map's cursor on word, or
// on its first word if it lacks word. the row's item must have a word list.
// with ITEM_WORD_NONE it does nothing
void inventory_maps_open_at_word(unsigned short word);

#endif
