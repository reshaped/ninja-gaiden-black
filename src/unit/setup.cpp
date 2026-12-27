#include <stdlib.h>
#include <string.h>
#include "character/info.h"
#include "contact/settle.h"
#include "game/data_file.h"
#include "map/link.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/mesh.h"
#include "model/model.h"
#include "save/watched_totals.h"
#include "system/compiler.h"
#include "unit/create.h"
#include "unit/lookup.h"
#include "unit/remove.h"
#include "unit/unit.h"

// ANY_CHAPTER bypasses the chapter check
#define ANY_CHAPTER CHAPTERS
#define RANDOM_HEALTHS 16
#define DROPS_MODES 3
// initial health and maximum for word 0, the only active word before the script
#define FIRST_HEALTH 100

int *unit_setup_character(unsigned char index, unsigned short kind);
int *object_children(unsigned char index, unsigned short kind);
int *item_children(unsigned char index, unsigned short kind);

// @hack spelling: read z first and count down alongside y_axis instead of
// calling matrix_translate_xyz_inline
static inline void matrix_translate_looped(const Vector &offset)
{
    float z = offset.z;
    float y = offset.y;
    float x = offset.x;
    const float *y_axis = &matrix_current.m[4];
    for (int i = 2; i >= 0; --i) {
        matrix_current.m[14 - i] = matrix_current.m[2 - i] * x + *y_axis * y +
                                   matrix_current.m[10 - i] * z +
                                   matrix_current.m[14 - i];
        y_axis = &matrix_current.m[7 - i];
    }
}

int *unit_setup(unsigned char index)
{
    Unit *unit = &units[index];
    int *children = 0;
    if (unit->family == UNIT_CHARACTER) {
        children = unit_setup_character(index, unit->kind);
    } else if (unit->family == UNIT_ITEM) {
        children = item_children(index, unit->kind);
    } else if (unit->family == UNIT_OBJECT) {
        children = object_children(index, unit->kind);
    }
    unit_place_at_rest(index);
    unit_trail_cloths_and_effects_reset(index);
    return children;
}

