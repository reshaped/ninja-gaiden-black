// shop tab and page handlers, sales and upgrades

#include <stdlib.h>
#include "character/info.h"
#include "character/player.h"
#include "game/world.h"
#include "hud/item_get.h"
#include "item/inventory.h"
#include "item/level.h"
#include "item/table.h"
#include "map/ids.h"
#include "map/map.h"
#include "menu/band.h"
#include "menu/inventory_lists.h"
#include "menu/item_view.h"
#include "menu/level.h"
#include "menu/pad_bindings.h"
#include "menu/shop.h"
#include "menu/transition.h"
#include "save/saved_game.h"
#include "save/watched_totals.h"
#include "sound/play.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// a page's MenuLevel.state. the rewards page is always SHOP_BROWSING
#define SHOP_BROWSING 0
#define SHOP_ASKING 1
#define SHOP_PAYING 2
#define SHOP_LOADING 3 // the player's slot 0 loads the upgraded item

// MenuLevel.page_value on the rewards page. a part with a remark starts the
// remark on entry and waits for MENU_FLAG_PAGE to clear
#define REWARDS_SEEK 0 // gives the next reward due
#define REWARDS_TOKENS_SEEN 1 // a remark of REMARK_ORDER_TOKENS_SEEN
#define REWARDS_TOKENS_HELD 2 // a remark of REMARK_ORDER_TOKENS_HELD
#define REWARDS_ANNOUNCE 3 // REWARD_REMARK_TEXT_ID
#define REWARDS_SHOWING 4 // the reward's item, until ITEM_GET_OFF
#define REWARDS_NOTHING_NEW 6 // the remark of shop_remark_pick
#define REWARDS_LEAVE 7

#define REWARD_SOUNDS 3

// shop_buy_check's results
#define BUY_ALLOWED 0
#define BUY_SOLD_OUT 1
#define BUY_HELD 2 // the player holds all they may
#define BUY_TOO_DEAR 3

// shop_upgrade_check's results
#define UPGRADE_ALLOWED 0
#define UPGRADE_AT_TOP 1
#define UPGRADE_TOO_DEAR 2 // or the next level has no price
#define UPGRADE_HELD_BACK 3 // by item_level_held_back

// shop_prompt_draw's refusal on the buy page. on the upgrade page it is
// shop_upgrade_check's result
#define REFUSED_NONE 0
#define REFUSED_HELD 1

#define AMOUNT_MOST 99 // of an item bought at once

void shop_screen_step_draw_flagged(void);
void shop_tabs_draw_flagged(const MenuLevel *level);
void shop_list_draw(MenuLevel *level, int page);
void shop_item_draw(const MenuLevel *level, int page);
void shop_prompt_draw(const MenuLevel *level, int page, int refusal);
unsigned int shop_count_affordable(const MenuLevel *level);
int shop_payment_step(const MenuLevel *level);
int shop_buy_check(const MenuLevel *level);
int shop_upgrade_check(const MenuLevel *level);

// one plays, at random, as the rewards page opens
int shop_reward_sounds[REWARD_SOUNDS] = {
#include "menu/shop/shop_reward_sounds.inc"
};

int shop_tab_not_rewards;

unsigned char shop_remark_shown;

int shop_row_count;

unsigned short shop_reward_item; // being given, or ITEM_KINDS for none

unsigned short shop_row_kinds[SHOP_ROWS];

unsigned short shop_row_new_marks[SHOP_ROWS];

int shop_paying;

unsigned char shop_list_page;

unsigned int shop_row_prices[SHOP_ROWS];

unsigned short shop_row_ids[SHOP_ROWS];

int shop_payment_done;

unsigned char shop_row_flags[SHOP_ROWS];

int shop_payment_total;

unsigned char shop_tab_kinds[SHOP_TABS];

unsigned char shop_row_left[SHOP_ROWS];

