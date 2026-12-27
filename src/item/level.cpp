#include "character/info.h"
#include "file/loaded.h"
#include "item/file.h"
#include "item/inventory.h"
#include "item/level.h"
#include "item/table.h"
#include "item/use.h"
#include "math/float_word.h"
#include "save/saved_game.h"
#include "unit/unit.h"

static inline int *item_level_values(int id)
{
    Item *item = item_for(id);
    if (!item) {
        return 0;
    }
    if (!item->levels_offset) {
        return 0;
    }
    return (int *)((char *)loaded_files[LOADED_ITEM_TABLE].data +
                   item->levels_offset);
}

static inline float *item_file_list_scales(ItemFile *file)
{
    ItemParameters *parameters = item_file_parameters(file);
    float *scales = 0;
    if (parameters && parameters->list_scales_offset) {
        scales = (float *)((char *)file + parameters->list_scales_offset);
    }
    return scales;
}

unsigned char item_level(unsigned short item)
{
    unsigned char level = 0;
    Item *entry = item_for(item);
    if (entry) {
        int index = 0;
        for (int i = 0; i < INVENTORY_ENTRIES; i++) {
            if (item == saved_game.inventory[i].item) {
                // a count of zero wraps to 0xff
                level = saved_game.inventory[index].count - 1;
                if (level == 0xff) {
                    level = 0;
                }
                break;
            }
            index++;
        }
        level += entry->base;
        if (level > entry->limit) {
            level = entry->limit;
        }
    }
    return level;
}

int item_value_at_level(unsigned short item, unsigned short level)
{
    int value = 0;
    int *values = item_level_values(item);
    if (values) {
        value = values[level];
    }
    return value;
}

unsigned short item_level_word(unsigned short item)
{
    unsigned short word = 0;
    ItemParameters *parameters = item_file_parameters(item_file(item));
    if (parameters) {
        unsigned char level = item_level(item);
        word = parameters->level_word;
        if (level > 0) {
            ItemLevelScale *scales = item_level_scales(item);
            if (scales) {
                FLOAT_WORD_SCALE(word, scales[level].level_word);
            }
        }
    }
    return word;
}

float item_level_damage_scale(unsigned short item)
{
    float scale = 1.0F;
    ItemParameters *parameters = item_file_parameters(item_file(item));
    if (parameters) {
        unsigned char level = item_level(item);
        if (level > 0) {
            ItemLevelScale *scales = item_level_scales(item);
            if (scales) {
                scale = scales[level].damage;
            }
        }
    }
    return scale;
}

float player_items_scale_for(unsigned short item)
{
    float scale = 1.0F;
    unsigned short *carried = character_infos[units[0].record].slot_items;
    for (int i = 0; i < CHARACTER_SLOTS; i++) {
        if (carried[i] < ITEM_NONE) {
            unsigned short *list = item_list(carried[i]);
            if (list) {
                for (int j = 0; *list != ITEM_NONE; list++, j++) {
                    if (item == *list) {
                        float *scales =
                            item_file_list_scales(item_file(carried[i]));
                        if (scales) {
                            scale = scales[j];
                            goto done;
                        }
                    }
                }
            }
        }
    }
done:
    return scale;
}

float item_share_scale(Unit *unit, unsigned short item)
{
    float scale = 1.0F;
    if (unit->family == UNIT_CHARACTER) {
        ItemUse *uses = item_uses(item);
        if (uses) {
            for (int i = 0; i < ITEM_USES; i++) {
                if (uses[i].kind == ITEM_USE_END) {
                    break;
                }
                if (uses[i].kind == ITEM_USE_SHARE_SCALED) {
                    ItemShareScale *scales = item_share_scales(item);
                    if (scales) {
                        unsigned short most =
                            character_infos[unit->record].health_max_total;
                        if (!most) {
                            most = 1;
                        }
                        float share =
                            (float)character_infos[unit->record].health_total /
                            most;
                        // @hack spelling: !(share >= scales->share) also
                        // accepts NaN
                        while (!(share >= scales->share)) {
                            scales++;
                        }
                        scale = scales->scale;
                    }
                    break;
                }
            }
        }
    }
    return scale;
}
