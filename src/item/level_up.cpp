#include "item/inventory.h"
#include "item/level.h"
#include "item/table.h"
#include "save/saved_game.h"
#include "save/watched_totals.h"

unsigned short inventory_level_up(unsigned short item)
{
    Item *entry = item_for(item);
    if (entry) {
        int level;
        int index = 0;
        for (int i = 0; i < INVENTORY_ENTRIES; i++) {
            if (saved_game.inventory[i].count != 0 &&
                item == saved_game.inventory[i].item) {
                level = saved_game.inventory[index].count - 1;
                break;
            }
            index++;
        }
        // @bug uninitialized: for an item the inventory doesn't hold, level is
        // read unset, and a write below lands past the last entry
        level += entry->base;
        if (level < entry->limit) {
            saved_game.inventory[index].count++;
        } else if (level == entry->limit && entry->next != ITEM_NONE) {
            item = entry->next;
            saved_game.inventory[index].item = entry->next;
            saved_game.inventory[index].count = 1;
        }
    }
    watched_changed[WATCHED_INVENTORY] = 1;
    return item;
}