int shop_rewards_handler(MenuLevel *level)
{
    if (menu_levels.current != 0) {
        if (menu_levels.stepping == 0) {
            return MENU_NEXT_MODE_NONE;
        }
        level->state_before = level->state;
        level->page_value_before = level->page_value;
        if (level->flags & MENU_LEVEL_BUSY) {
            if (level->wait) {
                level->wait--;
            }
            if (!level->wait) {
                level->flags &= ~MENU_LEVEL_WAITING;
                if (!level->flags) {
                    level->state = SHOP_BROWSING;
                }
            }
        }
        if (level->page_value == REWARDS_SEEK) {
            shop_reward_item = shop_reward_give_next();
            if (shop_reward_item != ITEM_KINDS) {
                level->page_value = REWARDS_TOKENS_SEEN;
                menu_levels.levels[0].flags |= MENU_LEVEL_CURSOR_STILL;
                shop_cllct_taken = 0;
                inventory_lists_clear();
                inventory_lists_build();
            } else {
                // tokens just taken get both of their remarks, even with no
                // reward due. a reward that raised shop_tokens_rewarded gets no
                // closing remark
                if (shop_cllct_taken == 1) {
                    level->page_value = REWARDS_TOKENS_SEEN;
                } else if (shop_tokens_rewarded_seen != shop_tokens_rewarded) {
                    level->page_value = REWARDS_LEAVE;
                    menu_levels.levels[0].flags &= ~MENU_LEVEL_CURSOR_STILL;
                } else {
                    level->page_value = REWARDS_NOTHING_NEW;
                }
                shop_cllct_taken = 0;
                shop_tokens_rewarded_seen = shop_tokens_rewarded;
            }
        } else if (level->page_value == REWARDS_TOKENS_SEEN) {
            if (!(level->flags & menu_level_flag_bits[MENU_FLAG_PAGE])) {
                level->page_value = REWARDS_TOKENS_HELD;
            }
        } else if (level->page_value == REWARDS_TOKENS_HELD) {
            if (!(level->flags & menu_level_flag_bits[MENU_FLAG_PAGE])) {
                level->page_value = shop_reward_item == ITEM_KINDS
                                        ? REWARDS_LEAVE
                                        : REWARDS_ANNOUNCE;
            }
        } else if (level->page_value == REWARDS_ANNOUNCE) {
            if (!(level->flags & menu_level_flag_bits[MENU_FLAG_PAGE])) {
                item_get_start_shop(shop_reward_item);
                level->page_value = REWARDS_SHOWING;
            }
        } else if (level->page_value == REWARDS_SHOWING) {
            if (item_get_state == ITEM_GET_OFF) {
                level->page_value = REWARDS_SEEK;
            }
        } else if (level->page_value == REWARDS_NOTHING_NEW) {
            if (!(level->flags & menu_level_flag_bits[MENU_FLAG_PAGE])) {
                level->page_value = REWARDS_LEAVE;
            }
        } else if (level->page_value == REWARDS_LEAVE) {
            MenuPage *entry = level->page_entry;
            int command =
                pad_bindings_command(menu_bindings[MENU_BINDING_CONFIRM]);
            // @bug logic: the last test always holds in this arm. the page
            // returns to the tabs without waiting for back or confirm
            if (level->back || command == MENU_COMMAND_CONFIRM ||
                level->page_value == REWARDS_LEAVE) {
                bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
                menu_levels.current = 0;
                menu_levels.levels[0].page = entry->back_page;
                menu_levels.levels[0].item = entry->back_item;
                menu_levels.levels[0].row = 0;
                menu_levels.levels[0].page_value = 0;
                menu_levels.levels[0].wait = 0;
                menu_levels.levels[0].flags = 0;
                level->item_before = level->item;
            }
        }
    }
    shop_list_draw(level, SHOP_PAGE_REWARDS);
    shop_item_draw(level, SHOP_PAGE_REWARDS);
    shop_prompt_draw(level, SHOP_PAGE_REWARDS, REFUSED_NONE);
    return MENU_NEXT_MODE_NONE;
}

// open page on the second level. on the buy page, MenuLevel.row is the amount
//
// @hack link: __forceinline keeps both calls in shop_tabs_handler in line,
// where inline would leave a call
static __forceinline void shop_page_open(MenuLevel *second, unsigned char page)
{
    second->page = page;
    second->item = 0;
    second->item_before = 0;
    second->row = 0;
    second->row_before = 0;
    second->back = 0;
    if (page == SHOP_PAGE_BUY) {
        second->row = 1;
        second->row_before = 1;
    }
    second->page_value = 0;
    second->page_value_before = 0;
    second->state = SHOP_BROWSING;
    second->state_before = 0;
    second->first_row = 0;
    second->wait = 1;
    second->flags = MENU_LEVEL_OPENING;
    second->opened = 1;
}

#define CODE_LEAVE 0 // the tabs' MenuLevel.code that ends the request

