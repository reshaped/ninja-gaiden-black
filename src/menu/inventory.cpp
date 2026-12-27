#include "character/info.h"
#include "character/player.h"
#include "game/pads.h"
#include "input/pad.h"
#include "item/inventory.h"
#include "item/level.h"
#include "item/table.h"
#include "item/use.h"
#include "menu/inventory.h"
#include "menu/inventory_lists.h"
#include "menu/level.h"
#include "menu/map_view.h"
#include "menu/pad_bindings.h"
#include "menu/pages.h"
#include "menu/request.h"
#include "menu/stage_voice.h"
#include "menu/tabs.h"
#include "menu/text_cards.h"
#include "menu/transition.h"
#include "sound/play.h"
#include "sound/stream.h"
#include "ui/bank_slots.h"
#include "ui/technique_list.h"
#include "unit/unit.h"

// MenuItem.action codes in inventory pages
#define CODE_OPEN 1 // a tab's: open its page
#define CODE_LEAVE 7 // the last tab's: leave the request
#define CODE_PICK 0xfc // select the current row

// result of selecting equipment or ninpo
#define PICK_NONE 0
#define PICK_TAKEN 1 // the row's item went to or left the player's slot
#define PICK_HELD 2 // the slot held the item already
// missing the selected item or one of its required items
#define PICK_REFUSED 3

// page_backdrop_step_draw reads only state
struct PageBackdropRequest {
    unsigned short state;
    unsigned short mode;
    unsigned short pad_4;
    unsigned short pad_6;
};

void inventory_tabs_draw(MenuLevel *level, int current);

unsigned char inventory_slot_2_open_row_before;

unsigned char inventory_slot_0_open_row;

unsigned char inventory_slot_2_open_row;

unsigned char inventory_slot_2_open_first_row;

unsigned char inventory_slot_0_open_first_row;

unsigned char inventory_slot_0_open_row_before;

// every analog button, PAD_A to PAD_RIGHT_TRIGGER
#define ANALOG_BUTTONS 0xff00
// bits 8 to 31 of a level's flags. they hold the menu_level_flag_bits that
// the draws set, and MENU_LEVEL_CURSOR_STILL
#define DRAWS_AND_HOLD 0xffffff00
// the bank sound as a page, its techniques, a description or a map opens
#define OPEN_SOUND 6
// the bank sound of a yes to the use of an ITEM_CATEGORY_NOT_USED item
#define NOT_USED_SOUND 6

// @hack link: use static __forceinline instead of static inline for the seven
// helpers from second_level_clear through slots_wait_step. each keeps the code
// of the calling handlers in place
static __forceinline void second_level_clear(void)
{
    menu_levels.levels[1].item = 0;
    menu_levels.levels[1].item_before = 0;
    menu_levels.levels[1].row = 0;
    menu_levels.levels[1].row_before = 0;
    menu_levels.levels[1].page_value = 0;
    menu_levels.levels[1].page_value_before = 0;
    menu_levels.levels[1].state = 0;
    menu_levels.levels[1].state_before = 0;
    menu_levels.levels[1].first_row = 0;
    menu_levels.levels[1].description_scroll = 0.0F;
    menu_levels.levels[1].description_scroll_before = 0.0F;
}

// clear the second level and have it wait one step as its page opens
//
// @hack spelling: interleave the stores to wait, flags, opened and back with
// the body of second_level_clear instead of calling it before those four stores
static __forceinline void second_level_open(void)
{
    menu_levels.levels[1].item = 0;
    menu_levels.levels[1].item_before = 0;
    menu_levels.levels[1].row = 0;
    menu_levels.levels[1].row_before = 0;
    menu_levels.levels[1].page_value = 0;
    menu_levels.levels[1].page_value_before = 0;
    menu_levels.levels[1].first_row = 0;
    menu_levels.levels[1].wait = 1;
    menu_levels.levels[1].flags = MENU_LEVEL_OPENING;
    menu_levels.levels[1].opened = 1;
    menu_levels.levels[1].back = 0;
    menu_levels.levels[1].state = 0;
    menu_levels.levels[1].state_before = 0;
    menu_levels.levels[1].description_scroll = 0.0F;
    menu_levels.levels[1].description_scroll_before = 0.0F;
}

static __forceinline void tabs_make_current(MenuLevel *level)
{
    menu_levels.current--;
    level->page = INVENTORY_PAGE_TABS;
    level->row = 0;
    level->row_before = 0;
    level->page_value = 0;
    level->page_value_before = 0;
    level->first_row = 0;
    level->wait = 0;
    level->flags = 0;
}

// go back to the tabs. they take the page's back_page and back_item, which
// menu_command_take left in level's code and back_item
static __forceinline void back_to_tabs(MenuLevel *level)
{
    menu_levels.current--;
    menu_levels.levels[menu_levels.current].page = level->code;
    menu_levels.levels[menu_levels.current].item = level->back_item;
    menu_levels.levels[menu_levels.current].row = 0;
    menu_levels.levels[menu_levels.current].page_value = 0;
    menu_levels.levels[menu_levels.current].wait = 0;
    menu_levels.levels[menu_levels.current].flags = 0;
    level->item_before = level->item;
}

static __forceinline void row_step(MenuLevel *level, int count)
{
    int command =
        pad_bindings_command(menu_alternate_bindings[MENU_BINDING_UP_DOWN]);
    if (command == MENU_COMMAND_NEXT) {
        // @bug memory: with count 0 the last row is -1. the next row,
        // clamped to it, is stored as row 255. tab 2 opens its slot 2 and
        // slot 0 lists without testing their counts. a pick on row 255 of
        // either reads the list's ids and levels past INVENTORY_LIST_SIZE
#ifdef NGB_ARM64
        // an empty list keeps the cursor on its first row
        int last = count > 0 ? count - 1 : 0;
#else
        int last = count - 1;
#endif
        int row = level->row + 1;
        row = row > last ? last : row;
        if (level->row_before != (level->row = row)) {
            bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
        }
    } else if (command == MENU_COMMAND_PREVIOUS) {
        int row = level->row - 1;
        row = row < 0 ? 0 : row;
        if (level->row_before != (level->row = row)) {
            bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
        }
    }
}

