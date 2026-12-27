#include "file/pointer_word.h"
#include "event/template.h"
#include "file/block.h"
#include "file/list.h"
#include "file/load.h"
#include "file/loaded.h"
#include "file/pack.h"
#include "game/data_file.h"
#include "game/world.h"
#include "item/table.h"
#include "map/data.h"
#include "map/file.h"
#include "map/link.h"
#include "map/load_list.h"
#include "map/placement.h"
#include "model/model.h"
#include "stage/dispatch.h"
#include "stage/piece.h"
#include "stage/stage.h"
#include "unit/kinds.h"
#include "unit/lookup.h"
#include "unit/unit.h"

// the row a kind keeps for wanted_file_rows_apply
struct KeptRow {
    unsigned short kind;
    unsigned char family; // UNIT_NO_FAMILY after the last entry
    unsigned char row;
};
// skip this unit kind when loading files for the specified stage
struct SkippedFile {
    unsigned short kind;
    unsigned short stage;
    unsigned char family;
    char pad_5;
};

// add only the kinds listed for this stage in MAP_PACK_STAGE_FAMILIES. skip
// their dependencies
void load_list_add_stage_kinds(unsigned short stage);
bool skipped_file_has(SkippedFile *entries, unsigned char family,
                      unsigned short kind, unsigned short stage);
// add a kind to list, unless the list has it or is full. either way, add all it
// leads to: the items a character's script gives it, but for ITEM_EX_SYURI, and
// its children
void wanted_file_add(WantedFile *list, unsigned char family,
                     unsigned short kind, unsigned short stage);

SkippedFile skipped_files[WANTED_FILES];

KeptRow kept_rows[WANTED_FILES];

void player_item_files_reload(unsigned short *items)
{
    // the slots whose items have files of their own
    int slots[] = {0, 1, 2, CHARACTER_SLOTS - 1};
    for (unsigned int i = 0; i < sizeof slots / sizeof *slots; i++) {
        int slot = slots[i];
        if (items[slot] == ITEM_NONE) {
            continue;
        }
        unsigned char span =
            slot <= SLOT_ITEM_OWN_SPAN_LAST ? slot : SLOT_ITEM_SHARED_SPAN;
        FileAddress low =
            (FileAddress)loaded_files[LOADED_SLOT_ITEM_FILES + span].data;
        FileAddress high =
            (FileAddress)loaded_files[LOADED_SLOT_ITEM_FILES + 1 + span].data;
        file_blocks_set_kept_in_range(low, high, 0);
        load_queue_unload_range(low, high);
        // @hack redundant: the earlier check already skips ITEM_NONE
        if (items[slot] == ITEM_NONE) {
            continue;
        }
        file_list_clear(&load_list);
        load_list_add_item(items[slot]);
        load_list_add_item_motion(items[slot]);
        load_queue_list_at(low, high);
    }
}

void load_list_add_item(unsigned short item)
{
    unsigned short carried[2];
    file_list_add_kind_row(&load_list, UNIT_ITEM, item, ROW_CHOSEN);
    int count = item_list_first_two(item, carried);
    for (int i = 0; i < count; i++) {
        load_list_add_item(carried[i]);
    }
}

void load_list_add_linked(unsigned char family, unsigned short kind)
{
    if (family == UNIT_NO_FAMILY) {
        return;
    }
    file_list_add_kind_row(&load_list, family, kind, ROW_CHOSEN);
    if (family == UNIT_CHARACTER) {
        int *script = data_kind_script(kind);
        while (*script != KIND_SCRIPT_END) {
            int command = *script++;
            if (command == KIND_SCRIPT_SLOT_ITEM) {
                unsigned short listed_item = (unsigned short)*script++;
                unsigned short item = unit_kind_remap(UNIT_ITEM, listed_item);
                if (item != ITEM_EX_SYURI) {
                    file_list_add_kind_row(&load_list, UNIT_ITEM, item,
                                           ROW_CHOSEN);
                }
            }
        }
    }
    int *entry = data_children_find(family, kind);
    if (entry) {
        int *child = entry + 1;
        unsigned char child_family = (unsigned char)entry[0];
        unsigned short child_kind = *(unsigned short *)child;
        child += CHILD_WORDS - 1;
        while (child_family != UNIT_NO_FAMILY) {
            load_list_add_linked(child_family, child_kind);
            child_family = (unsigned char)*child++;
            child_kind = *(unsigned short *)child;
            child += CHILD_WORDS - 1;
        }
    }
}