int shop_tabs_handler(MenuLevel *level)
{
    MenuLevel *second = &menu_levels.levels[1];
    if (level->page != SHOP_PAGE_TABS_OPEN) {
        if (level->item_before != level->item) {
            level->row = 0;
            second->item = 0;
            second->item_before = 0;
            second->row = 0;
            second->row_before = 0;
            second->page_value = 0;
            second->page_value_before = 0;
            second->first_row = 0;
        }
        if (level->flags & MENU_LEVEL_BUSY) {
            menu_level_wait_step(level);
        } else if (level->back) {
            bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
            menu_levels.phase = MENU_PHASE_LEAVE;
            level->next_mode = level->code;
        } else if (level->code == MENU_CODE_NONE) {
            // the tabs' bindings give no delta
            if (level->delta) {
                level->row = value_move_in_range(level->row, level->delta,
                                                 level->item_entry->input.wrap,
                                                 shop_row_left[level->row], 0);
            }
        } else if (level->code == CODE_LEAVE) {
            bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
            menu_levels.phase = MENU_PHASE_LEAVE;
            level->next_mode = level->code;
        } else {
            // SHOP_PAGE_TABS_OPEN is the only remaining code
            menu_levels.current = 1;
            menu_levels.levels[0].page = level->code;
            menu_levels.levels[0].wait = 1;
            menu_levels.levels[0].flags = MENU_LEVEL_OPENING;
            menu_levels.levels[0].opened = 1;
            MenuItem *tab = level->item_entry;
            menu_levels.list_last = 0;
            if (tab->opens == SHOP_PAGE_BUY) {
                bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
                menu_levels.list_last = shop_row_count - 1;
            } else if (tab->opens == SHOP_PAGE_UPGRADE) {
                bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
                menu_levels.list_last = inventory_leveled_count - 1;
            }
            unsigned char page = tab->opens;
            shop_page_open(second, page);
            if (page == SHOP_PAGE_REWARDS) {
                sound_start_unplaced(
                    shop_reward_sounds[rand() % REWARD_SOUNDS]);
                // @hack redundant: page_value set to the REWARDS_SEEK that
                // shop_page_open gave it
                second->page_value = REWARDS_SEEK;
                shop_cllct_take();
            }
        }
    } else {
        if (level->item_before != level->item) {
            level->row = 0;
        }
        if (level->flags & MENU_LEVEL_BUSY) {
            menu_level_wait_step(level);
        } else if (level->back) {
            level->back = 0;
        } else if (level->item_before != level->item) {
            if (level->code != MENU_CODE_NONE) {
                MenuItem *tab = level->item_entry;
                menu_levels.list_last = 0;
                if (tab->opens == SHOP_PAGE_BUY) {
                    menu_levels.list_last = shop_row_count - 1;
                } else if (tab->opens == SHOP_PAGE_UPGRADE) {
                    menu_levels.list_last = inventory_leveled_count - 1;
                }
                shop_page_open(second, tab->opens);
            } else {
                menu_levels.current = 0;
                level->page = SHOP_PAGE_TABS;
                level->row = 0;
                level->row_before = 0;
                level->page_value = 0;
                level->page_value_before = 0;
                level->first_row = 0;
                level->wait = 0;
                level->flags = 0;
                second->item_before = second->item;
            }
        }
    }
    shop_screen_step_draw_flagged();
    shop_tabs_draw_flagged(level);
    if (level->page != SHOP_PAGE_TABS_OPEN) {
        switch (level->item) {
        case SHOP_BUY_TAB:
            shop_buy_handler(second);
            break;
        case SHOP_UPGRADE_TAB:
            shop_upgrade_handler(second);
            break;
        case SHOP_REWARDS_TAB:
            shop_rewards_handler(second);
            break;
        }
    }
    if (!level->flags && level->next_mode != MENU_NEXT_MODE_NONE) {
        return level->next_mode;
    }
    return MENU_NEXT_MODE_NONE;
}

// hold the cursors of both levels still while the shop asks and is paid
static inline void shop_cursor_hold(MenuLevel *level)
{
    menu_levels.levels[0].flags |= MENU_LEVEL_CURSOR_STILL;
    level->flags |= MENU_LEVEL_CURSOR_STILL;
}

static inline void shop_cursor_release(MenuLevel *level)
{
    menu_levels.levels[0].flags &= ~MENU_LEVEL_CURSOR_STILL;
    level->flags &= ~MENU_LEVEL_CURSOR_STILL;
}

int shop_buy_handler(MenuLevel *level)
{
    int refusal = REFUSED_NONE;
    if (menu_levels.current != 0) {
        if (menu_levels.stepping == 0) {
            return MENU_NEXT_MODE_NONE;
        }
        level->row_before = level->row;
        level->state_before = level->state;
        // the amount starts at 1 for each item
        if (level->item_before != level->item) {
            level->row = 1;
        }
        if (level->row == 0) {
            level->row = 1;
        }
        if (level->flags & MENU_LEVEL_BUSY) {
            if (level->wait) {
                level->wait--;
            }
            if (!level->wait) {
                menu_levels.levels[0].flags &= ~MENU_LEVEL_WAITING;
                level->flags &= ~MENU_LEVEL_WAITING;
            }
        } else {
            int command =
                pad_bindings_command(menu_bindings[MENU_BINDING_CONFIRM]);
            if (level->state == SHOP_PAYING) {
                if (!shop_payment_step(level)) {
                    level->state = SHOP_BROWSING;
                    shop_cursor_release(level);
                    inventory_add_with_companion(shop_row_ids[level->item],
                                                 level->row);
                    shop_stock_take(level);
                    level->row = 1;
                    inventory_lists_clear();
                    inventory_lists_build();
                    saved_game.shop_changed = 1;
                }
            } else if (level->back) {
                bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
                if (level->state == SHOP_BROWSING) {
                    menu_levels.current = 0;
                    menu_levels.levels[0].page = level->code;
                    menu_levels.levels[0].item = level->back_item;
                    menu_levels.levels[0].row = 0;
                    menu_levels.levels[0].page_value = 0;
                    menu_levels.levels[0].wait = 0;
                    menu_levels.levels[0].flags = 0;
                    level->item_before = level->item;
                } else if (level->state == SHOP_ASKING) {
                    level->state = SHOP_BROWSING;
                    shop_cursor_release(level);
                }
            } else if (command == MENU_COMMAND_CONFIRM) {
                if (level->state == SHOP_ASKING) {
                    level->state = SHOP_PAYING;
                    bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
                } else if (level->state == SHOP_BROWSING) {
                    switch (shop_buy_check(level)) {
                    case BUY_ALLOWED:
                        level->state = SHOP_ASKING;
                        shop_cursor_hold(level);
                        bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
                        break;
                    case BUY_HELD:
                        refusal = REFUSED_HELD;
                        break;
                    }
                }
            } else if (level->delta && level->state == SHOP_BROWSING) {
                // limit quantity by stock and available money. for unlimited
                // stock use the remaining inventory space. the minimum is one
                int most = shop_row_left[level->item];
                int affordable = shop_count_affordable(level);
                if (most == SHOP_LEFT_ENDLESS) {
                    unsigned short item = shop_row_ids[level->item];
                    int held = inventory_count(item);
                    most = item_count_limit(item);
                    if (most > AMOUNT_MOST) {
                        most = AMOUNT_MOST;
                    }
                    most -= held;
                }
                if (most > affordable) {
                    most = affordable;
                }
                if (most <= 0) {
                    most = 1;
                }
                level->row =
                    value_move_in_range(level->row, level->delta,
                                        level->item_entry->input.wrap, most, 1);
                if (level->row_before != level->row) {
                    bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
                }
            }
        }
    }
    shop_list_draw(level, SHOP_PAGE_BUY);
    shop_item_draw(level, SHOP_PAGE_BUY);
    shop_prompt_draw(level, SHOP_PAGE_BUY, refusal);
    return MENU_NEXT_MODE_NONE;
}