// pause level and the tabs, with their cursors free, until the player's slot
// that a pick changed has loaded
static __forceinline void slots_wait_start(MenuLevel *level)
{
    menu_levels.levels[0].flags =
        (menu_levels.levels[0].flags & ~MENU_LEVEL_CURSOR_STILL) |
        MENU_LEVEL_PAUSED;
    level->flags =
        (level->flags & ~MENU_LEVEL_CURSOR_STILL) | MENU_LEVEL_PAUSED;
    level->wait = 1;
}

// a pause ends once player_slots_check finds the player's slots loaded
static __forceinline void slots_wait_step(MenuLevel *level)
{
    if (level->flags & MENU_LEVEL_PAUSED) {
        if (!player_slots_check()) {
            level->wait = 0;
            menu_levels.levels[0].flags &= ~MENU_LEVEL_PAUSED;
            level->flags &= ~MENU_LEVEL_PAUSED;
        }
    } else if (level->wait) {
        level->wait--;
    }
    if (!level->wait) {
        level->flags &= ~MENU_LEVEL_WAITING;
        if (level->state == INVENTORY_LOADING) {
            level->state = 0;
        }
    }
}

static inline void befores_keep(MenuLevel *level)
{
    level->row_before = level->row;
    level->page_value_before = level->page_value;
    level->state_before = level->state;
}

static inline void rows_clear(MenuLevel *level)
{
    level->row = 0;
    level->row_before = 0;
    level->page_value = 0;
    level->page_value_before = 0;
    level->first_row = 0;
}

static inline void cursor_hold(MenuLevel *level)
{
    menu_levels.levels[0].flags |= MENU_LEVEL_CURSOR_STILL;
    level->flags |= MENU_LEVEL_CURSOR_STILL;
}

static inline void cursor_release(MenuLevel *level)
{
    menu_levels.levels[0].flags &= ~MENU_LEVEL_CURSOR_STILL;
    level->flags &= ~MENU_LEVEL_CURSOR_STILL;
}

static inline void unpaused_wait_step(MenuLevel *level)
{
    // @hack spelling: write 0 == flag in place of !flag
    if (0 == (level->flags & MENU_LEVEL_PAUSED) && level->wait) {
        level->wait--;
    }
    if (!level->wait) {
        level->flags &= ~MENU_LEVEL_WAITING;
    }
}

