#ifdef NGB_ARM64
#include <stdio.h>
#include <stdlib.h>
#include "motion_bindings.h"
#endif
#include "file/block.h"
#include "file/loaded.h"
#include "game/data_file.h"
#include "game/mode.h"
#include "game/world.h"
#include "item/inventory.h"
#include "item/table.h"
#include "map/data.h"
#include "map/file.h"
#include "map/ids.h"
#include "map/map.h"
#include "map/memory.h"
#include "save/saved_game.h"
#include "unit/unit.h"
#include "map/data/values.inc"

// map ID at this index, or MAP_NONE past the end of the list
static inline unsigned short data_id_at(unsigned char index)
{
    DataFile *data = DATA_FILE;
    unsigned short *maps =
        (unsigned short *)((char *)data + data_header()->maps);
    unsigned char count = 0;
    while (maps[count] < MAP_NONE) {
        count++;
    }
    if (count <= index) {
        return MAP_NONE;
    }
    return maps[index];
}

// data_ids_sum wraps at MAP_MEMORIES even on shorter lists
int data_ids_sum_count = DATA_IDS_SUM_COUNT_INITIAL;

int data_ids_total;
int data_ids_last;

unsigned short data_player_set_file(unsigned char index)
{
    unsigned short result = FILE_KEY_NONE;
    unsigned short *words;
    DataFile *data;
    switch (index) {
    case 0:
        data = DATA_FILE;
        words = (unsigned short *)((char *)data +
                                   ((DataHeader *)((char *)data + data->header))
                                       ->player_set_files[0]);
        if (words) {
            result = words[saved_game.player_set];
        }
        break;
    case 1:
        data = DATA_FILE;
        words = (unsigned short *)((char *)data +
                                   ((DataHeader *)((char *)data + data->header))
                                       ->player_set_files[1]);
        if (words) {
            result = words[saved_game.player_set];
        }
        break;
    }
    return result;
}

unsigned short data_item_level_file(unsigned short item)
{
    unsigned short result = FILE_KEY_NONE;
    DataFile *data = DATA_FILE;
    char level = inventory_count(item);
    if (level <= 0) {
        level = 1;
    }
    unsigned char index = level - 1;
    for (ItemLevelFiles *entry =
             (ItemLevelFiles *)((char *)data + data_header()->item_level_files);
         entry->item < ITEM_NONE; entry++) {
        if (item == entry->item) {
            unsigned short *words =
                (unsigned short *)((char *)data + entry->files);
            if (index < entry->count) {
                result = words[index];
            } else {
                result = words[0];
            }
            break;
        }
    }
    return result;
}

unsigned short data_map_key(unsigned short map)
{
    unsigned short result = MAP_KEY_NONE;
    DataFile *data = DATA_FILE;
    int *word = (int *)((char *)data + data_header()->map_keys);
    unsigned short listed = *word++;
    unsigned short value = *word++;
    while (listed < MAP_NONE) {
        if (listed == map) {
            result = value;
            break;
        }
        listed = *word++;
        value = *word++;
    }
    return result;
}

unsigned short data_item_motion_file(unsigned short item)
{
    unsigned short result = FILE_KEY_NONE;
    DataFile *data = DATA_FILE;
    for (WordPair *pair =
             (WordPair *)((char *)data + data_header()->item_motion_files);
         pair->key < ITEM_NONE; pair++) {
        if (item == pair->key) {
            result = pair->value;
            break;
        }
    }
    return result;
}

FileAddress data_item_motion_block(unsigned char slot, unsigned short item)
{
    FileAddress result = 0;
    int span = slot <= SLOT_ITEM_OWN_SPAN_LAST ? slot : SLOT_ITEM_SHARED_SPAN;
    DataFile *data = DATA_FILE;
    FileAddress low =
        (FileAddress)loaded_files[LOADED_SLOT_ITEM_FILES + span].data;
    FileAddress high =
        (FileAddress)loaded_files[LOADED_SLOT_ITEM_FILES + 1 + span].data;
    for (WordPair *pair =
             (WordPair *)((char *)data + data_header()->item_motion_files);
         pair->key < ITEM_NONE; pair++) {
        if (item == pair->key) {
            unsigned short file = pair->value;
#ifdef NGB_ARM64
            result = (FileAddress)ngb::motion_key_sets(
                (void *)file_address(file, low, high));
#else
            result = file_address(file, low, high);
#endif
            break;
        }
    }
    return result;
}