#define UPGRADE_SOUND (SOUND_STREAM | 0x5b)

int shop_upgrade_handler(MenuLevel *level)
{
    int result = MENU_NEXT_MODE_NONE;
    int refusal = REFUSED_NONE;
    if (menu_levels.current != 0) {
        if (menu_levels.stepping == 0) {
            return result;
        }
        level->state_before = level->state;
        if (level->flags & MENU_LEVEL_BUSY) {
            // paused until the player's slots are loaded
            if (level->flags & MENU_LEVEL_PAUSED) {
                if (!player_slots_check()) {
                    level->wait = 0;
                    // @hack redundant: MENU_LEVEL_PAUSED cleared here and
                    // again below, with MENU_LEVEL_WAITING
                    menu_levels.levels[0].flags &= ~MENU_LEVEL_PAUSED;
                    level->flags &= ~MENU_LEVEL_PAUSED;
                }
            } else if (level->wait) {
                level->wait--;
            }
            if (!level->wait) {
                menu_levels.levels[0].flags &= ~MENU_LEVEL_WAITING;
                level->flags &= ~MENU_LEVEL_WAITING;
                if (level->state == SHOP_LOADING) {
                    level->state = SHOP_BROWSING;
                }
            }
        } else {
            int command =
                pad_bindings_command(menu_bindings[MENU_BINDING_CONFIRM]);
            if (level->state == SHOP_PAYING) {
                if (!shop_payment_step(level)) {
                    level->state = SHOP_BROWSING;
                    shop_cursor_release(level);
                    int row = level->item;
                    unsigned short item =
                        inventory_level_up(inventory_leveled_ids[row]);
                    unsigned char new_level = item_level(item);
                    inventory_leveled_levels[row] = new_level;
                    inventory_leveled_values[row] =
                        item_value_at_level(item, new_level);
                    inventory_leveled_ids[row] = item;
                    // the item of slot 0 is loaded again at its new level,
                    // and the page pauses for it
                    if (inventory_leveled_marks[row] & SHOP_ROW_IN_SLOT_0) {
                        player_slot_set(0, item);
                        // @hack redundant: MENU_LEVEL_CURSOR_STILL cleared
                        // again after shop_cursor_release
                        menu_levels.levels[0].flags =
                            (menu_levels.levels[0].flags &
                             ~MENU_LEVEL_CURSOR_STILL) |
                            MENU_LEVEL_PAUSED;
                        level->flags =
                            (level->flags & ~MENU_LEVEL_CURSOR_STILL) |
                            MENU_LEVEL_PAUSED;
                        level->wait = 1;
                        level->state = SHOP_LOADING;
                    }
                    shop_entries_unlock();
                    shop_fill();
                    saved_game.shop_changed = 1;
                }
            } else if (level->back) {
                bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
                if (level->state == SHOP_BROWSING) {
                    menu_levels.current = 0;
                    menu_levels.levels[0].page = level->code;
                    menu_levels.levels[0].item = level->back_item;
                    menu_levels.levels[0].row = 0;
                    menu_levels.levels[0].page_value = 0;
                    menu_levels.levels[0].wait = 0;
                    menu_levels.levels[0].flags = 0;
                    level->item_before = level->item;
                } else if (level->state == SHOP_ASKING) {
                    level->state = SHOP_BROWSING;
                    shop_cursor_release(level);
                }
            } else if (command == MENU_COMMAND_CONFIRM) {
                if (level->state == SHOP_ASKING) {
                    level->state = SHOP_PAYING;
                    bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
                    if (!sound_is_playing(UPGRADE_SOUND, SOUND_NO_UNIT)) {
                        stream_sound_play(UPGRADE_SOUND, 0);
                    }
                } else if (level->state == SHOP_BROWSING) {
                    refusal = shop_upgrade_check(level);
                    if (refusal == UPGRADE_ALLOWED) {
                        level->state = SHOP_ASKING;
                        shop_cursor_hold(level);
                        bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
                    }
                }
            }
        }
    }
    shop_list_draw(level, SHOP_PAGE_UPGRADE);
    shop_item_draw(level, SHOP_PAGE_UPGRADE);
    shop_prompt_draw(level, SHOP_PAGE_UPGRADE, refusal);
    if (!level->flags && level->next_mode != MENU_NEXT_MODE_NONE) {
        result = level->next_mode;
    }
    return result;
}

