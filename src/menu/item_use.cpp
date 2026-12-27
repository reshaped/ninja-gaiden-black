// uses and spends the usable items on inventory tab 2. for a use that raises
// an item by a level, the slot 2 or slot 0 list opens over the usable list to
// pick that item

#include "character/info.h"
#include "character/player.h"
#include "character/vitals.h"
#include "game/requests.h"
#include "item/inventory.h"
#include "item/level.h"
#include "item/table.h"
#include "item/use.h"
#include "menu/inventory.h"
#include "menu/inventory_lists.h"
#include "menu/item_view.h"
#include "menu/level.h"
#include "menu/status.h"
#include "save/saved_game.h"
#include "unit/unit.h"

// upgrade the item on the selected row in both the saved inventory and the open
// list. each upgrade has its own item ID
void inventory_slot_2_level_up(MenuLevel *level)
{
    for (int i = 0; i < INVENTORY_ENTRIES; i++) {
        InventoryEntry *entry = &saved_game.inventory[i];
        if (entry->count != 0 &&
            entry->item == inventory_slot_2_ids[level->row]) {
            unsigned short id = inventory_slot_2_ids[level->row];
            inventory_slot_2_ids[level->row] = inventory_level_up(id);
            inventory_slot_2_levels[level->row]++;
            return;
        }
    }
}

void inventory_slot_0_level_up(MenuLevel *level)
{
    for (int i = 0; i < INVENTORY_ENTRIES; i++) {
        InventoryEntry *entry = &saved_game.inventory[i];
        if (entry->count != 0 &&
            entry->item == inventory_slot_0_ids[level->row]) {
            unsigned short id = inventory_slot_0_ids[level->row];
            inventory_slot_0_ids[level->row] = inventory_level_up(id);
            inventory_slot_0_levels[level->row]++;
            return;
        }
    }
}

int item_uses_run(ItemUse *uses, MenuLevel *level)
{
    int result = 0;
    unsigned char record = units[0].record;
    for (int i = 0; i < ITEM_USES; i++) {
        if (uses[i].kind == ITEM_USE_END) {
            break;
        }
        int amount = uses[i].amount;
        switch (uses[i].kind) {
        case ITEM_USE_HEALTH_RESTORE:
            if (character_infos[record].health_max_total >
                character_infos[record].health_total) {
                // amount is a gain, so unit_health_share never gives 1 here
                if (unit_health_share(&units[0], amount)) {
                    unit_down_unless_revived(&units[0]);
                }
                result = USES_RESTORED;
            }
            break;
        case ITEM_USE_POINTS_RESTORE:
            if (character_infos[record].points_max >
                character_infos[record].points) {
                unit_points_add(&units[0], amount);
                result = USES_RESTORED;
            }
            break;
        case ITEM_USE_HEALTH_PIECE:
            // @hack type: cast vitals_limit's short to unsigned short here and
            // in the next two cases instead of using the short
            if ((unsigned short)vitals_limit(LIMIT_HEALTH_MAX) >
                character_infos[units[0].record].health_max[0]) {
                if (level->state == INVENTORY_ASKING) {
                    // @bug logic: at PIECES_MOST the upgrade still spends
                    // a piece, but pieces_add adds none
                    collection_raise_start(saved_game.pieces % PIECES_SET);
                    result = USES_RAISED;
                } else if (level->state == INVENTORY_USING) {
                    if (pieces_add(1)) {
                        collection_raise_start(COLLECTION_RAISE_RING);
                        result = USES_GOING_ON;
                    } else {
                        result = USES_RAISED;
                    }
                } else if (level->state == INVENTORY_USE_GOING_ON) {
                    result = USES_RAISED;
                }
            }
            break;
        case ITEM_USE_HEALTH_MAX_RAISE:
            if ((unsigned short)vitals_limit(LIMIT_HEALTH_MAX) >
                character_infos[units[0].record].health_max[0]) {
                if (level->state == INVENTORY_ASKING) {
                    collection_raise_start(COLLECTION_RAISE_RING);
                    result = USES_RAISED;
                } else if (level->state == INVENTORY_USE_GOING_ON) {
                    result = USES_RAISED;
                }
            }
            break;
        case ITEM_USE_POINTS_MAX_RAISE:
            if ((unsigned short)vitals_limit(LIMIT_POINTS_MAX) >
                character_infos[units[0].record].points_max) {
                gauge_raise_start();
                result = USES_RAISED;
            }
            break;
        case ITEM_USE_SLOT_2_LEVEL_UP:
            if (level->state == (INVENTORY_SLOT_2_OPEN | INVENTORY_ASKING)) {
                item_level_up_start();
                result = USES_GOING_ON;
            }
            break;
        case ITEM_USE_SLOT_0_LEVEL_UP:
            if (level->state == (INVENTORY_SLOT_0_OPEN | INVENTORY_ASKING)) {
                item_level_up_start();
                result = USES_GOING_ON;
            }
            break;
        default:
            result = -1;
            break;
        }
    }
    return result;
}