int inventory_tabs_handler(MenuLevel *level)
{
    int tab_moved = 0;
    if (level->opened) {
        if (level->wait) {
            level->wait--;
        }
        if (level->wait == 0) {
            level->opened = 0;
            level->flags &= ~MENU_LEVEL_WAITING;
        }
    }
    // while the tabs are busy, accept only PAD_START or a press that closes a
    // stage map. the equip, cards or maps page must have finished drawing its
    // transition. the cursor must also be free except on cards and techniques.
    // equip additionally waits for player slot loads
    if (level->flags) {
        int second_flags = menu_levels.levels[1].flags;
        if ((second_flags & DRAWS_AND_HOLD) &&
            (second_flags != MENU_LEVEL_CURSOR_STILL ||
             (level->item != MENU_TAB_CARDS &&
              (level->item != MENU_TAB_EQUIP ||
               menu_levels.levels[1].state != INVENTORY_TECHNIQUES)))) {
            goto draw;
        }
        int stage_close_pressed = 0;
        if (menu_task_request == MENU_REQUEST_MAP_ITEM && menu_from_stage) {
            if (pads[player_pads[0]].pressed &
                (action_buttons(PAD_ACTION_MAP) | PAD_B | PAD_BACK)) {
                stage_close_pressed = 1;
            }
        }
        int command =
            pad_bindings_command(menu_alternate_bindings[MENU_BINDING_START]);
        // @hack redundant: test (second_flags & MENU_LEVEL_BUSY) && 0
        // != (second_flags & MENU_LEVEL_PAUSED). MENU_LEVEL_BUSY
        // includes MENU_LEVEL_PAUSED, so second_flags &
        // MENU_LEVEL_PAUSED alone is enough
        if (menu_levels.current != 1 ||
            (level->item != MENU_TAB_CARDS && level->item != MENU_TAB_MAPS &&
             level->item != MENU_TAB_EQUIP) ||
            (level->item == MENU_TAB_EQUIP &&
             (second_flags & MENU_LEVEL_BUSY) &&
             0 != (second_flags & MENU_LEVEL_PAUSED)) ||
            (command != MENU_COMMAND_BACK_FROM_ROW && !stage_close_pressed)) {
            goto draw;
        }
        level->back = 1;
        menu_levels.levels[1].next_mode = MENU_NEXT_MODE_NONE;
        if (level->item == MENU_TAB_MAPS && menu_levels.levels[1].state) {
            menu_levels.levels[1].state = INVENTORY_MAP_LEAVING;
        }
    }
    if (menu_levels.current == 0) {
        // moving to a tab starts its page over
        if (level->item_before != level->item) {
            second_level_clear();
            menu_levels_not_kept = 0;
            if (level->item == MENU_TAB_EQUIP) {
                inventory_equip_cursor_to_ready(kept_equip_list);
            } else if (level->item == MENU_TAB_NINPO) {
                inventory_ninpo_cursor_to_ready();
            } else if (level->item == MENU_TAB_USABLE) {
                inventory_usable_cursor_restore();
            } else if (level->item == MENU_TAB_CARDS) {
                inventory_cards_cursor_restore(inventory_cards_kept_list);
            }
        }
        MenuPage *page = level->page_entry;
        if (level->back) {
            level->back = 0;
            level->next_mode = page->next_mode;
            menu_levels.phase = MENU_PHASE_LEAVE;
            cursor_release(&menu_levels.levels[1]);
            goto draw;
        }
        // a press of down on any tab but the last gives the level the tab's
        // code, as a confirm does. a page opened that way starts at its first
        // row
        int by_down = 0;
        if (level->code == MENU_CODE_NONE && level->item != MENU_TAB_PAGELESS &&
            pad_bindings_command(menu_bindings[MENU_BINDING_DOWN_CONFIRM]) ==
                MENU_COMMAND_CONFIRM) {
            level->code_signed = level->item_entry->action;
            second_level_clear();
            by_down = 1;
        }
        if (level->code == MENU_CODE_NONE) {
            goto draw;
        }
        if (level->code == CODE_OPEN) {
            MenuItem *entry = level->item_entry;
            if ((entry->opens == INVENTORY_PAGE_NINPO &&
                 !inventory_slot_2_count) ||
                (entry->opens == INVENTORY_PAGE_USABLE &&
                 !inventory_usable_count) ||
                (entry->opens == INVENTORY_PAGE_MAPS && !inventory_map_count)) {
                // @hack redundant: current set to the 0 it holds
                menu_levels.current = 0;
                goto draw;
            }
            if (level->item_before == level->item) {
                bank_sound_start(OPEN_SOUND, SOUND_NO_UNIT);
            }
            // @hack redundant: the tab's entry read again
            entry = level->item_entry;
            // CODE_OPEN equals INVENTORY_PAGE_TABS_OPEN, the tabs' page while
            // a tab's page is open
            level->page = level->code;
            menu_levels.current++;
            // @hack spelling: repeat the stores from second_level_open in a
            // different order instead of calling it
            menu_levels.levels[1].page = entry->opens;
            menu_levels.levels[1].item = 0;
            menu_levels.levels[1].item_before = 0;
            menu_levels.levels[1].row = 0;
            menu_levels.levels[1].row_before = 0;
            menu_levels.levels[1].page_value = 0;
            menu_levels.levels[1].page_value_before = 0;
            menu_levels.levels[1].state = 0;
            menu_levels.levels[1].state_before = 0;
            menu_levels.levels[1].first_row = 0;
            menu_levels.levels[1].wait = 1;
            menu_levels.levels[1].flags = MENU_LEVEL_OPENING;
            menu_levels.levels[1].opened = 1;
            menu_levels.levels[1].back = 0;
            menu_levels.levels[1].description_scroll = 0.0F;
            menu_levels.levels[1].description_scroll_before = 0.0F;
            if (!by_down) {
                if (level->item == MENU_TAB_EQUIP) {
                    inventory_equip_cursor_to_ready(kept_equip_list);
                } else if (level->item == MENU_TAB_NINPO) {
                    inventory_ninpo_cursor_to_ready();
                } else if (level->item == MENU_TAB_USABLE) {
                    inventory_usable_cursor_restore();
                } else if (level->item == MENU_TAB_CARDS) {
                    inventory_cards_cursor_restore(inventory_cards_kept_list);
                    // @hack redundant: control reaches draw without this
                    goto draw;
                }
            }
        } else if (level->code == CODE_LEAVE) {
            level->next_mode = page->next_mode;
            menu_levels.phase = MENU_PHASE_LEAVE;
            cursor_release(&menu_levels.levels[1]);
        }
    } else {
        int cards_close_pressed = 0;
        // next_mode is an int. the inventory leaves the second level at
        // MENU_NEXT_MODE_NONE (-1), so the comparison with 255 fails
        if (menu_levels.levels[1].next_mode == 0xff) {
            level->back = 1;
            menu_levels.levels[1].next_mode = MENU_NEXT_MODE_NONE;
        } else if ((menu_task_request == MENU_REQUEST_INVENTORY_CARDS ||
                    menu_task_request == MENU_REQUEST_DESCRIBED_ITEM) &&
                   (pads[player_pads[0]].pressed &
                    (ANALOG_BUTTONS | PAD_START | PAD_BACK))) {
            cards_close_pressed = 1;
            level->back = 1;
            menu_levels.levels[1].next_mode = MENU_NEXT_MODE_NONE;
        }
        if (level->back) {
            int stage_close_pressed = 0;
            if (menu_task_request == MENU_REQUEST_MAP_ITEM) {
                if (menu_from_stage &&
                    (pads[player_pads[0]].pressed &
                     (action_buttons(PAD_ACTION_MAP) | PAD_B | PAD_BACK))) {
                    stage_close_pressed = 1;
                }
            } else if (menu_task_request == MENU_REQUEST_DESCRIBED_ITEM) {
                if (menu_from_stage &&
                    (pads[player_pads[0]].pressed &
                     (PAD_A | PAD_B | PAD_X | PAD_Y | PAD_BACK))) {
                    stage_close_pressed = 1;
                }
            }
            int command = pad_bindings_command(
                menu_alternate_bindings[MENU_BINDING_START]);
            if (!menu_levels.levels[1].state ||
                command == MENU_COMMAND_BACK_FROM_ROW || cards_close_pressed ||
                stage_close_pressed) {
                level->back = 0;
                level->next_mode = level->page_entry->next_mode;
                menu_levels.phase = MENU_PHASE_LEAVE;
                cursor_release(&menu_levels.levels[1]);
                menu_levels.current = 0;
            }
            goto draw;
        }
        // move between lists before changing tabs. on the equip and cards
        // pages only the outer lists let the cursor cross to the next tab
        if (level->item_before == level->item && !menu_levels.levels[1].state) {
            int ways = 0;
            if (level->item != MENU_TAB_EQUIP &&
                level->item != MENU_TAB_CARDS) {
                ways = MENU_COMMAND_NEXT | MENU_COMMAND_PREVIOUS;
            } else if (level->item == MENU_TAB_EQUIP ||
                       (level->item == MENU_TAB_CARDS &&
                        menu_task_request != MENU_REQUEST_INVENTORY_CARDS)) {
                if (menu_levels.levels[1].item == INVENTORY_LAST_LIST) {
                    ways = MENU_COMMAND_NEXT;
                } else if (menu_levels.levels[1].item == INVENTORY_FIRST_LIST) {
                    ways = MENU_COMMAND_PREVIOUS;
                }
            }
            if (ways) {
                MenuPage *page = level->page_entry;
                int command = pad_bindings_command(
                    menu_alternate_bindings[MENU_BINDING_LEFT_RIGHT]);
                MenuItem *entry = level->item_entry;
                int next;
                // @hack spelling: test 0 != (command & ways) in both branches
                // instead of command & ways. use goto moved to skip level->item
                // = next instead of storing next in each branch
                if (command == MENU_COMMAND_NEXT && 0 != (command & ways)) {
                    next = value_move_in_range(level->item, 1, 1, page->last,
                                               page->first);
                } else if (command == MENU_COMMAND_PREVIOUS &&
                           0 != (command & ways)) {
                    next = value_move_in_range(level->item, -1, 1, page->last,
                                               page->first);
                } else {
                    goto moved;
                }
                level->item = next;
                if (level->item_before != level->item) {
                    bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
                    tab_moved = 1;
                    MenuPage *tabs = menu_page_find(
                        level->page, menu_request_pages[menu_task_request]);
                    level->item_entry =
                        menu_item_find(level->item, tabs->items);
                    // the old tab's code makes the moved block reopen the
                    // second level at the new tab's cursor
                    if (level->item != MENU_TAB_PAGELESS) {
                        level->code_signed = entry->action;
                    }
                }
            }
        }
    moved:
        // the tab changed while a page was current
        if (level->item_before != level->item) {
            menu_levels_not_kept = 0;
            // @hack type: test level->code_signed != -1 instead of level->code
            // != MENU_CODE_NONE
            if (level->code_signed != -1) {
                MenuItem *entry = level->item_entry;
                if ((entry->opens == INVENTORY_PAGE_NINPO &&
                     !inventory_slot_2_count) ||
                    (entry->opens == INVENTORY_PAGE_USABLE &&
                     !inventory_usable_count) ||
                    (entry->opens == INVENTORY_PAGE_MAPS &&
                     !inventory_map_count) ||
                    tab_moved) {
                    tabs_make_current(level);
                    second_level_open();
                } else if (menu_levels.levels[1].page != entry->opens) {
                    menu_levels.levels[1].page = entry->opens;
                    second_level_open();
                }
                // @hack redundant: goto draw at the end of three arms, where
                // control reaches it anyway
                if (level->item == MENU_TAB_EQUIP) {
                    inventory_equip_cursor_to_ready(kept_equip_list);
                    goto draw;
                } else if (level->item == MENU_TAB_NINPO) {
                    inventory_ninpo_cursor_to_ready();
                    goto draw;
                } else if (level->item == MENU_TAB_USABLE) {
                    inventory_usable_cursor_restore();
                    goto draw;
                } else if (level->item == MENU_TAB_CARDS) {
                    inventory_cards_cursor_restore(inventory_cards_kept_list);
                }
            } else {
                tabs_make_current(level);
                menu_levels.levels[1].item_before = menu_levels.levels[1].item;
            }
        }
    }
draw:
    inventory_tabs_draw(level, menu_levels.current);
    unsigned char tab = menu_levels.levels[0].item;
    switch (tab) {
    case MENU_TAB_EQUIP:
        inventory_equip_handler(&menu_levels.levels[1]);
        break;
    case MENU_TAB_NINPO:
        inventory_ninpo_handler(&menu_levels.levels[1]);
        break;
    case MENU_TAB_USABLE:
        inventory_usable_handler(&menu_levels.levels[1]);
        break;
    case MENU_TAB_CARDS:
        inventory_cards_handler(&menu_levels.levels[1]);
        break;
    case MENU_TAB_MAPS:
        inventory_maps_handler(&menu_levels.levels[1]);
        break;
    case MENU_TAB_PAGELESS:
        inventory_empty_handler(&menu_levels.levels[1]);
        break;
    }
    // the title card's voice plays only on the page of MENU_TAB_CARDS,
    // until the request leaves
    if (tab != MENU_TAB_CARDS || menu_levels.phase == MENU_PHASE_LEAVE) {
        // @hack redundant: title_card_voice_release already checks whether the
        // voice is playing
        if (stream_sound_is_playing(
                title_card_voice_number(title_card_voice_id()))) {
            title_card_voice_release();
        }
    }
    int choice;
    // @hack redundant: test next_mode for MENU_NEXT_MODE_NONE on assignment to
    // choice and again instead of using level->flags ? MENU_NEXT_MODE_NONE :
    // level->next_mode
    if (level->flags || ((choice = level->next_mode) == MENU_NEXT_MODE_NONE &&
                         level->next_mode == MENU_NEXT_MODE_NONE)) {
        choice = MENU_NEXT_MODE_NONE;
    }
    return choice;
}

