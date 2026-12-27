// shop stock, rewards and shopkeeper remark selection

#include <stdlib.h>
#include "character/info.h"
#include "character/vitals.h"
#include "game/chapter.h"
#include "game/data_file.h"
#include "game/difficulty.h"
#include "game/saved_game.h"
#include "game/world.h"
#include "item/inventory.h"
#include "item/level.h"
#include "item/table.h"
#include "map/ids.h"
#include "map/link.h"
#include "map/map.h"
#include "menu/level.h"
#include "menu/request.h"
#include "menu/shop.h"
#include "save/saved_game.h"
#include "save/watched_totals.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// a difficulty's two lists of the shop
struct ShopListPair {
    int entries[2]; // byte offsets into the data file
    unsigned short counts[2];
};

// rewards require at least the listed token count. a reward without a chapter
// pays once. from the specified chapter onward, a chapter reward pays whenever
// the player lacks the item
struct ShopReward {
    unsigned short item;
    unsigned char tokens;
    unsigned char chapter; // or 0
};

// two counts for each live story list, both taken off the health raises left
unsigned char shop_health_raises_withheld_1[12] = {
#include "menu/shop_stock/shop_health_raises_withheld_1.inc"
};

unsigned char shop_health_raises_withheld_2[12] = {
#include "menu/shop_stock/shop_health_raises_withheld_2.inc"
};

int unread_42a948[3] = {
#include "menu/shop_stock/unread_42a948.inc"
};

unsigned char shop_row_entries[SHOP_ROWS]; // its entry's index in the list

ShopRemark shop_remarks[SHOP_REMARKS];

void inventory_add_with_companion(unsigned short item, unsigned short amount)
{
    inventory_add(item, amount);
    if (item == ITEM_ARW01) {
        if (!inventory_count(ITEM_BOW01)) {
            inventory_add(ITEM_BOW01, 1);
        }
    } else if (item == ITEM_ARW03) {
        if (!inventory_count(ITEM_BOW03)) {
            inventory_add(ITEM_BOW03, 1);
        }
    } else if (item == ITEM_SMOKEBOM) {
        saved_game.event_flags[EVENT_FLAG_SMOKEBOM] = 1;
    }
}

unsigned short *shop_list_entries(int which)
{
    if (map_current >= MAP_LIVE_STORY_00 && map_current <= MAP_LIVE_STORY_03) {
        DataFile *data = DATA_FILE;
        int *lists = (int *)data_file_section(LIVE_STORY_LISTS_SECTION);
        LiveStoryList *list = (LiveStoryList *)((char *)data + lists[which]);
        return (unsigned short *)((char *)data + list->entries);
    }
    int difficulty = saved_game.difficulty;
    DataFile *data = DATA_FILE;
    ShopListPair *pairs = (ShopListPair *)data_file_section(SHOP_LISTS_SECTION);
    int entries;
    if (which == 0) {
        entries = pairs[difficulty].entries[0];
    } else {
        entries = pairs[difficulty].entries[1];
    }
    return (unsigned short *)((char *)data + entries);
}

unsigned short shop_list_count(int which)
{
    unsigned short count;
    if (map_current >= MAP_LIVE_STORY_00 && map_current <= MAP_LIVE_STORY_03) {
        DataFile *data = DATA_FILE;
        int *lists = (int *)data_file_section(LIVE_STORY_LISTS_SECTION);
        LiveStoryList *list = (LiveStoryList *)((char *)data + lists[which]);
        count = list->count;
    } else {
        int difficulty = saved_game.difficulty;
        ShopListPair *pairs =
            (ShopListPair *)data_file_section(SHOP_LISTS_SECTION);
        if (which == 0) {
            count = pairs[difficulty].counts[0];
        } else {
            count = pairs[difficulty].counts[1];
        }
    }
    return count;
}