// apply the kind script and initialize part matrices at rest. return the child
// list or null
int *unit_setup_character(unsigned char index, unsigned short kind)
{
    Unit *unit = &units[index];
    if (unit->family != UNIT_CHARACTER) {
        return 0;
    }
    // unit_place_find guarantees record < CHARACTERS. this tests against UNITS
    if (unit->record >= UNITS) {
        return 0;
    }
    CharacterInfo *info = &character_infos[unit->record];
    if (!info->in_use) {
        return 0;
    }
    CharacterDrops *drops = &character_drops[unit->record];
    // @hack redundant: the sums after the script overwrite both initial totals
    info->health_max_total = FIRST_HEALTH;
    info->health_total = FIRST_HEALTH;
    info->health[0] = FIRST_HEALTH;
    info->health_max[0] = FIRST_HEALTH;
    for (int word = 1; word < HEALTH_WORDS; word++) {
        info->health[word] = HEALTH_UNUSED;
        info->health_max[word] = HEALTH_UNUSED;
    }
    info->points_max = 0;
    info->points = 0;
    // two 0xff bytes per slot give ITEM_NONE
    memset(info->slot_items, 0xff, sizeof(info->slot_items));
    unit->unk_27a9 = 0;
    drops->points_scale = 0.0F;
    drops->health_scale = 0.0F;
    drops->health_chance = 0.0F;
    drops->points_chance = 0.0F;
    drops->money_chance = 0.0F;
    drops->points = 0;
    drops->health = 0;
    drops->removed_at_once = 0;
    drops->fade_mode = 0;
    int next_slot = 0;
    int *command = data_kind_script(kind);
    // @hack redundant: the KIND_SCRIPT_END test below makes this flag
    // unnecessary
    bool found = false;
    while (*command != KIND_SCRIPT_END) {
        int op = *command++;
        if (op == KIND_SCRIPT_SETUP) {
            found = true;
            break;
        }
    }
    if (found) {
        int op;
        while ((op = *command) != KIND_SCRIPT_END && op != KIND_SCRIPT_SETUP &&
               op != KIND_SCRIPT_ITEM) {
            command++;
            switch (op) {
            case KIND_SCRIPT_HEALTH: {
                unsigned char word = (unsigned char)*command++;
                unsigned short health = (unsigned short)*command++;
                info->health[word] = info->health_max[word] = health;
                break;
            }
            case KIND_SCRIPT_RANDOM_HEALTH: {
                unsigned char word = (unsigned char)*command++;
                unsigned char for_chapter = (unsigned char)*command++;
                // @hack spelling: unroll the sixteen reads
                unsigned short healths[RANDOM_HEALTHS];
                healths[0] = (unsigned short)*command++;
                healths[1] = (unsigned short)*command++;
                healths[2] = (unsigned short)*command++;
                healths[3] = (unsigned short)*command++;
                healths[4] = (unsigned short)*command++;
                healths[5] = (unsigned short)*command++;
                healths[6] = (unsigned short)*command++;
                healths[7] = (unsigned short)*command++;
                healths[8] = (unsigned short)*command++;
                healths[9] = (unsigned short)*command++;
                healths[10] = (unsigned short)*command++;
                healths[11] = (unsigned short)*command++;
                healths[12] = (unsigned short)*command++;
                healths[13] = (unsigned short)*command++;
                healths[14] = (unsigned short)*command++;
                healths[15] = (unsigned short)*command++;
                if (chapter == for_chapter || for_chapter == ANY_CHAPTER) {
                    unsigned short health =
                        healths[rand() & (RANDOM_HEALTHS - 1)];
                    info->health[word] = info->health_max[word] = health;
                }
                break;
            }
            case KIND_SCRIPT_POINTS: {
                unsigned short points = (unsigned short)*command++;
                info->points_max = points;
                info->points = points;
                break;
            }
            case KIND_SCRIPT_HEALTH_DROP: {
                unsigned char for_chapter = (unsigned char)*command++;
                unsigned short amount = (unsigned short)*command++;
                float chance = *(float *)command++;
                if (chapter == for_chapter || for_chapter == ANY_CHAPTER) {
                    drops->health = amount;
                    drops->health_chance = chance;
                }
                break;
            }
            case KIND_SCRIPT_HEALTH_DROP_SCALE: {
                unsigned char for_chapter = (unsigned char)*command++;
                float scale = *(float *)command++;
                float chance = *(float *)command++;
                if (chapter == for_chapter || for_chapter == ANY_CHAPTER) {
                    drops->health_scale = scale;
                    drops->health_chance = chance;
                }
                break;
            }
            case KIND_SCRIPT_POINTS_DROP: {
                unsigned char for_chapter = (unsigned char)*command++;
                unsigned short amount = (unsigned short)*command++;
                float chance = *(float *)command++;
                if (chapter == for_chapter || for_chapter == ANY_CHAPTER) {
                    drops->points = amount;
                    drops->points_chance = chance;
                }
                break;
            }
            case KIND_SCRIPT_POINTS_DROP_SCALE: {
                unsigned char for_chapter = (unsigned char)*command++;
                float scale = *(float *)command++;
                float chance = *(float *)command++;
                if (chapter == for_chapter || for_chapter == ANY_CHAPTER) {
                    drops->points_scale = scale;
                    drops->points_chance = chance;
                }
                break;
            }
            case KIND_SCRIPT_MONEY_DROP: {
                unsigned char for_chapter = (unsigned char)*command++;
                unsigned short money = (unsigned short)*command++;
                float chance = *(float *)command++;
                if (chapter == for_chapter || for_chapter == ANY_CHAPTER) {
                    info->money = money;
                    drops->money_chance = chance;
                }
                break;
            }
            case KIND_SCRIPT_UNK_27A9: {
                char value = (char)*command++;
                unit->unk_27a9 = value;
                break;
            }
            case KIND_SCRIPT_SLOT_ITEM: {
                unsigned short slot_item = (unsigned short)*command++;
                if (next_slot < CHARACTER_SLOTS) {
                    info->slot_items[next_slot] =
                        unit_kind_remap(UNIT_ITEM, slot_item);
                    next_slot++;
                }
                break;
            }
            case KIND_SCRIPT_DROPS_REMOVED_AT_ONCE: {
                unsigned char value = (unsigned char)*command++;
                if (value < DROPS_MODES) {
                    drops->removed_at_once = value;
                }
                break;
            }
            case KIND_SCRIPT_DROPS_FADE_MODE: {
                unsigned char value = (unsigned char)*command++;
                if (value < DROPS_MODES) {
                    drops->fade_mode = value;
                }
                break;
            }
            }
        }
    }
    info->health_max_total = 0;
    info->health_total = 0;
    int i;
    for (i = 0; i < HEALTH_WORDS; i++) {
        if (info->health_max[i] != HEALTH_UNUSED) {
            // @hack redundant: unnecessary barrier while summing health
            _ReadWriteBarrier();
            info->health_max_total += info->health_max[i];
            info->health_total += info->health_max[i];
        }
    }
    for (i = 0; i < unit->part_count; i++) {
        int part = i;
        matrix_push_base_inline();
        while (part != PART_TREE_NO_PARENT) {
            Model *model = unit->model;
            matrix_translate_looped(model_mesh(model, part)->offset_vector);
            part = model_tree_entry_inline(model, part)->parent;
        }
        matrix_copy_inline(&unit->matrices[UNIT_OWN_MATRICES + i],
                           &matrix_current);
        matrix_stack_pop();
    }
    // @hack spelling: expand data_children_find here
    int *children = 0;
    DataFile *data = DATA_FILE;
    DataHeader *header = data_header();
    int *entry = (int *)((char *)data + header->children);
    int family = *entry++;
    int entry_kind = *entry++;
    int offset = *entry++;
    while (family != UNIT_NO_FAMILY) {
        if (family == UNIT_CHARACTER && kind == entry_kind) {
            children = (int *)((char *)data + offset);
            break;
        }
        family = *entry++;
        entry_kind = *entry++;
        offset = *entry++;
    }
    // @hack spelling: repeat the player test for each of the seven flags
    // instead of testing once
    // @hack spelling: subtract character_infos instead of testing unit->record
    if (info - character_infos == 0) {
        watched_changed[WATCHED_PLAYER_SLOT_ITEMS] = 1;
    }
    if (info - character_infos == 0) {
        watched_changed[WATCHED_PLAYER_HEALTH_MAX_TOTAL] = 1;
    }
    if (info - character_infos == 0) {
        watched_changed[WATCHED_PLAYER_HEALTH_TOTAL] = 1;
    }
    if (info - character_infos == 0) {
        watched_changed[WATCHED_PLAYER_HEALTH_MAX] = 1;
    }
    if (info - character_infos == 0) {
        watched_changed[WATCHED_PLAYER_HEALTH] = 1;
    }
    if (info - character_infos == 0) {
        watched_changed[WATCHED_PLAYER_POINTS_MAX] = 1;
    }
    if (info - character_infos == 0) {
        watched_changed[WATCHED_PLAYER_POINTS] = 1;
    }
    return children;
}