// @hack link: event_offsets is unused. removing it would lose the stack slot
// that callers of stage_files_queue and stage_files_queue_bound push for
// that argument
void load_list_add_placements(const unsigned int *space, unsigned short stage,
                              int reserve, const unsigned int *placements,
                              const unsigned int *event_offsets)
{
    int size = stage_row_size_in_space(space, stage);
    file_list_add_stage_row(&load_list, stage, ROW_CHOSEN, size);
    // @hack type: start_test is an int, not an unsigned int, with the chapter
    // codes cast to match
    int start_test = *placements;
    const unsigned int *placement =
        placements + PLACEMENT_HEAD_WORDS + PLACEMENT_TAIL_WORDS;
    if (start_test >= (int)PLACEMENT_IN_CHAPTER &&
        start_test <= (int)PLACEMENT_TO_CHAPTER) {
        placement++;
    }
    while (*placement != PLACEMENT_TEST_END) {
        int test = *placement++;
        unsigned short placement_stage = (unsigned short)*placement++;
        placement += PLACEMENT_BOX_WORDS;
        // @hack type: commands keeps the offset in a pointer, but an int
        // can hold it
        unsigned int *commands = WORD_AS_POINTER(unsigned int *, *placement++);
        bool wanted = true;
        // @bug logic: the chapter word follows stage, but this reads it
        // after commands. the final box float becomes the command offset and
        // the actual offset becomes the chapter. most offsets pass only
        // PLACEMENT_TO_CHAPTER. a nonzero float bit pattern then sends the
        // command reader that many bytes past map_file_base
        switch (test) {
        case PLACEMENT_IN_CHAPTER: {
            int chapter_word = *placement++;
            if (chapter_word != chapter) {
                wanted = false;
            }
            break;
        }
        case PLACEMENT_FROM_CHAPTER: {
            int chapter_word = *placement++;
            if (chapter_word > chapter) {
                wanted = false;
            }
            break;
        }
        case PLACEMENT_TO_CHAPTER: {
            int chapter_word = *placement++;
            if (chapter_word < chapter) {
                wanted = false;
            }
            break;
        }
        }
        if (!wanted) {
            continue;
        }
        if (placement_stage != stage || !commands) {
            continue;
        }
        commands = (unsigned int *)((char *)commands + map_file_base());
        while (*commands != PLACEMENT_END) {
            unsigned char family = UNIT_NO_FAMILY;
            unsigned short kind = 0;
            unsigned char row = ROW_CHOSEN;
            switch (*commands++) {
            case PLACEMENT_UNIT:
                family = (unsigned char)*commands++;
                kind = (unsigned short)*commands++;
                break;
            case PLACEMENT_KIND_ROW:
                family = (unsigned char)*commands++;
                kind = (unsigned short)*commands++;
                row = (unsigned char)*commands++;
                break;
            case PLACEMENT_LEFT_ITEM:
                family = UNIT_ITEM;
                kind = (unsigned short)*commands++;
                break;
            case PLACEMENT_SLOT_ITEM: {
                commands++;
                unsigned short listed_item = (unsigned short)*commands++;
                unsigned short item = unit_kind_remap(UNIT_ITEM, listed_item);
                if (item < ITEM_NONE) {
                    family = UNIT_ITEM;
                    kind = item;
                }
                break;
            }
            // @hack redundant: a PLACEMENT_END case the loop's test excludes
            case PLACEMENT_END:
                commands--;
                break;
            }
            // @bug logic: skipped_files stays zeroed. every entry matches
            // CHAR_RYU on STG_TEST, so only that combination is skipped
            if (!skipped_file_has(skipped_files, family, kind, stage)) {
                if (family != UNIT_NO_FAMILY) {
                    wanted_file_add(wanted_files, family, kind, stage);
                }
                if (row != ROW_CHOSEN) {
                    kept_row_add(family, kind, row);
                }
            }
            if (*commands == PLACEMENT_PLACE) {
                wanted_file_rows_apply();
                load_list_add_wanted();
                wanted_files_clear();
            }
        }
    }
    load_list_add_stage_kinds(stage);
    if (reserve) {
        load_list.room = reserve;
    }
}

void load_list_add_wanted(void)
{
    for (int i = 0; i < WANTED_FILES; i++) {
        if (wanted_files[i].family == UNIT_NO_FAMILY) {
            break;
        }
        if (!(template_family_mask & (1 << wanted_files[i].family))) {
            file_list_add_kind_row(&load_list, wanted_files[i].family,
                                   wanted_files[i].kind, wanted_files[i].row);
        }
    }
}