void shop_stock_take(const MenuLevel *level)
{
    if (shop_row_left[level->item] == 1) {
        shop_row_kinds[level->item] = SHOP_KIND_SOLD_OUT;
        unsigned short *entries = shop_list_entries(menu_request_value);
        saved_game.shop_stock[entries[shop_row_entries[level->item]]].kind =
            SHOP_KIND_SOLD_OUT;
        return;
    }
    if (map_current >= MAP_LIVE_STORY_00 && map_current <= MAP_LIVE_STORY_03) {
        unsigned short kind = shop_row_kinds[level->item];
        if (kind == SHOP_KIND_HEALTH_RAISES ||
            kind == SHOP_KIND_POINTS_RAISES || kind == SHOP_KIND_LEVELS_LEFT ||
            kind == SHOP_KIND_COUNTED) {
            if (level->row <= shop_row_left[level->item]) {
                shop_row_left[level->item] -= level->row;
            } else {
                shop_row_left[level->item] = 0;
            }
            if (shop_row_left[level->item] == 0) {
                shop_row_kinds[level->item] = SHOP_KIND_SOLD_OUT;
                unsigned short *entries = shop_list_entries(menu_request_value);
                saved_game.shop_stock[entries[shop_row_entries[level->item]]]
                    .kind = SHOP_KIND_SOLD_OUT;
            }
        }
    }
}

// while a stock entry is locked, kind selects the condition for putting
// it on sale. UNLOCK_ITEMS requires a katana or saber above level 0, or
// ITEM_SKATA or ITEM_SSABE in the inventory
#define UNLOCK_ITEMS 1
#define UNLOCK_EX_SYURI_FLAG 2 // EVENT_FLAG_EX_SYURI set
#define UNLOCK_FLAG_5D 3 // EVENT_FLAG_5D set
// both chapter checks use the same threshold
#define UNLOCK_BY_CHAPTER 4
#define UNLOCK_BY_CHAPTER_ALT 5

#define EVENT_FLAG_5D 0x5d
#define UNLOCK_CHAPTER 8

void shop_entries_unlock(void)
{
    int count = shop_list_count(menu_request_value);
    unsigned short *entries = shop_list_entries(menu_request_value);
    for (int i = 0; i < count; i++) {
        if (saved_game.shop_stock[entries[i]].state != SHOP_STOCK_LOCKED) {
            continue;
        }
        switch (saved_game.shop_stock[entries[i]].kind) {
        case UNLOCK_ITEMS:
            if (item_level(ITEM_KATANA) < 1 && item_level(ITEM_SABER) < 1 &&
                inventory_find(ITEM_SKATA) == -1 &&
                inventory_find(ITEM_SSABE) == -1) {
                continue;
            }
            break;
        case UNLOCK_EX_SYURI_FLAG:
            if (!saved_game.event_flags[EVENT_FLAG_EX_SYURI]) {
                continue;
            }
            break;
        case UNLOCK_FLAG_5D:
            if (!saved_game.event_flags[EVENT_FLAG_5D]) {
                continue;
            }
            break;
        case UNLOCK_BY_CHAPTER:
        case UNLOCK_BY_CHAPTER_ALT:
            if (chapter_current < UNLOCK_CHAPTER) {
                continue;
            }
            break;
        default:
            continue;
        }
        saved_game.shop_stock[entries[i]].state = SHOP_STOCK_ON_SALE;
        saved_game.shop_stock[entries[i]].new_mark = 1;
        saved_game.shop_stock[entries[i]].kind = SHOP_KIND_UNLOCKED;
    }
}

// without ITEM_ONIBI the cap is one upgrade lower
#define LIVE_STORY_POINTS_MOST 1000
#define POINTS_RAISES_MOST 4 // the most that a fill leaves to sell

static inline void shop_row_sell_out(int row, unsigned short entry)
{
    saved_game.shop_stock[entry].kind = SHOP_KIND_SOLD_OUT;
    shop_row_kinds[row] = SHOP_KIND_SOLD_OUT;
    shop_row_left[row] = 1;
}

