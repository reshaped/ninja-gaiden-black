#ifdef NGB_ARM64
#include <stdio.h>
#include <stdlib.h>
#include "system/task.h"
#endif
#include "file/block.h"
#include "file/directory.h"
#include "file/list.h"
#include "file/load.h"
#include "file/read.h"
#include "file/rows.h"
#include "map/data.h"
#include "unit/unit.h"

FileAddress file_of_kind_address(unsigned char kind, FileAddress low,
                                 FileAddress high)
{
    file_blocks_sort();
    for (int i = 0; i < FILE_BLOCKS; i++) {
        FileBlock *block = &file_blocks[i];
        if (!block->used) {
            break;
        }
        if (low && low > block->start) {
            continue;
        }
        if (high && high < block->end) {
            continue;
        }
        // @bug memory: a block with no file sends index -1 to file_kind. a
        // stray byte before the directory entries can pass the kind test
        if (kind == FILE_KIND_ANY || file_kind(block->file) == kind) {
            return block->start;
        }
    }
    return 0;
}

FileAddress file_address(unsigned short file, FileAddress low, FileAddress high)
{
    FileAddress start = 0;
    file_blocks_sort();
    for (int i = 0; i < FILE_BLOCKS; i++) {
        FileBlock *block = &file_blocks[i];
        if (!block->used) {
            break;
        }
        if (low && low > block->start) {
            continue;
        }
        if (high && high < block->end) {
            continue;
        }
        if (block->file == file) {
            start = block->start;
            break;
        }
    }
    return start;
}

void file_list_add_kind_row(FileList *list, unsigned char family,
                            unsigned short kind, unsigned char row)
{
    if (row == ROW_CHOSEN) {
        row = kind_row_choice(family, kind);
    }
    FileRow *found = kind_row(row, family, kind);
    if (!found) {
        return;
    }
    unsigned short file = row_file_resolve(
        family, kind, found->files[UNIT_ROW_FILE], UNIT_ROW_FILE);
    if (file != FILE_KEY_NONE) {
        file_list_add(list, file, 0);
    }
    file = row_file_resolve(family, kind, found->files[UNIT_ROW_MODEL],
                            UNIT_ROW_MODEL);
    if (file != FILE_KEY_NONE) {
        file_list_add(list, file, 0);
    }
    file = row_file_resolve(family, kind, found->files[UNIT_ROW_SECOND_MODEL],
                            UNIT_ROW_SECOND_MODEL);
    if (file != FILE_KEY_NONE) {
        file_list_add(list, file, 0);
    }
    file = row_file_resolve(family, kind, found->files[UNIT_ROW_MOTION_FILE],
                            UNIT_ROW_MOTION_FILE);
    if (file != FILE_KEY_NONE) {
        file_list_add(list, file, 0);
    }
    file = row_file_resolve(family, kind, found->files[UNIT_ROW_SOUND_BANK],
                            UNIT_ROW_SOUND_BANK);
    if (file != FILE_KEY_NONE) {
        file_list_add(list, file, 0);
    }
}

void file_list_add_stage_row(FileList *list, unsigned short stage,
                             unsigned char row, int trail)
{
    FileRow *found;
    if (row == ROW_CHOSEN) {
        found = stage_row(stage);
    } else {
        found = stage_row_at(row, stage);
    }
    if (!found) {
        return;
    }
    if (found->files[STAGE_ROW_PACK] != FILE_KEY_NONE) {
        file_list_add(list, found->files[STAGE_ROW_PACK], 0);
    }
    if (found->files[STAGE_ROW_MODEL] != FILE_KEY_NONE) {
        file_list_add(list, found->files[STAGE_ROW_MODEL], trail);
    }
    if (found->files[STAGE_ROW_SECOND_MODEL] != FILE_KEY_NONE) {
        file_list_add(list, found->files[STAGE_ROW_SECOND_MODEL], 0);
    }
    if (found->files[3] != FILE_KEY_NONE) {
        file_list_add(list, found->files[3], 0);
    }
    if (found->files[STAGE_ROW_SOUND_BANK] != FILE_KEY_NONE) {
        file_list_add(list, found->files[STAGE_ROW_SOUND_BANK], 0);
    }
}

void file_block_release(FileBlock *block)
{
    if (block->used) {
        file_block_unload(block);
        if (!block->unrecorded) {
            // trailing blocks and list tails count as reserves here, so they
            // also release reserve records with the same keys
            load_record_release(block->bound_map, block->scene, block->owner,
                                block->file == FILE_KEY_NONE);
        }
    }
    file_block_reset(block);
    file_blocks_sorted = 0;
}

int file_block_size(short file)
{
    FileEntry *entry = &loaded_directory->directory->files[file];
    int size = (entry->size + FILE_BLOCK_ALIGN - 1) & ~(FILE_BLOCK_ALIGN - 1);
    if (entry->kind == FILE_MODEL) {
        size = (size + FILE_PAGE_ALIGN - 1) & ~(FILE_PAGE_ALIGN - 1);
    }
    return size;
}

void file_list_reverse(FileList *list)
{
    for (int i = 0; i < list->count / 2; i++) {
        int last = list->count - 1 - i;
        unsigned short file = list->files[i];
        int trail = list->trails[i];
        list->files[i] = list->files[last];
        list->trails[i] = list->trails[last];
        list->files[last] = file;
        list->trails[last] = trail;
    }
}

void file_list_read(FileList *list, FileAddress start)
{
#ifdef NGB_ARM64
    if (list->count && start == FILE_HEAP_NO_ROOM) {
        fprintf(stderr,
                "file_list_read task %d owner %u map %u scene %u file %u: "
                "no heap address for %d bytes\n",
                task_current, load_current.owner, load_current.map,
                load_current.scene, list->files[list->count - 1],
                file_list_size(list));
        abort();
    }
#endif
    FileAddress at = start;
    for (int i = list->count - 1; i >= 0; i--) {
        int trail = list->trails[i];
        unsigned short file = list->files[i];
        int size = file_block_size(file);
        // @bug logic: ignore read_queue_add failure. a full queue leaves the
        // file unread but the request still relocates and registers its block
        read_queue_add((void *)at, file);
        at += ((trail + FILE_PAGE_ALIGN - 1) & ~(FILE_PAGE_ALIGN - 1)) + size;
    }
}

unsigned short row_file_resolve(unsigned char family, unsigned short kind,
                                unsigned short file, unsigned char column)
{
    unsigned short resolved = FILE_KEY_NONE;
    unsigned short found;
    switch (file) {
    case ROW_FILE_PLAYER_SET_LIST_0:
        resolved = data_player_set_file(0);
        break;
    case ROW_FILE_PLAYER_SET_LIST_1:
        resolved = data_player_set_file(1);
        break;
    case ROW_FILE_ITEM_LEVEL:
        // @hack redundant: here and in the next case, found is tested against
        // FILE_KEY_NONE before it is stored. resolved already holds
        // FILE_KEY_NONE, so an unconditional store gives the same value
        if (family == UNIT_ITEM) {
            found = data_item_level_file(kind);
            if (found != FILE_KEY_NONE) {
                resolved = found;
            }
        }
        break;
    case ROW_FILE_OVERRIDE:
        found = row_file_override(family, kind, column);
        if (found != FILE_KEY_NONE) {
            resolved = found;
        }
        break;
    default:
        resolved = file;
        break;
    }
    return resolved;
}