void load_list_add_item_motion(unsigned short item)
{
    unsigned short file = data_item_motion_file(item);
    if (file != FILE_KEY_NONE) {
        file_list_add(&load_list, file, 0);
    }
}

void load_list_add_kinds(const unsigned int *list, unsigned short stage)
{
    if (!list) {
        return;
    }
    for (;;) {
        unsigned char family = (unsigned char)*list++;
        unsigned short kind = (unsigned short)*list++;
        unsigned char row = (unsigned char)*list++;
        if (family == UNIT_NO_FAMILY) {
            break;
        }
        if (template_family_mask & (1 << family)) {
            continue;
        }
        // @hack redundant: UNIT_NO_FAMILY already ends the loop
        if (family != UNIT_NO_FAMILY) {
            wanted_file_add(wanted_files, family, kind, stage);
        }
        if (row != ROW_CHOSEN) {
            kept_row_add(family, kind, row);
        }
    }
    wanted_file_rows_apply();
    load_list_add_wanted();
    wanted_files_clear();
}

// the entry of the map file's pack that pairs stages with kinds: a stage and
// the offset of its list from the first pair, until STAGE_PAIRS_END. a list is
// a family, a kind and a row, a short each, until UNIT_NO_FAMILY
#define MAP_PACK_STAGE_FAMILIES 2
#define STAGE_PAIRS_END 0xffff

void load_list_add_stage_kinds(unsigned short stage)
{
    int *pairs =
        (int *)pack_child_at((Pack *)map_file, MAP_PACK_STAGE_FAMILIES);
    int *pair = pairs;
    unsigned int pair_stage = *pair++;
    int offset = *pair++;
    while (pair_stage < STAGE_PAIRS_END) {
        if (pair_stage == stage) {
            unsigned short *entry = (unsigned short *)((char *)pairs + offset);
            // @hack redundant: a null test of the list, which can't be null
            if (!entry) {
                return;
            }
            for (;;) {
                unsigned char family = (unsigned char)*entry++;
                unsigned short kind = *entry++;
                unsigned char row = (unsigned char)*entry++;
                // @hack redundant: unit_kind_remap also runs on the end entry's
                // kind. the call could follow the family == UNIT_NO_FAMILY test
                unsigned short remapped = unit_kind_remap(family, kind);
                if (family == UNIT_NO_FAMILY) {
                    break;
                }
                if (!(template_family_mask & (1 << family))) {
                    file_list_add_kind_row(&load_list, family, remapped, row);
                }
            }
            return;
        }
        pair_stage = *pair++;
        offset = *pair++;
    }
}

void stage_pieces_hide(unsigned short id)
{
    Stage *stage = &stages[stage_find(id)];
    // @bug arithmetic: i is an unsigned char, and wraps before it reaches
    // STAGE_PIECES. for a stage of that many pieces the loop never ends
    for (unsigned char i = 0; i < stage->count; i++) {
        StagePiece *piece = &stage->pieces[i];
        piece->used = 0;
        if (piece->node) {
            model_node_remove(stage->model, piece->node);
            piece->node = 0;
        }
    }
}

unsigned short space_pieces_count(const unsigned int *space,
                                  unsigned short stage)
{
    unsigned short count = 0;
    int i = 0;
    while (space[i] != SPACE_COMMAND_END) {
        // @hack type: command is int rather than unsigned int
        int command = space[i];
        i++;
        switch (command) {
        case SPACE_COMMAND_PIECE:
        case SPACE_COMMAND_ROOM_STAND_IN_PIECE:
        case SPACE_COMMAND_KEPT_PIECE: {
            unsigned short piece_stage = (unsigned short)space[i];
            i++;
            if (piece_stage == stage) {
                count++;
            }
            break;
        }
        // @hack redundant: a SPACE_COMMAND_END case the loop's test excludes
        case SPACE_COMMAND_END:
            i--;
            break;
        }
    }
    return count;
}

void stage_unload(Stage *stage)
{
    stage_dispatch_end(stage, stage->id);
    if (stage->model) {
        model_release(stage->model);
        stage->model = 0;
    }
    if (stage->second_model) {
        model_release(stage->second_model);
        stage->second_model = 0;
    }
    stage_clear(stage);
}