void unit_character_item_apply(unsigned char index, int slot,
                               unsigned short item)
{
    Unit *unit = &units[index];
    if (unit->family != UNIT_CHARACTER || unit->record >= UNITS) {
        return;
    }
    CharacterInfo *info = &character_infos[unit->record];
    if (!info->in_use) {
        return;
    }
    CharacterDrops *drops = &character_drops[unit->record];
    int next_slot = 0;
    int *command = data_kind_script(unit->kind);
    bool found = false;
    while (*command != KIND_SCRIPT_END) {
        int op = *command++;
        if (op == KIND_SCRIPT_ITEM) {
            unsigned char for_slot = (unsigned char)*command++;
            unsigned short named = (unsigned short)*command++;
            unsigned short for_item = unit_kind_remap(UNIT_ITEM, named);
            // @hack type: narrow slot to a byte
            if (((unsigned char)slot == for_slot ||
                 for_slot >= CHARACTER_SLOTS) &&
                item == for_item) {
                found = true;
                break;
            }
        }
    }
    if (!found) {
        return;
    }
    int op;
    while ((op = *command) != KIND_SCRIPT_END && op != KIND_SCRIPT_SETUP &&
           op != KIND_SCRIPT_ITEM) {
        command++;
        switch (op) {
        case KIND_SCRIPT_HEALTH: {
            unsigned char word = (unsigned char)*command++;
            unsigned short health = (unsigned short)*command++;
            info->health[word] = info->health_max[word] = health;
            // @hack spelling: repeat the player test instead of setting both
            // flags under one condition
            // @hack spelling: subtract character_infos instead of testing
            // unit->record
            if (info - character_infos == 0) {
                watched_changed[WATCHED_PLAYER_HEALTH_MAX] = 1;
            }
            if (info - character_infos == 0) {
                watched_changed[WATCHED_PLAYER_HEALTH] = 1;
            }
            break;
        }
        case KIND_SCRIPT_RANDOM_HEALTH: {
            unsigned char word = (unsigned char)*command++;
            unsigned char for_chapter = (unsigned char)*command++;
            // @hack spelling: unroll the sixteen health reads
            unsigned short healths[RANDOM_HEALTHS];
            healths[0] = (unsigned short)*command++;
            healths[1] = (unsigned short)*command++;
            healths[2] = (unsigned short)*command++;
            healths[3] = (unsigned short)*command++;
            healths[4] = (unsigned short)*command++;
            healths[5] = (unsigned short)*command++;
            healths[6] = (unsigned short)*command++;
            healths[7] = (unsigned short)*command++;
            healths[8] = (unsigned short)*command++;
            healths[9] = (unsigned short)*command++;
            healths[10] = (unsigned short)*command++;
            healths[11] = (unsigned short)*command++;
            healths[12] = (unsigned short)*command++;
            healths[13] = (unsigned short)*command++;
            healths[14] = (unsigned short)*command++;
            healths[15] = (unsigned short)*command++;
            if (chapter == for_chapter || for_chapter == ANY_CHAPTER) {
                unsigned short health = healths[rand() & (RANDOM_HEALTHS - 1)];
                info->health[word] = info->health_max[word] = health;
                if (info - character_infos == 0) {
                    watched_changed[WATCHED_PLAYER_HEALTH_MAX] = 1;
                }
                if (info - character_infos == 0) {
                    watched_changed[WATCHED_PLAYER_HEALTH] = 1;
                }
            }
            break;
        }
        case KIND_SCRIPT_POINTS: {
            unsigned short points = (unsigned short)*command++;
            info->points_max = points;
            info->points = points;
            if (info - character_infos == 0) {
                watched_changed[WATCHED_PLAYER_POINTS_MAX] = 1;
            }
            if (info - character_infos == 0) {
                watched_changed[WATCHED_PLAYER_POINTS] = 1;
            }
            break;
        }
        case KIND_SCRIPT_HEALTH_DROP: {
            unsigned char for_chapter = (unsigned char)*command++;
            unsigned short amount = (unsigned short)*command++;
            float chance = *(float *)command++;
            if (chapter == for_chapter || for_chapter == ANY_CHAPTER) {
                drops->health = amount;
                drops->health_chance = chance;
            }
            break;
        }
        case KIND_SCRIPT_HEALTH_DROP_SCALE: {
            unsigned char for_chapter = (unsigned char)*command++;
            float scale = *(float *)command++;
            float chance = *(float *)command++;
            if (chapter == for_chapter || for_chapter == ANY_CHAPTER) {
                drops->health_scale = scale;
                drops->health_chance = chance;
            }
            break;
        }
        case KIND_SCRIPT_POINTS_DROP: {
            unsigned char for_chapter = (unsigned char)*command++;
            unsigned short amount = (unsigned short)*command++;
            float chance = *(float *)command++;
            if (chapter == for_chapter || for_chapter == ANY_CHAPTER) {
                drops->points = amount;
                drops->points_chance = chance;
            }
            break;
        }
        case KIND_SCRIPT_POINTS_DROP_SCALE: {
            unsigned char for_chapter = (unsigned char)*command++;
            float scale = *(float *)command++;
            float chance = *(float *)command++;
            if (chapter == for_chapter || for_chapter == ANY_CHAPTER) {
                drops->points_scale = scale;
                drops->points_chance = chance;
            }
            break;
        }
        case KIND_SCRIPT_MONEY_DROP: {
            unsigned char for_chapter = (unsigned char)*command++;
            unsigned short money = (unsigned short)*command++;
            float chance = *(float *)command++;
            if (chapter == for_chapter || for_chapter == ANY_CHAPTER) {
                info->money = money;
                drops->money_chance = chance;
            }
            break;
        }
        case KIND_SCRIPT_UNK_27A9: {
            char value = (char)*command++;
            unit->unk_27a9 = value;
            break;
        }
        case KIND_SCRIPT_SLOT_ITEM: {
            unsigned short slot_item = (unsigned short)*command++;
            if (next_slot < CHARACTER_SLOTS) {
                info->slot_items[next_slot] =
                    unit_kind_remap(UNIT_ITEM, slot_item);
                next_slot++;
                if (info - character_infos == 0) {
                    watched_changed[WATCHED_PLAYER_SLOT_ITEMS] = 1;
                }
            }
            break;
        }
        case KIND_SCRIPT_DROPS_REMOVED_AT_ONCE: {
            unsigned char value = (unsigned char)*command++;
            if (value < DROPS_MODES) {
                drops->removed_at_once = value;
            }
            break;
        }
        case KIND_SCRIPT_DROPS_FADE_MODE: {
            unsigned char value = (unsigned char)*command++;
            if (value < DROPS_MODES) {
                drops->fade_mode = value;
            }
            break;
        }
        }
    }
    info->health_max_total = 0;
    info->health_total = 0;
    int i = 0;
    do {
        if (info->health_max[i] != HEALTH_UNUSED) {
            info->health_max_total += info->health_max[i];
            info->health_total += info->health_max[i];
        }
        i++;
    } while (i < HEALTH_WORDS);
    // @hack spelling: split six flags across two identical player tests
    if (info - character_infos == 0) {
        watched_changed[WATCHED_PLAYER_HEALTH_MAX_TOTAL] = 1;
    }
    if (info - character_infos == 0) {
        watched_changed[WATCHED_PLAYER_HEALTH_TOTAL] = 1;
        watched_changed[WATCHED_PLAYER_HEALTH_MAX] = 1;
        watched_changed[WATCHED_PLAYER_HEALTH] = 1;
        watched_changed[WATCHED_PLAYER_POINTS_MAX] = 1;
        watched_changed[WATCHED_PLAYER_SLOT_ITEMS] = 1;
    }
}