void item_uses_finish(ItemUse *uses, MenuLevel *level)
{
    for (int i = 0; i < ITEM_USES; i++) {
        if (uses[i].kind == ITEM_USE_END) {
            return;
        }
        switch (uses[i].kind) {
        case ITEM_USE_HEALTH_PIECE:
        case ITEM_USE_HEALTH_MAX_RAISE:
            if (collection_raise_ending == 1) {
                player_health_max_raise(vitals_limit(LIMIT_HEALTH_STEP));
                item_uses_unfinished = 0;
            }
            break;
        case ITEM_USE_POINTS_MAX_RAISE:
            if (gauge_raise_ending == 1) {
                inventory_row_spend(level);
            }
            break;
        }
    }
}

int item_uses_any(ItemUse *uses)
{
    int result = 0;
    unsigned char record = units[0].record;
    for (int i = 0; i < ITEM_USES; i++) {
        if (uses[i].kind == ITEM_USE_END) {
            break;
        }
        switch (uses[i].kind) {
        case ITEM_USE_HEALTH_RESTORE:
            if (character_infos[record].health_max_total >
                character_infos[record].health_total) {
                result = 1;
            }
            break;
        case ITEM_USE_POINTS_RESTORE:
            if (character_infos[record].points_max >
                character_infos[record].points) {
                result = 1;
            }
            break;
        case ITEM_USE_HEALTH_PIECE:
        case ITEM_USE_HEALTH_MAX_RAISE:
            // @hack type: two arms cast vitals_limit's short to unsigned short
            // instead of using the short
            if ((unsigned short)vitals_limit(LIMIT_HEALTH_MAX) >
                character_infos[record].health_max[0]) {
                result = 1;
            }
            break;
        case ITEM_USE_POINTS_MAX_RAISE:
            if ((unsigned short)vitals_limit(LIMIT_POINTS_MAX) >
                character_infos[record].points_max) {
                result = 1;
            }
            break;
        case ITEM_USE_SLOT_2_LEVEL_UP:
        case ITEM_USE_SLOT_0_LEVEL_UP:
            result = 1;
            break;
        }
    }
    return result;
}

void inventory_sublist_return(void)
{
    MenuLevel *level = &menu_levels.levels[1];
    // @bug memory: on an empty list row_step can leave row at 255. on the xbox
    // the upgrade then reads an ID past the list and writes past the list if
    // the player holds that ID
    if (level->state & INVENTORY_SLOT_2_OPEN) {
        inventory_slot_2_level_up(level);
        unsigned char row = level->row;
        if (inventory_slot_2_marks[row] == INVENTORY_MARK_READY) {
            player_slot_set(2, inventory_slot_2_ids[row]);
            level->flags =
                (level->flags & ~MENU_LEVEL_CURSOR_STILL) | MENU_LEVEL_PAUSED;
            level->wait = 1;
        }
        level->first_row = inventory_slot_2_open_first_row;
        level->row = inventory_slot_2_open_row;
        level->row_before = inventory_slot_2_open_row_before;
    } else if (level->state & INVENTORY_SLOT_0_OPEN) {
        inventory_slot_0_level_up(level);
        unsigned char row = level->row;
        if (inventory_slot_0_marks[row] == INVENTORY_MARK_READY) {
            player_slot_set(0, inventory_slot_0_ids[row]);
            level->flags =
                (level->flags & ~MENU_LEVEL_CURSOR_STILL) | MENU_LEVEL_PAUSED;
            level->wait = 1;
        }
        level->first_row = inventory_slot_0_open_first_row;
        level->row = inventory_slot_0_open_row;
        level->row_before = inventory_slot_0_open_row_before;
    }
    inventory_row_spend(level);
}