// the technique list's scroll a step, in pixels
#define TECHNIQUE_SCROLL_STEP 5

static inline int int_at_most(int value, int limit)
{
    return value > limit ? limit : value;
}

static inline int int_at_least(int value, int limit)
{
    return value < limit ? limit : value;
}

// restoring the cursor also resets item_before. give it a different value
// so the draw code still sees the list change
static inline void list_change_keep(void)
{
    menu_levels.levels[1].item_before = 0;
    if (!menu_levels.levels[1].item) {
        menu_levels.levels[1].item_before = 1;
    }
}

int inventory_equip_handler(MenuLevel *level)
{
    int pick = PICK_NONE;
    int at_first = 0;
    if (menu_levels.current == 0) {
        at_first = 1;
    } else {
        if (menu_levels.stepping == 0) {
            return MENU_NEXT_MODE_NONE;
        }
        befores_keep(level);
        if (level->item_before != level->item) {
            rows_clear(level);
            inventory_equip_cursor_to_ready(level->item);
            list_change_keep();
        }
        int count;
        unsigned short *ids;
        unsigned char *marks;
        if (level->item == EQUIP_WEAPONS) {
            count = inventory_slot_0_count;
            ids = inventory_slot_0_ids;
            marks = inventory_slot_0_marks;
        } else if (level->item == EQUIP_PROJECTILES) {
            count = inventory_slot_1_count;
            ids = inventory_slot_1_ids;
            marks = inventory_slot_1_marks;
        } else {
            count = inventory_slot_7_count;
            ids = inventory_slot_7_ids;
            marks = inventory_slot_7_marks;
        }
        if (level->flags & MENU_LEVEL_BUSY) {
            slots_wait_step(level);
        } else if (level->back) {
            level->back = 0;
            bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
            if (level->state == INVENTORY_TECHNIQUES) {
                level->state = 0;
                cursor_release(level);
            } else if (level->state == INVENTORY_ASKING) {
                level->state = 0;
                cursor_release(level);
            } else {
                back_to_tabs(level);
            }
        } else if (menu_button_test_and_hold_back(PAD_Y, MENU_BUTTON_PRESSED) &&
                   level->item == EQUIP_WEAPONS && level->state == 0) {
            bank_sound_start(OPEN_SOUND, SOUND_NO_UNIT);
            level->state = INVENTORY_TECHNIQUES;
            level->page_value = 0;
            level->page_value_before = 0;
            cursor_hold(level);
        } else if (level->state == INVENTORY_TECHNIQUES) {
            // stop scrolling when the last technique reaches the bottom
            unsigned short limit =
                technique_list_row_count(inventory_slot_0_ids[level->row]);
            if (limit >= TECHNIQUE_ROWS_SHOWN) {
                limit -= TECHNIQUE_ROWS_SHOWN;
                // @hack redundant: the rows tested for 0 before the product
                if (limit > 0) {
                    limit *= TECHNIQUE_SCROLL_ROW;
                }
                if (pads[player_pads[0]].held & PAD_WAY_DOWN) {
                    level->page_value = int_at_most(
                        level->page_value + TECHNIQUE_SCROLL_STEP, limit);
                } else if (pads[player_pads[0]].held & PAD_WAY_UP) {
                    level->page_value = int_at_least(
                        level->page_value - TECHNIQUE_SCROLL_STEP, 0);
                }
            }
        } else if (level->code == CODE_PICK) {
            // selecting a slot 7 item already equipped in any slot clears
            // slot 7. equipping a projectile requires the item itself and
            // every item returned by item_list_first_two
            if (count != 0) {
                char item_list = item_inventory_list(ids[level->row]);
                kept_equip_list = level->item;
                int slot_7_item_held = 0;
                int unheld;
                if (item_list != INVENTORY_LIST_SLOT_7) {
                    unheld = 0;
                    if (ids[level->row] != character_infos[units[0].record]
                                               .slot_items[level->item]) {
                        unheld = 1;
                    }
                } else {
                    unheld = 1;
                    for (int i = 0; i < CHARACTER_SLOTS; i++) {
                        if (ids[level->row] ==
                            character_infos[units[0].record].slot_items[i]) {
                            unheld = 0;
                            slot_7_item_held = 1;
                            break;
                        }
                    }
                }
                pick = PICK_HELD;
                if (unheld || slot_7_item_held == 1) {
                    pick = PICK_TAKEN;
                    // @hack redundant: the state set to the 0 it holds
                    level->state = 0;
                    if (item_list == INVENTORY_LIST_SLOT_1) {
                        if (!inventory_count(ids[level->row])) {
                            pick = PICK_REFUSED;
                            bank_sound_start(MENU_REFUSED_SOUND, SOUND_NO_UNIT);
                            goto draw;
                        }
                        unsigned short carried[2];
                        int carried_count =
                            item_list_first_two(ids[level->row], carried);
                        for (int i = 0; carried_count > i; i++) {
                            if (!inventory_count(carried[i])) {
                                pick = PICK_REFUSED;
                                bank_sound_start(MENU_REFUSED_SOUND,
                                                 SOUND_NO_UNIT);
                                goto draw;
                            }
                        }
                    }
                    bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
                    unsigned char slot = level->item;
                    if (item_list == INVENTORY_LIST_SLOT_7) {
                        slot = 7;
                    }
                    if (!slot_7_item_held) {
                        player_slot_set(slot, ids[level->row]);
                    } else {
                        player_slot_set(slot, ITEM_NONE);
                    }
                    for (int i = 0; count > i; i++) {
                        char row_list = item_inventory_list_inline(ids[i]);
                        if (marks[i] == INVENTORY_MARK_READY &&
                            row_list == item_list) {
                            marks[i] = INVENTORY_MARK_LISTED;
                            break;
                        }
                    }
                    if (!slot_7_item_held) {
                        marks[level->row] = INVENTORY_MARK_READY;
                    }
                    slots_wait_start(level);
                    level->state = INVENTORY_LOADING;
                }
            }
        } else if (level->state == 0) {
            // @hack spelling: write out the body of row_step instead of calling
            // row_step(level, count > 0 ? count : 1)
            int last = 0;
            if (count > 0) {
                last = count - 1;
            }
            int command = pad_bindings_command(
                menu_alternate_bindings[MENU_BINDING_UP_DOWN]);
            if (command == MENU_COMMAND_NEXT) {
                int row = level->row + 1;
                row = row > last ? last : row;
                if (level->row_before != (level->row = row)) {
                    bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
                }
            } else if (command == MENU_COMMAND_PREVIOUS) {
                int row = level->row - 1;
                row = row < 0 ? 0 : row;
                if (level->row_before != (level->row = row)) {
                    bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
                }
            }
        }
    }
draw:
    inventory_equip_draw(level, at_first);
    unsigned char event = PROMPT_NONE;
    if (level->state == INVENTORY_ASKING) {
        event = PROMPT_ASKING;
    } else if (pick == PICK_TAKEN) {
        event = PROMPT_TAKEN;
    } else if (pick == PICK_HELD) {
        event = PROMPT_HELD;
    } else if (level->state == INVENTORY_TECHNIQUES) {
        event = PROMPT_TECHNIQUES;
    }
    inventory_prompt_draw(event);
    level->opened = 0;
    return MENU_NEXT_MODE_NONE;
}