int shop_prompt_handler(MenuLevel *level)
{
    shop_prompt_draw(level, shop_list_page, REFUSED_NONE);
    return MENU_NEXT_MODE_NONE;
}

void shop_screen_step_draw_flagged(void)
{
    menu_levels_set_flag(shop_screen_step_draw(), MENU_FLAG_TABS);
}

void shop_tabs_draw_flagged(const MenuLevel *level)
{
    ShopTabsRequest request;
    request.mode = level->item;
    request.from = level->item_before;
    request.transition_kind = 0;
    if (menu_levels.phase == MENU_PHASE_ENTER) {
        request.transition_kind = TRANSITION_ENTER;
    } else if (menu_levels.phase == MENU_PHASE_LEAVE) {
        request.transition_kind = TRANSITION_LEAVE;
    } else if (level->item_before != level->item) {
        request.transition_kind = SHOP_TRANSITION_TAB;
    }
    shop_tab_kinds[SHOP_BUY_TAB] = SHOP_TAB_SHUT;
    shop_tab_kinds[SHOP_UPGRADE_TAB] = SHOP_TAB_SHUT;
    shop_tab_kinds[SHOP_REWARDS_TAB] = SHOP_TAB_SHUT;
    request.count = SHOP_TABS;
    if (menu_levels.current) {
        shop_tab_kinds[level->item] = SHOP_TAB_OPEN;
    }
    request.kinds = shop_tab_kinds;
    menu_levels_set_flag(shop_tabs_draw(&request), MENU_FLAG_SHOP_TABS);
}

#define REWARD_REMARK_TEXT_ID 5 // said before a reward's item is shown

// the rows shown of the buy and upgrade lists, and their ScrollWindow's rows
#define ROWS_SHOWN 6
#define SCROLL_LOWER_ROW 3
#define SCROLL_UPPER_ROW 2