// object child list or null
//
// @hack link: expand data_children_find here. unit_setup calls object_children
// out of line
int *object_children(unsigned char index, unsigned short kind)
{
    int *children = 0;
    if (units[index].family == UNIT_OBJECT) {
        char *file = (char *)DATA_FILE;
        DataHeader *header = data_header();
        int *entry = (int *)(file + header->children);
        int family = *entry++;
        int entry_kind = *entry++;
        int offset = *entry++;
        while (family != UNIT_NO_FAMILY) {
            if (family == UNIT_OBJECT && kind == entry_kind) {
                children = (int *)(file + offset);
                break;
            }
            family = *entry++;
            entry_kind = *entry++;
            offset = *entry++;
        }
    }
    return children;
}

// item child list or null
//
// @hack link: expand data_children_find here. unit_setup calls item_children
// out of line
int *item_children(unsigned char index, unsigned short kind)
{
    int *children = 0;
    if (units[index].family == UNIT_ITEM) {
        char *file = (char *)DATA_FILE;
        DataHeader *header = data_header();
        int *entry = (int *)(file + header->children);
        int family = *entry++;
        int entry_kind = *entry++;
        int offset = *entry++;
        while (family != UNIT_NO_FAMILY) {
            if (family == UNIT_ITEM && kind == entry_kind) {
                children = (int *)(file + offset);
                break;
            }
            family = *entry++;
            entry_kind = *entry++;
            offset = *entry++;
        }
    }
    return children;
}