// return the selected row in the usable items list. while a slot list covers
// it, use the row saved when that list opened
//
// @hack link: this helper and the next two use __forceinline. static inline
// changes the code for inventory_usable_handler
static __forceinline unsigned char usable_row(MenuLevel *level)
{
    if (level->state & INVENTORY_SLOT_2_OPEN) {
        return inventory_slot_2_open_row;
    }
    if (level->state & INVENTORY_SLOT_0_OPEN) {
        return inventory_slot_0_open_row;
    }
    return level->row;
}

// put back the usable list's place, kept while the slot 2 list, or the slot
// 0 list, was open over it
static __forceinline void usable_back_from_slot_2(MenuLevel *level)
{
    level->first_row = inventory_slot_2_open_first_row;
    level->row = inventory_slot_2_open_row;
    level->row_before = inventory_slot_2_open_row_before;
}

static __forceinline void usable_back_from_slot_0(MenuLevel *level)
{
    level->first_row = inventory_slot_0_open_first_row;
    level->row = inventory_slot_0_open_row;
    level->row_before = inventory_slot_0_open_row_before;
}

int inventory_usable_handler(MenuLevel *level)
{
    int not_used = 0;
    int at_first = 0;
    if (menu_levels.current == 0) {
        at_first = 1;
    } else {
        if (menu_levels.stepping == 0) {
            return MENU_NEXT_MODE_NONE;
        }
        befores_keep(level);
        if (level->item_before != level->item) {
            rows_clear(level);
        }
        int count = inventory_usable_count;
        if (level->state & INVENTORY_SLOT_2_OPEN) {
            count = inventory_slot_2_count;
        }
        if (level->state & INVENTORY_SLOT_0_OPEN) {
            count = inventory_slot_0_count;
        }
        if (level->flags & MENU_LEVEL_BUSY) {
            if (item_uses_unfinished == 1) {
                ItemUse *uses =
                    item_uses(inventory_usable_ids[usable_row(level)]);
                if (uses) {
                    item_uses_finish(uses, level);
                }
            }
            // @hack spelling: compare the flag against 0 on the left rather
            // than testing it directly
            if (0 != (level->flags & MENU_LEVEL_PAUSED)) {
                if (!player_slots_check()) {
                    level->wait = 0;
                }
            } else if (level->wait) {
                level->wait--;
            }
            if (!level->wait) {
                level->flags &= ~MENU_LEVEL_WAITING;
            }
        } else if (level->back) {
            level->back = 0;
            bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
            if (level->state == INVENTORY_ASKING) {
                level->state = 0;
                cursor_release(level);
            } else if (level->state == INVENTORY_SLOT_2_OPEN) {
                usable_back_from_slot_2(level);
                level->state = 0;
                cursor_release(level);
            } else if (level->state ==
                       (INVENTORY_SLOT_2_OPEN | INVENTORY_ASKING)) {
                level->state = INVENTORY_SLOT_2_OPEN;
            } else if (level->state == INVENTORY_SLOT_0_OPEN) {
                usable_back_from_slot_0(level);
                level->state = 0;
                cursor_release(level);
            } else if (level->state ==
                       (INVENTORY_SLOT_0_OPEN | INVENTORY_ASKING)) {
                level->state = INVENTORY_SLOT_0_OPEN;
            } else {
                back_to_tabs(level);
            }
        } else if (level->code == CODE_PICK) {
            if (level->state == INVENTORY_ASKING ||
                level->state == (INVENTORY_SLOT_2_OPEN | INVENTORY_ASKING) ||
                level->state == (INVENTORY_SLOT_0_OPEN | INVENTORY_ASKING)) {
                unsigned short id;
                char category;
                // @hack spelling: call item_category in each branch instead of
                // once after choosing id
                if (level->state ==
                    (INVENTORY_SLOT_2_OPEN | INVENTORY_ASKING)) {
                    id = inventory_usable_ids[inventory_slot_2_open_row];
                    category = item_category(id);
                } else if (level->state ==
                           (INVENTORY_SLOT_0_OPEN | INVENTORY_ASKING)) {
                    id = inventory_usable_ids[inventory_slot_0_open_row];
                    category = item_category(id);
                } else {
                    id = inventory_usable_ids[level->row];
                    category = item_category(id);
                }
                if (category == ITEM_CATEGORY_NOT_USED) {
                    bank_sound_start(NOT_USED_SOUND, SOUND_NO_UNIT);
                    not_used = 1;
                } else {
                    bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
                    ItemUse *uses = item_uses(id);
                    if (uses) {
                        int answer = item_uses_run(uses, level);
                        // item_uses_run never answers 1
                        if (answer == 1) {
                            level->state =
                                (level->state & INVENTORY_LIST_OPEN) |
                                INVENTORY_USING;
                            goto draw;
                        }
                        if (answer == USES_GOING_ON) {
                            level->state =
                                (level->state & INVENTORY_LIST_OPEN) |
                                INVENTORY_USE_GOING_ON;
                            goto draw;
                        }
                        if (answer == USES_RESTORED) {
                            if (level->state & INVENTORY_SLOT_2_OPEN) {
                                usable_back_from_slot_2(level);
                            }
                            if (level->state & INVENTORY_SLOT_0_OPEN) {
                                usable_back_from_slot_0(level);
                            }
                            if (!item_uses_unfinished) {
                                inventory_row_spend(level);
                            }
                        }
                    }
                }
                level->state = 0;
                cursor_release(level);
            } else if (level->state == INVENTORY_SLOT_2_OPEN) {
                // both slot lists ask for confirmation only if the selected
                // item is below its maximum level
                unsigned char row = level->row;
                if (item_chain_top_level(inventory_slot_2_ids[row]) >
                    inventory_slot_2_levels[row]) {
                    bank_sound_start(MENU_ASK_SOUND, SOUND_NO_UNIT);
                    level->state = INVENTORY_SLOT_2_OPEN | INVENTORY_ASKING;
                }
            } else if (level->state == INVENTORY_SLOT_0_OPEN) {
                unsigned char row = level->row;
                if (item_chain_top_level(inventory_slot_0_ids[row]) >
                    inventory_slot_0_levels[row]) {
                    bank_sound_start(MENU_ASK_SOUND, SOUND_NO_UNIT);
                    level->state = INVENTORY_SLOT_0_OPEN | INVENTORY_ASKING;
                }
            } else {
                ItemUse *uses = item_uses(inventory_usable_ids[level->row]);
                int would_do = uses ? item_uses_any(uses) : 0;
                if (would_do) {
                    bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
                    level->state = INVENTORY_ASKING;
                    menu_levels.levels[0].flags |= MENU_LEVEL_CURSOR_STILL;
                    if (inventory_slot_2_list_open(level)) {
                        level->state = INVENTORY_SLOT_2_OPEN;
                    } else if (inventory_slot_0_list_open(level)) {
                        level->state = INVENTORY_SLOT_0_OPEN;
                    }
                }
            }
        } else if (level->state & INVENTORY_USE_STAGES) {
            ItemUse *uses = item_uses(inventory_usable_ids[usable_row(level)]);
            if (uses && item_uses_run(uses, level) == USES_GOING_ON) {
                level->state = (level->state & INVENTORY_LIST_OPEN) |
                               INVENTORY_USE_GOING_ON;
            } else {
                item_uses_unfinished = 0;
                level->state = 0;
                cursor_release(level);
            }
        } else if (level->state == 0 || level->state == INVENTORY_SLOT_2_OPEN ||
                   level->state == INVENTORY_SLOT_0_OPEN) {
            row_step(level, count);
        }
    }
draw:
    inventory_usable_draw(level, at_first);
    unsigned char event = PROMPT_NONE;
    if (level->state == INVENTORY_ASKING) {
        event = PROMPT_ASKING;
    } else if (level->state == INVENTORY_SLOT_2_OPEN ||
               level->state == INVENTORY_SLOT_0_OPEN) {
        event = PROMPT_LIST_OPEN;
    } else if (not_used) {
        event = PROMPT_NOT_USED;
    } else if (level->state == (INVENTORY_SLOT_2_OPEN | INVENTORY_ASKING) ||
               level->state == (INVENTORY_SLOT_0_OPEN | INVENTORY_ASKING)) {
        event = PROMPT_LIST_ASKING;
    }
    inventory_prompt_draw(event);
    level->opened = 0;
    return MENU_NEXT_MODE_NONE;
}