// hand page's list, or its remark, to the shop's screen
void shop_list_draw(MenuLevel *level, int page)
{
    ShopListRequest request;
    shop_list_page = page;
    request.transition_kind = 0;
    if (menu_levels.phase == MENU_PHASE_ENTER) {
        request.transition_kind = TRANSITION_ENTER;
    } else if (menu_levels.phase == MENU_PHASE_LEAVE) {
        request.transition_kind = TRANSITION_LEAVE;
    } else if (menu_levels.levels[0].item_before !=
               menu_levels.levels[0].item) {
        request.transition_kind = SHOP_TRANSITION_TAB;
    } else if (level->item_before != level->item) {
        request.transition_kind = SHOP_TRANSITION_ROW;
    }
    request.at = level->item;
    request.at_before = level->item_before;
    request.rows = ROWS_SHOWN;
    request.first = 0;
    request.ids = 0;
    request.flags = 0;
    if (page == SHOP_PAGE_BUY) {
        request.count = shop_row_count;
        request.kind = SHOP_LIST_BUY;
        if (shop_row_count > ROWS_SHOWN) {
            ScrollWindow window = {ROWS_SHOWN, SCROLL_LOWER_ROW,
                                   SCROLL_UPPER_ROW};
            level->first_row =
                list_scroll_top(level, &window, level->item, level->item_before,
                                shop_row_count);
            request.first = level->first_row;
        }
        request.ids = shop_row_ids;
        request.prices = shop_row_prices;
        request.levels = inventory_leveled_levels;
        request.amount = level->row;
        request.left = shop_row_left;
        for (int i = 0; i < shop_row_count; i++) {
            shop_row_flags[i] = SHOP_ROW_LISTED;
            if (shop_row_new_marks[i]) {
                shop_row_flags[i] |= SHOP_ROW_NEW;
            }
            if (shop_row_kinds[i] == SHOP_KIND_SOLD_OUT ||
                shop_row_kinds[i] == SHOP_KIND_SOLD_OUT_ALT) {
                shop_row_flags[i] |= SHOP_ROW_SOLD_OUT;
            }
            if (shop_row_prices[i] > saved_game.money) {
                shop_row_flags[i] |= SHOP_ROW_TOO_DEAR;
            }
            if (i == level->item && level->state == SHOP_ASKING) {
                shop_row_flags[i] |= SHOP_ROW_BUYING;
            }
        }
        request.flags = shop_row_flags;
        request.bits = 0;
        if (level->row_before != level->row) {
            request.bits = level->row_before < level->row ? SHOP_AMOUNT_ROSE
                                                          : SHOP_AMOUNT_FELL;
        }
    } else if (page == SHOP_PAGE_UPGRADE) {
        request.count = inventory_leveled_count;
        request.kind = SHOP_LIST_UPGRADE;
        if (inventory_leveled_count > ROWS_SHOWN) {
            ScrollWindow window = {ROWS_SHOWN, SCROLL_LOWER_ROW,
                                   SCROLL_UPPER_ROW};
            level->first_row =
                list_scroll_top(level, &window, level->item, level->item_before,
                                inventory_leveled_count);
            request.first = level->first_row;
        }
        request.ids = inventory_leveled_ids;
        request.values = inventory_leveled_values;
        request.levels = inventory_leveled_levels;
        request.amount = 0;
        for (int i = 0; i < inventory_leveled_count; i++) {
            inventory_leveled_marks[i] = SHOP_ROW_LISTED;
            // the unsigned price comparison also rejects INVENTORY_VALUE_NONE
            unsigned int price = inventory_leveled_values[i];
            if (price == INVENTORY_VALUE_NONE) {
                inventory_leveled_marks[i] |= SHOP_ROW_TOP_LEVEL;
            }
            if (inventory_leveled_ids[i] ==
                character_infos[units[0].record].slot_items[0]) {
                inventory_leveled_marks[i] |= SHOP_ROW_IN_SLOT_0;
            }
            if (price > saved_game.money) {
                inventory_leveled_marks[i] |= SHOP_ROW_TOO_DEAR;
            }
        }
        request.flags = inventory_leveled_marks;
    } else if (page == SHOP_PAGE_REWARDS) {
        unsigned short part = level->page_value;
        request.kind = SHOP_LIST_REWARDS;
        request.text = 0;
        if (level->page_value_before != part) {
            if (part == REWARDS_TOKENS_SEEN) {
                int i = 0;
                for (int scan = 0; scan < SHOP_REMARKS; scan++, i++) {
                    if (shop_remarks[scan].order != REMARK_ORDER_TOKENS_SEEN) {
                        continue;
                    }
                    if (!shop_tokens_rewarded_seen) {
                        if (shop_remarks[scan].kind == REMARK_NONE_SEEN &&
                            !shop_remarks[scan].spoken) {
                            request.text = shop_remarks[i].text;
                            shop_remarks[i].spoken = 1;
                            break;
                        }
                    } else if (shop_remarks[scan].kind == REMARK_SEEN &&
                               !shop_remarks[scan].spoken) {
                        request.text = shop_remarks[i].text;
                        shop_remarks[i].spoken = 1;
                        break;
                    }
                }
                // at REWARD_TOKENS_MOST the shop marks the remark spoken
                // without displaying it
                if (shop_tokens_rewarded_seen >= REWARD_TOKENS_MOST) {
                    request.text = 0;
                }
            } else if (part == REWARDS_TOKENS_HELD) {
                int i = 0;
                for (int scan = 0; scan < SHOP_REMARKS; scan++, i++) {
                    if (shop_remarks[scan].order != REMARK_ORDER_TOKENS_HELD) {
                        continue;
                    }
                    if (saved_game.reward_tokens < REWARD_TOKENS_MOST) {
                        if (shop_remarks[scan].kind != REMARK_BELOW_MOST) {
                            continue;
                        }
                    } else if (shop_remarks[scan].kind != REMARK_AT_MOST) {
                        continue;
                    }
                    if (!shop_remarks[scan].spoken) {
                        request.text = shop_remarks[i].text;
                        shop_remarks[i].spoken = 1;
                        break;
                    }
                }
            } else if (part == REWARDS_ANNOUNCE) {
                request.text = REWARD_REMARK_TEXT_ID;
            } else if (part == REWARDS_NOTHING_NEW) {
                int i = shop_remark_pick();
                if (i != -1) {
                    request.text = shop_remarks[i].text;
                    shop_remarks[i].spoken = 1;
                }
            }
            if (request.text) {
                request.transition_kind = SHOP_TRANSITION_REMARK;
            }
        }
    }
    menu_levels_set_flag(shop_page_step_draw(&request), MENU_FLAG_PAGE);
}

#define VIEW_CHOICE 4 // an ItemViewRequest.choice that changes nothing

