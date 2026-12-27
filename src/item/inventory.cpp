#include "game/world.h"
#include "item/inventory.h"
#include "item/table.h"
#include "save/saved_game.h"
#include "save/watched_totals.h"

int inventory_find(unsigned short item)
{
    int result = -1;
    int index = 0;
    for (int i = 0; i < INVENTORY_ENTRIES; i++) {
        if (saved_game.inventory[i].count != 0 &&
            item == saved_game.inventory[i].item) {
            result = index;
            break;
        }
        index++;
    }
    return result;
}

int inventory_count(unsigned short item)
{
    int result = 0;
    int index = 0;
    for (int i = 0; i < INVENTORY_ENTRIES; i++) {
        if (saved_game.inventory[i].count != 0 &&
            item == saved_game.inventory[i].item) {
            result = saved_game.inventory[index].count;
            break;
        }
        index++;
    }
    return result;
}

int inventory_add(unsigned short item, int amount)
{
    int result = 0;
    int index = inventory_find(item);
    if (amount < 0) {
        if (index != -1 &&
            saved_game.inventory[index].count != INVENTORY_COUNT_FIXED) {
            if (-amount < saved_game.inventory[index].count) {
                saved_game.inventory[index].count += amount;
            } else {
                saved_game.inventory[index].count = 0;
                saved_game.inventory[index].item = ITEM_NONE;
            }
        }
    } else {
        if (index == -1) {
            int found = INVENTORY_ENTRIES;
            int searched = 0;
            for (int i = 0; i < INVENTORY_ENTRIES; i++) {
                if (saved_game.inventory[i].count == 0 ||
                    saved_game.inventory[i].item >= ITEM_NONE) {
                    found = searched;
                    break;
                }
                searched++;
            }
            if (found < INVENTORY_ENTRIES) {
                index = found;
                saved_game.inventory[found].count = 0;
                saved_game.inventory[found].item = item;
            } else {
                return 0;
            }
        }
        if (saved_game.inventory[index].count != INVENTORY_COUNT_FIXED) {
            unsigned char limit = item_count_limit(item);
            // @bug arithmetic: the byte wraps above 255 before clamping to
            // limit. adding items can reduce the count
            saved_game.inventory[index].count += amount;
            if (limit < saved_game.inventory[index].count) {
                saved_game.inventory[index].count = limit;
            }
        }
    }
    if (index != -1 && saved_game.inventory[index].count != 0) {
        result = 1;
    }
    watched_changed[WATCHED_INVENTORY] = 1;
    return result;
}