int inventory_ninpo_handler(MenuLevel *level)
{
    int pick = PICK_NONE;
    int at_first = 0;
    if (menu_levels.current == 0) {
        at_first = 1;
    } else {
        if (menu_levels.stepping == 0) {
            return MENU_NEXT_MODE_NONE;
        }
        befores_keep(level);
        if (level->item_before != level->item) {
            rows_clear(level);
        }
        int count = inventory_slot_2_count;
        unsigned char *marks = inventory_slot_2_marks;
        if (level->flags & MENU_LEVEL_BUSY) {
            slots_wait_step(level);
        } else if (level->back) {
            level->back = 0;
            bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
            if (level->state == INVENTORY_ASKING ||
                level->state == INVENTORY_USE_GOING_ON) {
                level->state = 0;
                cursor_release(level);
            } else {
                back_to_tabs(level);
            }
        } else if (level->code == CODE_PICK) {
            if (level->state == 0) {
                pick = PICK_HELD;
                if (inventory_slot_2_ids[level->row] !=
                    character_infos[units[0].record].slot_items[2]) {
                    pick = PICK_TAKEN;
                    bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
                    // @hack redundant: the state set to the 0 it holds
                    level->state = 0;
                    player_slot_set(2, inventory_slot_2_ids[level->row]);
                    for (int i = 0; count > i; i++) {
                        if (marks[i] == INVENTORY_MARK_READY) {
                            marks[i] = INVENTORY_MARK_LISTED;
                            break;
                        }
                    }
                    marks[level->row] = INVENTORY_MARK_READY;
                    slots_wait_start(level);
                    level->state = INVENTORY_LOADING;
                }
            }
        } else if (level->state == 0) {
            row_step(level, count);
        }
    }
    inventory_ninpo_draw(level, at_first);
    unsigned char event = PROMPT_NONE;
    if (level->state == INVENTORY_ASKING) {
        event = PROMPT_ASKING;
    } else if (level->state == INVENTORY_USE_GOING_ON) {
        event = PROMPT_LIST_OPEN;
    } else if (pick == PICK_TAKEN) {
        event = PROMPT_TAKEN;
    } else if (pick == PICK_HELD) {
        event = PROMPT_HELD;
    }
    inventory_prompt_draw(event);
    level->opened = 0;
    return MENU_NEXT_MODE_NONE;
}