void shop_fill(void)
{
    for (int i = 0; i < SHOP_ROWS; i++) {
        shop_row_left[i] = 0;
        shop_row_kinds[i] = 0;
        shop_row_new_marks[i] = 0;
    }
    for (int i = 0; i < SHOP_ROWS; i++) {
        shop_row_ids[i] = ITEM_NONE;
        shop_row_flags[i] = 0;
        shop_row_prices[i] = 0;
    }
    shop_list_page = SHOP_PAGE_BUY;
    DataFile *data = DATA_FILE;
    ShopStock *records = (ShopStock *)data_file_section(SHOP_STOCK_SECTION);
    int n = 0;
    int which = menu_request_value;
    // @hack spelling: writes shop_list_entries out here as an integer address
    // rather than call it
    unsigned long address;
    if (map_current >= MAP_LIVE_STORY_00 && map_current <= MAP_LIVE_STORY_03) {
        DataFile *file = DATA_FILE;
        int *lists = (int *)data_file_section(LIVE_STORY_LISTS_SECTION);
        LiveStoryList *list = (LiveStoryList *)((char *)file + lists[which]);
        address =
            (unsigned long)file + list->entries - (unsigned long)DATA_FILE;
    } else {
        int difficulty = saved_game.difficulty;
        ShopListPair *pairs =
            (ShopListPair *)data_file_section(SHOP_LISTS_SECTION);
        address = which == 0 ? pairs[difficulty].entries[0]
                             : pairs[difficulty].entries[1];
    }
    address += (unsigned long)data;
    shop_row_count = shop_list_count(which);
    for (int i = 0; i < shop_row_count; i++) {
        unsigned short *entries = (unsigned short *)address;
        if (saved_game.shop_stock[entries[i]].state != SHOP_STOCK_ON_SALE) {
            continue;
        }
        shop_row_ids[n] = records[entries[i]].item;
        unsigned char difficulty = saved_game.difficulty;
        if (difficulty == 0) {
            shop_row_prices[n] = records[entries[i]].prices[0];
        } else if (difficulty == 1) {
            shop_row_prices[n] = records[entries[i]].prices[1];
        } else if (difficulty == 2) {
            shop_row_prices[n] = records[entries[i]].prices[2];
        } else if (difficulty == 3) {
            shop_row_prices[n] = records[entries[i]].prices[3];
        } else {
            shop_row_prices[n] = records[entries[i]].prices[4];
        }
        shop_row_left[n] = records[entries[i]].count;
        shop_row_kinds[n] = saved_game.shop_stock[entries[i]].kind;
        // a sold-out ITEM_GRW_HP_S is counted again
        if (map_current >= MAP_LIVE_STORY_00 &&
            map_current <= MAP_LIVE_STORY_03 &&
            shop_row_kinds[n] == SHOP_KIND_SOLD_OUT &&
            records[entries[i]].item == ITEM_GRW_HP_S) {
            shop_row_kinds[n] = SHOP_KIND_HEALTH_RAISES;
        }
        shop_row_new_marks[n] = saved_game.shop_stock[entries[i]].new_mark;
        shop_row_entries[n] = i;
        if (map_current >= MAP_LIVE_STORY_00 &&
            map_current <= MAP_LIVE_STORY_03) {
            short health_most = vitals_limit(LIMIT_HEALTH_MAX);
            short health_step = vitals_limit(LIMIT_HEALTH_STEP);
            short points_most = LIVE_STORY_POINTS_MOST;
            short points_step = vitals_limit(LIMIT_POINTS_STEP);
            if (!inventory_count(ITEM_ONIBI)) {
                points_most = LIVE_STORY_POINTS_MOST - points_step;
            }
            // each arm that tests the kind keeps 1 left in a sold-out row
            if (shop_row_kinds[n] == SHOP_KIND_HEALTH_RAISES) {
                int health_max = character_infos[units[0].record].health_max[0];
                if (health_most - health_step < health_max) {
                    shop_row_sell_out(n, entries[i]);
                } else {
                    // @hack type: narrow the quotient from int to short before
                    // subtracting
                    short count = (health_most - health_max) / health_step;
                    count -= shop_health_raises_withheld_1[menu_request_value] +
                             shop_health_raises_withheld_2[menu_request_value] +
                             inventory_count(records[entries[i]].item);
                    if (count < 0) {
                        count = 0;
                    }
                    shop_row_left[n] = count;
                    if (!count) {
                        shop_row_sell_out(n, entries[i]);
                    }
                }
            } else if (records[entries[i]].kind == SHOP_KIND_HEALTH_RAISES) {
                shop_row_left[n] = 1;
            } else if (shop_row_kinds[n] == SHOP_KIND_POINTS_RAISES) {
                int points_max = character_infos[units[0].record].points_max;
                if (points_most - points_step < points_max) {
                    shop_row_sell_out(n, entries[i]);
                } else {
                    short count = (points_most - points_max) / points_step -
                                  inventory_count(records[entries[i]].item);
                    if (count < 0) {
                        count = 0;
                    }
                    shop_row_left[n] = count;
                    if (!count) {
                        shop_row_sell_out(n, entries[i]);
                    } else if (count > POINTS_RAISES_MOST) {
                        shop_row_left[n] = POINTS_RAISES_MOST;
                    }
                }
            } else if (records[entries[i]].kind == SHOP_KIND_POINTS_RAISES) {
                shop_row_left[n] = 1;
            } else if (shop_row_kinds[n] == SHOP_KIND_LEVELS_LEFT) {
                // owning the third item leaves no upgrades. owning the second
                // leaves one. otherwise two remain
                short count = 0;
                if (!inventory_count(ITEM_NINPO_00)) {
                    count = inventory_count(ITEM_KAEN_2) ? 1 : 2;
                }
                if (!inventory_count(ITEM_HYOGA_3)) {
                    if (inventory_count(ITEM_HYOGA_2)) {
                        count++;
                    } else {
                        count += 2;
                    }
                }
                if (!inventory_count(ITEM_SPARK_3)) {
                    if (inventory_count(ITEM_SPARK_2)) {
                        count++;
                    } else {
                        count += 2;
                    }
                }
                count -= inventory_count(records[entries[i]].item);
                if (count < 0) {
                    count = 0;
                }
                if (!count) {
                    shop_row_sell_out(n, entries[i]);
                } else {
                    shop_row_left[n] = count;
                }
            } else if (records[entries[i]].kind == SHOP_KIND_LEVELS_LEFT) {
                shop_row_left[n] = 1;
            }
        }
        n++;
    }
    shop_row_count = n;
}