void inventory_row_spend(MenuLevel *level)
{
    inventory_usable_kept_row = level->row;
    inventory_usable_kept_id = inventory_usable_ids[level->row];
    inventory_pending.item = inventory_usable_kept_id;
    inventory_pending.amount = 1;
    if (inventory_spend_pending()) {
        // @bug memory: the last pass copies the row at inventory_usable_count,
        // and the stores after the loop clear it. with a full list that row is
        // past the end of all three arrays
        int i;
        for (i = level->row; inventory_usable_count > i; i++) {
            inventory_usable_ids[i] = inventory_usable_ids[i + 1];
            inventory_usable_marks[i] = inventory_usable_marks[i + 1];
            inventory_usable_held[i] = inventory_usable_held[i + 1];
        }
        inventory_usable_ids[i] = ITEM_NONE;
        inventory_usable_marks[i] = INVENTORY_MARK_EMPTY;
        inventory_usable_held[i] = 0;
        // first_row wraps to 255 where it was 0. every row fits then, and the
        // draw doesn't read it
        if (--inventory_usable_count <= level->row) {
            level->row--;
            level->first_row--;
        }
        if (inventory_usable_count == 0) {
            inventory_usable_ids[0] = ITEM_NONE;
            inventory_usable_marks[0] = INVENTORY_MARK_EMPTY;
            inventory_usable_held[0] = 0;
            level->row = 0;
            level->first_row = 0;
            MenuPage *page = level->page_entry;
            menu_levels.current--;
            menu_levels.levels[menu_levels.current].page = page->back_page;
            menu_levels.levels[menu_levels.current].item = page->back_item;
            menu_levels.levels[menu_levels.current].row = 0;
            menu_levels.levels[menu_levels.current].page_value = 0;
            menu_levels.levels[menu_levels.current].wait = 0;
            menu_levels.levels[menu_levels.current].flags = 0;
            level->item_before = level->item;
            level->state_before = 0;
        }
    } else {
        inventory_usable_held[level->row] =
            inventory_count(inventory_usable_ids[level->row]);
    }
}

int inventory_slot_2_list_open(MenuLevel *level)
{
    unsigned char row = level->row;
    ItemUse *uses = item_uses(inventory_usable_ids[row]);
    int result = 0;
    if (uses) {
        for (int i = 0; i < ITEM_USES; i++) {
            if (uses[i].kind == ITEM_USE_END) {
                break;
            }
            if (uses[i].kind == ITEM_USE_SLOT_2_LEVEL_UP) {
                inventory_slot_2_open_first_row = level->first_row;
                inventory_slot_2_open_row = row;
                inventory_slot_2_open_row_before = level->row_before;
                // @bug logic: this scrolls for tab 1's seven rows, and tab 2
                // shows six. in a list of seven or more, a ready item in the
                // last place is out of sight until the cursor moves
                inventory_ninpo_cursor_to_ready();
                result = 1;
                break;
            }
        }
    }
    return result;
}

int inventory_slot_0_list_open(MenuLevel *level)
{
    unsigned char row = level->row;
    ItemUse *uses = item_uses(inventory_usable_ids[row]);
    int result = 0;
    if (uses) {
        for (int i = 0; i < ITEM_USES; i++) {
            if (uses[i].kind == ITEM_USE_END) {
                break;
            }
            if (uses[i].kind == ITEM_USE_SLOT_0_LEVEL_UP) {
                inventory_slot_0_open_first_row = level->first_row;
                inventory_slot_0_open_row = row;
                inventory_slot_0_open_row_before = level->row_before;
                inventory_sublist_cursor_to_ready();
                result = 1;
                break;
            }
        }
    }
    return result;
}