bool data_link_find(unsigned char chapter, unsigned short *map,
                    unsigned short *stage, unsigned short *exit,
                    unsigned short key)
{
    bool result = false;
    DataFile *data = DATA_FILE;
#ifdef NGB_ARM64
    const char *links;
    if (!mission_play_outside_live_story()) {
        links = (char *)data +
                ((int *)((char *)data + data_header()->links))[chapter];
    } else if (chapter < 2) {
        links = (char *)data + mission_link_offsets[chapter];
    } else if (chapter == 2) {
        // past the table. the xbox has data_ids_last there
        links = (char *)data + data_ids_last;
    } else {
        // the xbox takes an offset from the flags that follow
        fprintf(stderr,
                "data_link_find: a mission in map %u looked up key %u "
                "in the links of chapter %u\n",
                map_current, key, chapter);
        abort();
    }
    for (const DataLink *link = (const DataLink *)links;
#else
    int *offsets = (int *)((char *)data + data_header()->links);
    if (mission_play_outside_live_story()) {
        offsets = mission_link_offsets;
    }
    for (DataLink *link = (DataLink *)((char *)data + offsets[chapter]);
#endif
         link->to != MAP_NONE; link++) {
        if (link->map == map_current && link->key == key) {
            // @hack link: if (map) changes the inlined copy in
            // stream_areas_load
            if (0 != map) {
                *map = link->to;
            }
            if (stage) {
                *stage = link->stage;
            }
            if (exit) {
                *exit = link->exit;
            }
            result = true;
            break;
        }
    }
    return result;
}

void data_ids_sum(void)
{
    if (!data_ids_sum_on) {
        return;
    }
    data_ids_last = 0;
    data_ids_total = 0;
    for (int i = 0; i < data_ids_sum_count; i++) {
        data_ids_last = data_id_at(i % MAP_MEMORIES);
        data_ids_total += data_ids_last;
    }
}

void color_list_read(const unsigned int *commands, unsigned short stage)
{
    if (!commands) {
        return;
    }
    const unsigned int *command = commands;
    bool found = false;
    while (*command != COLOUR_COMMAND_END) {
        switch (*command++) {
        case COLOUR_COMMAND_ANY_STAGE: {
            unsigned char red = *command++;
            unsigned char green = *command++;
            unsigned char blue = *command++;
            unsigned char alpha = *command++;
            texture_factor_fade_color[0] = red;
            texture_factor_fade_color[1] = green;
            texture_factor_fade_color[2] = blue;
            texture_factor_fade_color[3] = alpha;
            found = true;
            break;
        }
        case COLOUR_COMMAND_STAGE: {
            unsigned short key = *command++;
            unsigned char red = *command++;
            unsigned char green = *command++;
            unsigned char blue = *command++;
            unsigned char alpha = *command++;
            if (key == stage) {
                texture_factor_fade_color[0] = red;
                texture_factor_fade_color[1] = green;
                texture_factor_fade_color[2] = blue;
                texture_factor_fade_color[3] = alpha;
                found = true;
            }
            break;
        }
        }
        if (found) {
            return;
        }
    }
    texture_factor_fade_color[0] = 255.0F;
    texture_factor_fade_color[1] = 255.0F;
    texture_factor_fade_color[2] = 255.0F;
    texture_factor_fade_color[3] = 255.0F;
}

int *data_children_find(unsigned char family, unsigned short kind)
{
    int *result = 0;
    DataFile *data = DATA_FILE;
    int *entry = (int *)((char *)data + data_header()->children);
    if (family != UNIT_NO_FAMILY) {
        int entry_family = *entry++;
        int entry_kind = *entry++;
        int offset = *entry++;
        while (entry_family != UNIT_NO_FAMILY) {
            if (family == entry_family && kind == entry_kind) {
                result = (int *)((char *)data + offset);
                break;
            }
            entry_family = *entry++;
            entry_kind = *entry++;
            offset = *entry++;
        }
    }
    return result;
}

unsigned short data_map_index(unsigned short map)
{
    int i = 0;
    DataFile *data = DATA_FILE;
    unsigned short *maps =
        (unsigned short *)((char *)data + data_header()->maps);
    while (maps[i] < MAP_NONE) {
        if (map == maps[i]) {
            break;
        }
        i++;
    }
    if (maps[i] >= MAP_NONE) {
        return MAP_NONE;
    }
    return i;
}