void shop_cllct_take(void)
{
    int count = inventory_count(ITEM_CLLCT);
    if (!count) {
        return;
    }
    saved_game.reward_tokens += count;
    watched_changed[WATCHED_REWARD_TOKENS] = 1;
    if (saved_game.reward_tokens > REWARD_TOKENS_MOST) {
        saved_game.reward_tokens = REWARD_TOKENS_MOST;
        // @hack redundant: the change marked again
        watched_changed[WATCHED_REWARD_TOKENS] = 1;
    }
    // inventory_add leaves an entry of a fixed count, which is emptied here
    if (inventory_add(ITEM_CLLCT, -count)) {
        int index = inventory_find(ITEM_CLLCT);
        if (index != -1) {
            saved_game.inventory[index].count = 0;
            saved_game.inventory[index].item = ITEM_NONE;
            watched_changed[WATCHED_INVENTORY] = 1;
        }
    }
    shop_cllct_taken = 1;
}

unsigned short shop_reward_give_next(void)
{
    unsigned short result = ITEM_KINDS;
    ShopReward *rewards = (ShopReward *)data_file_section(REWARDS_SECTION);
    int count = *(int *)data_file_section(REWARD_COUNT_SECTION);
    for (int i = 0; count > i; i++) {
        if (shop_tokens_rewarded >= rewards[i].tokens && !rewards[i].chapter) {
            continue;
        }
        if (saved_game.reward_tokens < rewards[i].tokens) {
            continue;
        }
        if (!rewards[i].chapter || (chapter >= rewards[i].chapter &&
                                    inventory_find(rewards[i].item) == -1)) {
            unsigned short item = rewards[i].item;
            unsigned char amount = 1;
            if (item == ITEM_SMOKEBOM) {
                amount = item_count_limit(ITEM_SMOKEBOM) -
                         inventory_count(ITEM_SMOKEBOM);
            }
            inventory_add_with_companion(item, amount);
            if (shop_tokens_rewarded <= rewards[i].tokens) {
                shop_tokens_rewarded = rewards[i].tokens;
            }
            result = item;
            break;
        }
    }
    return result;
}