// scroll by two pixels per step until the last six lines are visible
#define DESCRIPTION_END_LINES 6
#define DESCRIPTION_SCROLL_STEP 2.0F

int inventory_cards_handler(MenuLevel *level)
{
    int at_first = 0;
    if (menu_levels.current == 0) {
        at_first = 1;
    } else {
        if (menu_levels.stepping == 0) {
            return MENU_NEXT_MODE_NONE;
        }
        if (level->row_before != level->row) {
            level->page_value = 0;
            level->description_scroll = 0.0F;
        }
        level->row_before = level->row;
        level->page_value_before = level->page_value;
        level->description_scroll_before = level->description_scroll;
        level->state_before = level->state;
        if (level->item_before != level->item) {
            rows_clear(level);
            inventory_cards_cursor_restore(level->item);
            list_change_keep();
        }
        int count;
        switch (level->item) {
        case CARDS_ITEMS:
            count = inventory_described_count;
            break;
        case CARDS_CHAPTER:
            count = 1;
            break;
        case CARDS_TITLE:
            count = 1;
            break;
        }
        if (level->flags & MENU_LEVEL_BUSY) {
            unpaused_wait_step(level);
        } else if (level->back) {
            level->back = 0;
            bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
            if (level->state == INVENTORY_DESCRIBED) {
                level->state = 0;
                cursor_release(level);
                if (level->item == CARDS_ITEMS) {
                    item_names_key_take();
                }
            } else {
                back_to_tabs(level);
            }
        } else {
            if (level->state != 0 && level->item == CARDS_ITEMS) {
                int width;
                int height;
                unsigned short lines = description_measure(
                    &width, &height, inventory_described_ids[level->row]);
                // @bug uninitialized: for an item whose description text is
                // missing, description_measure returns -1 and leaves height
                // unset. lines is then 0xffff. the scroll's end comes from
                // whatever the stack held. description_draw draws no such
                // description
                int line_height = height / lines;
                // @bug logic: description_draw stops at the last eight lines.
                // holding down moves this counter past that point, so scrolling
                // up has no visible effect until the counter catches up. seven-
                // and eight-line descriptions advance here without moving on
                // screen
                if (lines >= DESCRIPTION_END_LINES) {
                    lines -= DESCRIPTION_END_LINES;
                    // @hack redundant: lines tested for 0 before the product
                    if (lines > 0) {
                        lines *= line_height;
                    }
                    int held = pads[player_pads[0]].held;
                    // @hack type: truncate level->description_scroll to int for
                    // each test instead of comparing the float directly
                    if (held & PAD_WAY_DOWN) {
                        level->description_scroll += DESCRIPTION_SCROLL_STEP;
                        if (lines < (int)level->description_scroll) {
                            level->description_scroll = (float)lines;
                        }
                    } else if (held & PAD_WAY_UP) {
                        level->description_scroll -= DESCRIPTION_SCROLL_STEP;
                        if ((int)level->description_scroll < 0) {
                            level->description_scroll = 0.0F;
                        }
                    }
                }
            }
            // a pick keeps its list for the next request. on CARDS_ITEMS it
            // also shows the row's description and keeps the row and its item
            if (level->code == CODE_PICK && count > 0) {
                if (level->item == CARDS_ITEMS) {
                    if (level->state == 0) {
                        bank_sound_start(OPEN_SOUND, SOUND_NO_UNIT);
                        description_key_take();
                    }
                    level->state = INVENTORY_DESCRIBED;
                    cursor_hold(level);
                }
                inventory_cards_kept_list = level->item;
                if (level->item == CARDS_ITEMS) {
                    inventory_described_kept_row = level->row;
                    inventory_described_kept_id =
                        inventory_described_ids[level->row];
                }
            } else if (level->state == 0 && count > 0) {
                row_step(level, count);
            }
        }
    }
    inventory_cards_draw(level, at_first);
    inventory_prompt_draw(PROMPT_NONE);
    level->opened = 0;
    return MENU_NEXT_MODE_NONE;
}

