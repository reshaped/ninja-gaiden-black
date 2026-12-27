#include "item/level.h"
#include "item/table.h"
#include "unit/kinds.h"

// @hack link: this file has its own /Ob1 setting, apart from the directory
// options. /Ob1 keeps item_has_levels and item_chain_top_level out of line at
// the calls in image_catalog_image and image_catalog_lookup
int item_has_levels(unsigned short item)
{
    bool has_levels = false;
    Item *entry = item_for(item);
    if (entry &&
        (entry->base != 0 || entry->limit != 0 || entry->next != ITEM_NONE)) {
        has_levels = true;
    }
    return has_levels;
}

int item_chain_top_level(unsigned short item)
{
    unsigned short current = item;
    int followed = 0;
    int level = -1;
    int one_less = 0;
    if (item == ITEM_KATANA || item == ITEM_SABER || item == ITEM_E_KATA ||
        item == ITEM_E_SABER) {
        one_less = -1;
    }
    for (;;) {
        Item *entry = item_for(current);
        if (!entry) {
            break;
        }
        if (entry->base == 0 && entry->limit == 0 && entry->next == ITEM_NONE) {
            if (followed) {
                level++;
            }
            break;
        }
        if (entry->next == ITEM_NONE) {
            level = entry->limit;
            break;
        }
        level = entry->limit;
        current = entry->next;
        followed = 1;
    }
    if (one_less && level > 0) {
        level--;
    }
    if (current == ITEM_KOKU || current == ITEM_E_KOKU) {
        level = -1;
    }
    return level;
}