#define ORDER_NONE 0xff // above every remark's order

// flags for REMARK_FLAGGED. the first five select the first missing item from
// ITEM_GOD1 through ITEM_GOD5 once its event flag is set
#define REMARK_FLAG_GOD1 0
#define REMARK_FLAG_GOD2 1
#define REMARK_FLAG_GOD3 2
#define REMARK_FLAG_GOD4 3
#define REMARK_FLAG_GOD5 4
#define REMARK_FLAG_TO_CHAPTER_7 5
#define REMARK_FLAG_FROM_CHAPTER_8 6
#define REMARK_FLAG_FROM_CHAPTER_3 7
#define REMARK_FLAG_EVENT_1 8

// the event flags that set them
#define GOD_1_TO_4_REMARK_FLAG 0x53
#define GOD_5_REMARK_FLAG 0x54
#define EVENT_FLAG_1 1

int shop_remark_pick(void)
{
    unsigned char flags[REMARK_FLAGS];
    unsigned char least = ORDER_NONE;
    unsigned char ties = 0;
    for (int k = 0; k < REMARK_FLAGS; k++) {
        flags[k] = 0;
    }
    if (inventory_find(ITEM_GOD1) == -1) {
        if (saved_game.event_flags[GOD_1_TO_4_REMARK_FLAG]) {
            flags[REMARK_FLAG_GOD1] = 1;
        }
    } else if (inventory_find(ITEM_GOD2) == -1) {
        if (saved_game.event_flags[GOD_1_TO_4_REMARK_FLAG]) {
            flags[REMARK_FLAG_GOD2] = 1;
        }
    } else if (inventory_find(ITEM_GOD3) == -1) {
        if (saved_game.event_flags[GOD_1_TO_4_REMARK_FLAG]) {
            flags[REMARK_FLAG_GOD3] = 1;
        }
    } else if (inventory_find(ITEM_GOD4) == -1) {
        if (saved_game.event_flags[GOD_1_TO_4_REMARK_FLAG]) {
            flags[REMARK_FLAG_GOD4] = 1;
        }
    } else if (inventory_find(ITEM_GOD5) == -1) {
        if (saved_game.event_flags[GOD_5_REMARK_FLAG]) {
            flags[REMARK_FLAG_GOD5] = 1;
        }
    }
    if (chapter_current <= 7) {
        flags[REMARK_FLAG_TO_CHAPTER_7] = 1;
    }
    if (chapter_current >= 8) {
        flags[REMARK_FLAG_FROM_CHAPTER_8] = 1;
    }
    if (chapter_current >= 3) {
        flags[REMARK_FLAG_FROM_CHAPTER_3] = 1;
    }
    if (saved_game.event_flags[EVENT_FLAG_1]) {
        flags[REMARK_FLAG_EVENT_1] = 1;
    }
    unsigned char i;
    // find the lowest order among unspoken remarks. if none remain, reset the
    // applicable remarks and retry
    for (;;) {
        for (i = 0; i < SHOP_REMARKS; i++) {
            if (shop_remark_applies(i, flags, 1)) {
                if (least > shop_remarks[i].order) {
                    least = shop_remarks[i].order;
                    ties = 0;
                } else if (least == shop_remarks[i].order) {
                    ties++;
                }
            }
        }
        if (least != ORDER_NONE) {
            break;
        }
        for (i = 0; i < SHOP_REMARKS; i++) {
            if (shop_remark_applies(i, flags, 0)) {
                shop_remarks[i].spoken = 0;
            }
        }
    }
    unsigned char pick;
    if (ties > 0) {
        pick = (unsigned char)rand() % (ties + 1);
    } else {
        pick = 0;
    }
    // both loops count the same ties, so this is always set
    int found = 0;
    unsigned char j;
    for (j = 0; j < SHOP_REMARKS; j++) {
        if (shop_remark_applies(j, flags, 1) &&
            least == shop_remarks[j].order) {
            if (pick == 0) {
                found = 1;
                break;
            }
            pick--;
        }
    }
    if (!found) {
        return -1;
    }
    return j;
}