int inventory_maps_handler(MenuLevel *level)
{
    int at_first = 0;
    if (menu_levels.current == 0) {
        at_first = 1;
    } else {
        if (menu_levels.stepping == 0) {
            return MENU_NEXT_MODE_NONE;
        }
        befores_keep(level);
        if (level->item_before != level->item) {
            rows_clear(level);
        }
        if (level->flags & MENU_LEVEL_BUSY) {
            unpaused_wait_step(level);
        } else if (level->back) {
            // @hack redundant: a test above 0 in the else of the test for 0
            if (level->state == 0) {
                level->back = 0;
                bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
                back_to_tabs(level);
            } else if (level->state > 0) {
                level->state--;
                bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
            }
        } else if (inventory_map_count != 0) {
            // a pick shows the row's map, unless its item has no word list
            if (level->code != MENU_CODE_NONE &&
                level->state < INVENTORY_MAP_SHOWN) {
                level->state++;
                bank_sound_start(OPEN_SOUND, SOUND_NO_UNIT);
                if (level->state == INVENTORY_MAP_SHOWN) {
                    level->page_value = 0;
                    level->page_value_before = 0;
                    unsigned short id = inventory_map_ids[level->row];
                    ItemWordList *list = item_word_list(id);
                    if (!list) {
                        level->state = 0;
                    } else {
                        inventory_map_word_count = list->count;
                        inventory_map_words = item_words(id);
                    }
                }
            } else if (menu_button_test_and_hold_back(PAD_Y,
                                                      MENU_BUTTON_PRESSED)) {
                map_view_zoom_reset();
                map_view_recentre();
            } else if (level->state == 0) {
                int command = pad_bindings_command(
                    menu_alternate_bindings[MENU_BINDING_UP_DOWN]);
                if (command == MENU_COMMAND_NEXT) {
                    int last = inventory_map_count - 1;
                    int row = level->row + 1 > last ? last : level->row + 1;
                    if (level->row_before != (level->row = row)) {
                        bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
                    }
                } else if (command == MENU_COMMAND_PREVIOUS) {
                    int row = level->row - 1;
                    row = row < 0 ? 0 : row;
                    if (level->row_before != (level->row = row)) {
                        bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
                    }
                }
            } else if (level->state == INVENTORY_MAP_SHOWN) {
                if (menu_button_test_and_hold_back(PAD_A,
                                                   MENU_BUTTON_REPEATED)) {
                    int last = inventory_map_word_count - 1;
                    int word = level->page_value + 1 > last
                                   ? last
                                   : level->page_value + 1;
                    level->page_value = word;
                    if (level->page_value_before != level->page_value) {
                        bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
                    }
                } else if (menu_button_test_and_hold_back(
                               PAD_X, MENU_BUTTON_REPEATED)) {
                    int word = level->page_value - 1;
                    word = word < 0 ? 0 : word;
                    level->page_value = word;
                    if (level->page_value_before != level->page_value) {
                        bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
                    }
                }
            }
        }
    }
    inventory_maps_draw(level, at_first);
    inventory_prompt_draw(PROMPT_NONE);
    level->opened = 0;
    if (level->state == 0) {
        menu_levels.levels[0].flags &= ~MENU_LEVEL_CURSOR_STILL;
    } else if (level->state == INVENTORY_MAP_SHOWN) {
        menu_levels.levels[0].flags |= MENU_LEVEL_CURSOR_STILL;
    }
    return MENU_NEXT_MODE_NONE;
}

int inventory_empty_handler(MenuLevel *level)
{
    level->opened = 0;
    inventory_prompt_draw(PROMPT_NONE);
    return MENU_NEXT_MODE_NONE;
}

// take a step of the tabs and of the backdrop behind the pages, and draw
// them. current is nonzero while a page is current. the tabs hide while a map
// is shown
void inventory_tabs_draw(MenuLevel *level, int current)
{
    unsigned char kinds[MENU_TABS_MAX] = {ROW_KIND_PLAIN, ROW_KIND_PLAIN,
                                          ROW_KIND_PLAIN, ROW_KIND_PLAIN,
                                          ROW_KIND_PLAIN, ROW_KIND_PLAIN};
    PageRequest request;
    // @hack type: pass the backdrop state and mode together in an 8-byte record
    // instead of passing &request.state
    PageBackdropRequest command;
    if (current) {
        kinds[level->item] = ROW_KIND_FOCUSED;
    }
    request.kinds = kinds;
    request.index = level->item;
    request.index_before = level->item_before;
    request.mode = PAGE_CURSOR_IN_LIST;
    request.choice = 0;
    request.count = MENU_TABS_MAX;
    // @hack redundant: both map transitions also test state_before != state.
    // TRANSITION_MAP_OPEN needs only !state_before && state.
    // TRANSITION_MAP_CLOSE needs only state_before && !state
    if (menu_levels.phase == MENU_PHASE_ENTER) {
        request.state = TRANSITION_ENTER;
        if (level->item == MENU_TAB_MAPS && menu_levels.levels[1].state) {
            request.state = MENU_TABS_ENTER_HIDDEN;
        }
    } else if (menu_levels.phase == MENU_PHASE_LEAVE) {
        // @bug logic: leaving an open map requests TRANSITION_LEAVE. the hidden
        // tabs reappear and slide offscreen. MENU_TABS_LEAVE_HIDDEN would keep
        // them hidden
        request.state = TRANSITION_LEAVE;
    } else if (level->item_before != level->item) {
        request.state = MENU_TABS_CHANGE;
    } else if (level->code != MENU_CODE_NONE) {
        request.state = MENU_TABS_PICKED;
    } else if (current && level->item == MENU_TAB_MAPS &&
               menu_levels.levels[1].state_before !=
                   menu_levels.levels[1].state &&
               !menu_levels.levels[1].state_before) {
        request.state = TRANSITION_MAP_OPEN;
    } else if (current && level->item == MENU_TAB_MAPS &&
               menu_levels.levels[1].state_before !=
                   menu_levels.levels[1].state &&
               !menu_levels.levels[1].state) {
        request.state = TRANSITION_MAP_CLOSE;
    } else {
        request.state = 0;
    }
    request.items = MENU_TABS_MAX;
    request.first = 0;
    command.state = request.state;
    command.mode = request.mode;
    page_backdrop_step_draw(&command.state);
    menu_levels_set_flag(menu_tabs_step_draw(&request), MENU_FLAG_TABS);
}
