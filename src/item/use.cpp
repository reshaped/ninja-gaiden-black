#include <limits.h>
#include "character/info.h"
#include "game/world.h"
#include "item/file.h"
#include "item/inventory.h"
#include "item/table.h"
#include "item/unit.h"
#include "item/use.h"
#include "save/saved_game.h"
#include "unit/kinds.h"
#include "unit/unit.h"

#define HUNDREDTH 0.01F

unsigned char item_category(unsigned short id)
{
    unsigned char category = 0;
    // @hack redundant: item_for already checks the upper bound when item_count
    // <= ITEM_NONE
    if (id < ITEM_NONE) {
        Item *item = item_for(id);
        if (item) {
            category = item->category;
        }
    }
    return category;
}

int item_unit_strike_index(unsigned char index)
{
    Unit *unit = &units[index];
    int id = unit->kind;
    ItemParameters *parameters = item_file_parameters(item_file(id));
    Item *item = item_for_one_exit(id);
    if (parameters && (item->flags & ITEM_DAMAGE_BY_MOVE)) {
        return item_move_words(id)[unit->move].second;
    }
    return 0;
}

ItemUse *item_uses(unsigned short item)
{
    ItemUse *uses = 0;
    // @hack redundant: same upper bound as item_category
    if (item < ITEM_NONE) {
        Item *entry = item_for(item);
        if (entry && entry->has_uses) {
            uses = (ItemUse *)item_data(item);
        }
    }
    return uses;
}

float player_items_rate(int kind)
{
    int found = 0;
    int best = 0;
    // @hack type: the damage test treats kind as signed, the item lookup as
    // unsigned
    if ((char)kind == ITEM_USE_ITEM_DAMAGE_TAKEN) {
        best = USHRT_MAX;
    }
    float result = 1.0F;
    if (units[0].family == UNIT_CHARACTER && units[0].kind == CHAR_RYU) {
        CharacterInfo *info = &character_infos[units[0].record];
        for (int i = 0; i < CHARACTER_SLOTS; i++) {
            ItemUse *uses = item_uses(info->slot_items[i]);
            if (uses) {
                for (int j = 0; j < ITEM_USES && uses[j].kind != ITEM_USE_END;
                     j++) {
                    if ((unsigned char)kind == uses[j].kind) {
                        int rate = uses[j].amount;
                        found = 1;
                        if ((char)kind != ITEM_USE_ITEM_DAMAGE_TAKEN) {
                            if (best < rate) {
                                best = rate;
                            }
                        } else if (best > rate) {
                            best = rate;
                        }
                        break;
                    }
                }
            }
        }
        if (found) {
            result = best * HUNDREDTH;
        }
    }
    return result;
}

int player_items_timing(unsigned short *out, unsigned char kind)
{
    int found = 0;
    if (out) {
        out[0] = 0;
        out[1] = 0;
        if (units[0].family == UNIT_CHARACTER && units[0].kind == CHAR_RYU) {
            CharacterInfo *info = &character_infos[units[0].record];
            for (int i = 0; i < CHARACTER_SLOTS; i++) {
                ItemUse *uses = item_uses(info->slot_items[i]);
                if (uses) {
                    for (int j = 0;
                         j < ITEM_USES && uses[j].kind != ITEM_USE_END; j++) {
                        if (kind == uses[j].kind) {
                            if (found) {
                                // compare amount / period without rounding
                                if ((unsigned int)(uses[j].amount * out[0]) >
                                    (unsigned int)(out[1] * uses[j].period)) {
                                    out[0] = uses[j].period;
                                    out[1] = uses[j].amount;
                                }
                            } else {
                                out[0] = uses[j].period;
                                out[1] = uses[j].amount;
                            }
                            found = 1;
                            break;
                        }
                    }
                }
            }
        }
    }
    return found;
}

int inventory_has_use(unsigned char kind)
{
    int result = 0;
    if (units[0].family == UNIT_CHARACTER && units[0].kind == CHAR_RYU) {
        for (int i = 0; i < INVENTORY_ENTRIES; i++) {
            InventoryEntry *entry = &saved_game.inventory[i];
            if (entry->count != 0) {
                ItemUse *uses = item_uses(entry->item);
                if (uses) {
                    for (int j = 0;
                         j < ITEM_USES && uses[j].kind != ITEM_USE_END; j++) {
                        if (kind == uses[j].kind) {
                            result = 1;
                            goto done;
                        }
                    }
                }
            }
        }
        result = 0;
    }
done:
    return result;
}

float player_items_amount(unsigned char kind)
{
    unsigned short timing[2];
    float result = 0.0F;
    if (player_items_timing(timing, kind)) {
        result = timing[1] * HUNDREDTH;
    }
    return result;
}