void shop_item_draw(const MenuLevel *level, int page)
{
    ItemViewRequest view;
    view.choice = VIEW_CHOICE;
    if (menu_levels.levels[0].item_before != menu_levels.levels[0].item) {
        view.transition_kind = SHOP_TRANSITION_TAB;
    } else if (menu_levels.phase == MENU_PHASE_ENTER) {
        view.transition_kind = TRANSITION_ENTER;
    } else if (menu_levels.phase == MENU_PHASE_LEAVE) {
        view.transition_kind = TRANSITION_LEAVE;
    } else if (level->item_before != level->item) {
        view.transition_kind = SHOP_TRANSITION_ROW;
    } else if (level->state == SHOP_PAYING &&
               level->state_before != SHOP_PAYING) {
        view.transition_kind = SHOP_TRANSITION_PAY;
    } else {
        view.transition_kind = 0;
    }
    if (page == SHOP_PAGE_BUY) {
        unsigned short item = shop_row_ids[level->item];
        view.item = item;
        view.item_before = shop_row_ids[level->item_before];
        view.kind = SHOP_LIST_BUY;
        view.held = inventory_count(item);
    } else if (page == SHOP_PAGE_UPGRADE) {
        view.item = inventory_leveled_ids[level->item];
        view.item_before = inventory_leveled_ids[level->item_before];
        view.kind = SHOP_LIST_UPGRADE;
    }
    if (menu_levels.levels[0].item == SHOP_REWARDS_TAB) {
        view.kind = SHOP_LIST_REWARDS;
    }
    menu_levels_set_flag(shop_item_view_draw(&view), MENU_FLAG_ITEM_VIEW);
}

// the band's messages
#define OPENING_TEXT_ID 0x17
#define CLOSING_TEXT_ID 0x18
#define BUY_PAYING_TEXT_ID 0x14
#define BUY_HELD_TEXT_ID 0x15
#define BUY_CANCELLED_TEXT_ID 0x16
#define UPGRADE_TOO_DEAR_TEXT_ID 0x12
#define UPGRADE_PAYING_TEXT_ID 0x1b
#define UPGRADE_CANCELLED_TEXT_ID 0x1c
#define UPGRADE_PAID_TEXT_ID 0x1d
#define UPGRADE_AT_TOP_TEXT_ID 0x1e
#define UPGRADE_HELD_BACK_TEXT_ID 0x1f

// hand the band its message and prompt. while a reward's item shows, the band
// isn't drawn and MENU_FLAG_BAND stays set
void shop_prompt_draw(const MenuLevel *level, int page, int refusal)
{
    PromptRequest request;
    request.transition_kind = 0;
    if (menu_levels.phase == MENU_PHASE_ENTER) {
        request.transition_kind = TRANSITION_ENTER;
    } else if (menu_levels.phase == MENU_PHASE_LEAVE) {
        request.transition_kind = TRANSITION_LEAVE;
    }
    request.list = page == SHOP_PAGE_BUY ? SHOP_LIST_BUY : SHOP_LIST_UPGRADE;
    request.message = 0;
    if (menu_levels.phase == MENU_PHASE_ENTER) {
        request.message = OPENING_TEXT_ID;
    } else if (menu_levels.phase == MENU_PHASE_LEAVE) {
        request.message = CLOSING_TEXT_ID;
    } else if (level->page == SHOP_PAGE_BUY) {
        if (level->state == SHOP_ASKING) {
            request.message = SHOP_BUY_ASKING_TEXT_ID;
        } else if (level->state_before != level->state) {
            if (level->state == SHOP_PAYING) {
                request.message = BUY_PAYING_TEXT_ID;
            } else if (level->state_before == SHOP_ASKING &&
                       level->state == SHOP_BROWSING) {
                request.message = BUY_CANCELLED_TEXT_ID;
            }
        } else if (refusal == REFUSED_HELD) {
            request.message = BUY_HELD_TEXT_ID;
        }
        request.mark = level->item;
    } else if (level->page == SHOP_PAGE_UPGRADE) {
        if (refusal == UPGRADE_AT_TOP) {
            request.message = UPGRADE_AT_TOP_TEXT_ID;
        } else if (refusal == UPGRADE_TOO_DEAR) {
            request.message = UPGRADE_TOO_DEAR_TEXT_ID;
        } else if (refusal == UPGRADE_HELD_BACK) {
            request.message = UPGRADE_HELD_BACK_TEXT_ID;
        } else if (level->state == SHOP_ASKING) {
            request.message = SHOP_UPGRADE_ASKING_TEXT_ID;
        } else if (level->state_before != level->state) {
            if (level->state == SHOP_PAYING) {
                request.message = UPGRADE_PAYING_TEXT_ID;
            } else if (level->state_before == SHOP_ASKING &&
                       level->state == SHOP_BROWSING) {
                request.message = UPGRADE_CANCELLED_TEXT_ID;
            } else if (level->state_before == SHOP_PAYING) {
                request.message = UPGRADE_PAID_TEXT_ID;
            }
        }
    }
    request.level =
        menu_levels.current ? PROMPT_SECOND_LEVEL : PROMPT_FIRST_LEVEL;
    int busy = 1;
    if (item_get_state == ITEM_GET_OFF) {
        if (!shop_tab_not_rewards) {
            request.list =
                shop_remark_shown ? SHOP_LIST_REMARK : SHOP_LIST_REWARDS;
        }
        busy = menu_band_step_draw(&request);
    }
    menu_levels_set_flag(busy, MENU_FLAG_BAND);
}