unsigned char space_kept_stages_collect(const unsigned int *space,
                                        unsigned short *kept,
                                        unsigned char most)
{
    unsigned char count = 0;
    int i = 0;
    while (space[i] != SPACE_COMMAND_END) {
        unsigned int command = space[i];
        i++;
        if (command == SPACE_COMMAND_KEPT_PIECE) {
            unsigned short stage = (unsigned short)space[i];
            i++;
            bool found = false;
            for (unsigned char j = 0; j < count; j++) {
                if (kept[j] == stage) {
                    found = true;
                    break;
                }
            }
            if (!found) {
                kept[count++] = stage;
            }
        }
        if (count >= most) {
            break;
        }
    }
    return count;
}

int stage_reserve_find(unsigned short stage, const unsigned int *list)
{
    int result = 0;
    while (*list != RESERVES_END) {
        unsigned short listed_stage = (unsigned short)*list++;
        int reserve = *list++;
        if (stage == listed_stage) {
            result = reserve;
            break;
        }
    }
    return result;
}

void stage_piece_use(Stage *stage, unsigned char index, bool used)
{
    StagePiece *piece = &stage->pieces[index];
    if (used) {
        piece->used = 1;
        if (!piece->node) {
            piece->node = model_node_add(stage->model, piece->mesh);
        }
    } else {
        piece->used = 0;
        if (piece->node) {
            model_node_remove(stage->model, piece->node);
            piece->node = 0;
        }
    }
}

void wanted_files_clear(void)
{
    for (int i = 0; i < WANTED_FILES; i++) {
        wanted_files[i].family = UNIT_NO_FAMILY;
        kept_rows[i].family = UNIT_NO_FAMILY;
    }
}

bool skipped_file_has(SkippedFile *entries, unsigned char family,
                      unsigned short kind, unsigned short stage)
{
    int i;
    for (i = 0; i < WANTED_FILES; i++) {
        if (family == entries[i].family && kind == entries[i].kind &&
            stage == entries[i].stage) {
            break;
        }
    }
    if (i < WANTED_FILES) {
        return true;
    }
    return false;
}

void wanted_file_add(WantedFile *list, unsigned char family,
                     unsigned short kind, unsigned short stage)
{
    for (int i = 0; i < WANTED_FILES; i++) {
        if (list[i].family == UNIT_NO_FAMILY) {
            WantedFile *free_file = &list[i];
            free_file->family = family;
            free_file->kind = kind;
            free_file->row = ROW_CHOSEN;
            free_file->stage = stage;
            break;
        }
        if (family == list[i].family && kind == list[i].kind) {
            break;
        }
    }
    if (family == UNIT_CHARACTER) {
        int *script = data_kind_script(kind);
        while (*script != KIND_SCRIPT_END) {
            int command = *script++;
            if (command == KIND_SCRIPT_SLOT_ITEM) {
                unsigned short listed_item = (unsigned short)*script++;
                unsigned short item = unit_kind_remap(UNIT_ITEM, listed_item);
                if (item != ITEM_EX_SYURI) {
                    wanted_file_add(list, UNIT_ITEM, item, stage);
                }
            }
        }
    }
    int *entry = data_children_find(family, kind);
    if (entry) {
        int *child = entry + 1;
        unsigned char child_family = (unsigned char)entry[0];
        unsigned short child_kind = *(unsigned short *)child;
        child += CHILD_WORDS - 1;
        while (child_family != UNIT_NO_FAMILY) {
            wanted_file_add(list, child_family, child_kind, stage);
            child_family = (unsigned char)*child++;
            child_kind = *(unsigned short *)child;
            child += CHILD_WORDS - 1;
        }
    }
}

void kept_row_add(unsigned char family, unsigned short kind, unsigned char row)
{
    for (int i = 0; i < WANTED_FILES; i++) {
        if (kept_rows[i].family == UNIT_NO_FAMILY) {
            kept_rows[i].family = family;
            kept_rows[i].kind = kind;
            kept_rows[i].row = row;
            break;
        }
        if (family == kept_rows[i].family && kind == kept_rows[i].kind) {
            break;
        }
    }
}

void wanted_file_rows_apply(void)
{
    for (int i = 0; i < WANTED_FILES; i++) {
        if (wanted_files[i].family == UNIT_NO_FAMILY) {
            break;
        }
        for (int j = 0; j < WANTED_FILES; j++) {
            if (kept_rows[j].family == UNIT_NO_FAMILY) {
                break;
            }
            if (wanted_files[i].family == kept_rows[j].family &&
                wanted_files[i].kind == kept_rows[j].kind) {
                wanted_files[i].row = kept_rows[j].row;
            }
        }
    }
}