// return the quantity the player can afford at the selected price, or
// AMOUNT_MOST for a free item
unsigned int shop_count_affordable(const MenuLevel *level)
{
    unsigned int price = shop_row_prices[level->item];
    if (price) {
        return saved_game.money / price;
    }
    return AMOUNT_MOST;
}

// each payment step deducts the largest increment below the unpaid balance
#define PAYMENT_STEP_LARGE 1000
#define PAYMENT_STEP_MEDIUM 100
#define PAYMENT_STEP_SMALL 10

// take a step of level's payment, which the first call starts. return 1 while
// money is left to take. the last step takes the rest and returns 0
int shop_payment_step(const MenuLevel *level)
{
    int result = 0;
    if (!shop_paying) {
        if (level->page == SHOP_PAGE_BUY) {
            shop_paying = 1;
            shop_payment_total = level->row * shop_row_prices[level->item];
            shop_payment_done = 0;
        } else if (level->page == SHOP_PAGE_UPGRADE) {
            shop_paying = 1;
            shop_payment_total = inventory_leveled_values[level->item];
            shop_payment_done = 0;
        }
    }
    if (shop_paying) {
        int step;
        int left = shop_payment_total - shop_payment_done;
        if (left > PAYMENT_STEP_LARGE) {
            step = PAYMENT_STEP_LARGE;
        } else if (left > PAYMENT_STEP_MEDIUM) {
            step = PAYMENT_STEP_MEDIUM;
        } else if (left > PAYMENT_STEP_SMALL) {
            step = PAYMENT_STEP_SMALL;
        } else {
            step = 0;
        }
        if (step) {
            saved_game.money -= step;
            shop_payment_done += step;
            result = 1;
            watched_changed[WATCHED_MONEY] = 1;
        } else {
            saved_game.money += shop_payment_done - shop_payment_total;
            shop_paying = 0;
            shop_payment_total = 0;
            shop_payment_done = 0;
            watched_changed[WATCHED_MONEY] = 1;
        }
    }
    return result;
}

static inline bool shop_kind_is_sold_out(unsigned short kind)
{
    return kind == SHOP_KIND_SOLD_OUT || kind == SHOP_KIND_SOLD_OUT_ALT;
}

static __forceinline bool shop_item_is_held(unsigned short item)
{
    for (int i = 0; i < INVENTORY_ENTRIES; i++) {
        InventoryEntry *entry = &saved_game.inventory[i];
        if (entry->count && entry->item == item) {
            return true;
        }
    }
    return false;
}

// return a BUY_ result for the selected row and amount. a row with one left
// isn't sold to a player who holds its item, except the four counted kinds on
// live story maps
int shop_buy_check(const MenuLevel *level)
{
    int result = BUY_ALLOWED;
    unsigned short kind = shop_row_kinds[level->item];
    if (shop_kind_is_sold_out(kind)) {
        result = BUY_SOLD_OUT;
    } else if (shop_row_left[level->item] == 1 &&
               !(map_current >= MAP_LIVE_STORY_00 &&
                 map_current <= MAP_LIVE_STORY_03 &&
                 (kind == SHOP_KIND_HEALTH_RAISES ||
                  kind == SHOP_KIND_POINTS_RAISES ||
                  kind == SHOP_KIND_LEVELS_LEFT ||
                  kind == SHOP_KIND_COUNTED)) &&
               shop_item_is_held(shop_row_ids[level->item])) {
        result = BUY_HELD;
    } else if (level->row * shop_row_prices[level->item] > saved_game.money) {
        result = BUY_TOO_DEAR;
    } else {
        unsigned short item = shop_row_ids[level->item];
        unsigned char held = inventory_count(item);
        Item *entry = item_for(item);
        // @bug logic: the test leaves out the amount. a larger amount of
        // limited stock can pass the limit. the player pays for all of it and
        // gets only what fits
        if (!entry || entry->count_limit <= held) {
            result = BUY_HELD;
        }
    }
    return result;
}

// return whether the player may upgrade level's row, an UPGRADE_ result
int shop_upgrade_check(const MenuLevel *level)
{
    int result = UPGRADE_ALLOWED;
    unsigned short item = inventory_leveled_ids[level->item];
    unsigned char level_now = item_level(item);
    if (item_chain_top_level(item) <= level_now) {
        result = UPGRADE_AT_TOP;
    } else if (item_level_held_back(item)) {
        result = UPGRADE_HELD_BACK;
    } else {
        unsigned int price = inventory_leveled_values[level->item];
        if (price <= 0) {
            result = UPGRADE_TOO_DEAR;
        } else if (price > saved_game.money) {
            result = UPGRADE_TOO_DEAR;
        }
    }
    return result;
}
