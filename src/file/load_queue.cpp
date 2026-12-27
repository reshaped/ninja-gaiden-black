#include <string.h>
#include "file/block.h"
#include "file/list.h"
#include "file/load.h"
#include "file/loaded.h"
#include "file/read.h"
#include "file/rows.h"
#include "map/map.h"
#include "scene/loads.h"
#include "scene/scene.h"
#include "system/task.h"

FileBlock unread_db1400[FILE_BLOCKS]; // emptied at the start, and never used

void load_queue_init(void);

static __forceinline void map_row_queue(MapFileRow *rows, unsigned int row,
                                        FileAddress start, FileAddress end)
{
    if (rows[row].files[0] != FILE_KEY_NONE) {
        file_list_add(&load_list, rows[row].files[0], 0);
    }
    if (rows[row].files[1] != FILE_KEY_NONE) {
        file_list_add(&load_list, rows[row].files[1], 0);
    }
    if (rows[row].files[2] != FILE_KEY_NONE) {
        file_list_add(&load_list, rows[row].files[2], 0);
    }
    if (rows[row].files[3] != FILE_KEY_NONE) {
        file_list_add(&load_list, rows[row].files[3], 0);
    }
    load_queue_reload_range(start, end);
}

static __forceinline void load_current_cancel(void)
{
    file_list_clear(&load_list);
    load_records_drop_begun();
    // also release blocks that an earlier request added with the same owner,
    // scene and unrecorded flag
    // @hack spelling: the loop tests load_current.active on every pass. the
    // test can move above the loop
    for (unsigned char i = 0; i < FILE_BLOCKS; i++) {
        FileBlock *block = &file_blocks[i];
        if (!load_current.active) {
            break;
        }
        if (block->used && load_current.owner == block->owner &&
            load_current.scene == block->scene &&
            load_current.unrecorded == block->unrecorded &&
            file_heap_low() <= block->start &&
            file_heap_high() >= block->start) {
            file_block_release(block);
        }
    }
    load_reset(&load_current);
    read_queue_cancel();
}

void load_queue_task(void)
{
    load_queue_init();
    for (;;) {
        task_leave(1);
        load_queue_run();
    }
}

void load_queue_init(void)
{
    load_queue.head = 0;
    load_queue.tail = 0;
    for (int i = 0; i < LOAD_REQUESTS; i++) {
        load_request_reset(&load_queue.requests[i]);
    }
    for (int i = 0; i < FILE_BLOCKS; i++) {
        file_block_release(&file_blocks[i]);
        file_block_reset(&unread_db1400[i]);
    }
    load_reset(&load_current);
    file_list_clear(&load_list);
    file_list_clear(&load_list_kept);
    row_choices_reset();
    file_blocks_sorted = 1; // an empty table is sorted
    load_records_reset();
}

int load_queue_abort(void)
{
    LoadRequest *request = load_queue.requests;

    load_queue.head = 0;
    load_queue.tail = 0;
    for (int i = 0; i < LOAD_REQUESTS; i++, request++) {
        load_request_reset(request);
    }
    load_current_cancel();
    return 1;
}

int load_queue_cancel_heap(void)
{
    bool head_dropped = false;
    int index = load_queue.head;

    for (unsigned char i = 0; i < LOAD_REQUESTS; i++) {
        if (load_queue.tail == index) {
            break;
        }
        // @bug logic: advancing before reading skips the head. a
        // LOAD_LIST_NEAR_OWNER there survives a later UNLOAD_LIST for that list
        index = (index + 1) % LOAD_REQUESTS;
        LoadRequest *request = &load_queue.requests[index];
        if (request->kind == LOAD_LIST_NEAR_OWNER) {
            int later_index = index;
            for (int j = 0; j < LOAD_REQUESTS; j++) {
                if (load_queue.tail == later_index) {
                    break;
                }
                later_index = (later_index + 1) % LOAD_REQUESTS;
                LoadRequest *later = &load_queue.requests[later_index];
                // @hack redundant: differs, a local nothing reads
                int differs;
                bool same_list =
                    later->kind == UNLOAD_LIST &&
                    (differs = memcmp(&request->files, &later->files,
                                      sizeof(FileList))) == 0;
                if (same_list) {
                    if (index == load_queue.head) {
                        head_dropped = true;
                    }
                    load_request_reset(&load_queue.requests[index]);
                    break;
                }
            }
        }
    }

    for (unsigned char i = 0; i < LOAD_REQUESTS; i++) {
        LoadRequest *request = &load_queue.requests[i];
        unsigned char kind = request->kind;
        if (kind == LOAD_LIST_NEAR_OWNER || kind == UNLOAD_LIST) {
            continue;
        }
        // requests through RELOAD_RANGE survive unless their range lies in the
        // heap. UNLOAD_FILE has no range and always survives
        if (kind < LOAD_LIST_LOWEST) {
            if (file_heap_low() > request->start ||
                file_heap_high() < request->start ||
                file_heap_low() >= request->end ||
                file_heap_high() < request->end) {
                continue;
            }
        }
        // @bug logic: a freed request retains its kind and range. without a
        // state check it can set head_dropped and call load_current_cancel
        // while idle
        if (load_queue.head == i) {
            head_dropped = true;
        }
        load_request_reset(request);
    }
    load_queue_compact();
    if (head_dropped) {
        load_current_cancel();
    }
    return 1;
}

int load_queue_file(unsigned short file, FileAddress start, FileAddress end)
{
    unsigned char tail = load_queue.tail;
    int result = 0;
    LoadRequest *request = &load_queue.requests[tail];

    if (request->state == LOAD_FREE) {
        load_request_reset(request);
        result = 1;
        request->state = LOAD_QUEUED;
        request->kind = LOAD_FILE;
        request->file = file;
        request->start = start;
        request->end = end;
        load_queue.tail = (tail + 1) % LOAD_REQUESTS;
    }
    return result;
}

int load_queue_list_at(FileAddress start, FileAddress end)
{
    unsigned char tail = load_queue.tail;
    int result = 0;
    LoadRequest *request = &load_queue.requests[tail];

    if (request->state == LOAD_FREE) {
        load_request_reset(request);
        result = 1;
        request->state = LOAD_QUEUED;
        request->kind = LOAD_LIST_AT;
        request->files = load_list;
        request->start = start;
        request->end = end;
        load_queue.tail = (tail + 1) % LOAD_REQUESTS;
    }
    return result;
}

int file_blocks_set_kept_in_range(FileAddress low, FileAddress high, char kept)
{
    FileBlock *block = file_blocks;

    for (int i = 0; i < FILE_BLOCKS; i++, block++) {
        if (block->used && low <= block->start && high >= block->end) {
            block->kept = kept;
        }
    }
    return 1;
}

int load_queue_unload_file(unsigned short file)
{
    unsigned char tail = load_queue.tail;
    int result = 0;
    LoadRequest *request = &load_queue.requests[tail];

    if (request->state == LOAD_FREE) {
        load_request_reset(request);
        result = 1;
        request->state = LOAD_QUEUED;
        request->kind = UNLOAD_FILE;
        request->file = file;
        load_queue.tail = (tail + 1) % LOAD_REQUESTS;
    }
    return result;
}

int load_queue_unload_range(FileAddress start, FileAddress end)
{
    unsigned char tail = load_queue.tail;
    int result = 0;
    LoadRequest *request = &load_queue.requests[tail];

    if (request->state == LOAD_FREE) {
        load_request_reset(request);
        result = 1;
        request->state = LOAD_QUEUED;
        request->kind = UNLOAD_RANGE;
        request->start = start;
        request->end = end;
        load_queue.tail = (tail + 1) % LOAD_REQUESTS;
    }
    return result;
}

int file_heap_release_all(void)
{
    for (int i = 0; i < FILE_BLOCKS; i++) {
        FileBlock *block = &file_blocks[i];
        if (file_heap_low() <= block->start &&
            file_heap_high() >= block->start) {
            file_block_release(block);
        }
    }
    return 1;
}

int load_queue_map_row(unsigned short map, FileAddress start, FileAddress end)
{
    MapFileRow *rows = map_row_table(ROW_TABLE_MAPS);
    unsigned int row = map;

    if (row < MAP_ROWS_FIXED) {
        map_row_queue(rows, row, start, end);
        return 1;
    }
    map -= MAP_ROWS_FIXED;
    rows = map_row_table(ROW_TABLE_MAPS_ADDED);
    if (map < map_rows_added()) {
        map_row_queue(rows, map, start, end);
        return 1;
    }
    return 0;
}

int load_queue_reload_range(FileAddress start, FileAddress end)
{
    unsigned char tail = load_queue.tail;
    int result = 0;
    LoadRequest *request = &load_queue.requests[tail];

    if (request->state == LOAD_FREE) {
        load_request_reset(request);
        result = 1;
        request->state = LOAD_QUEUED;
        request->kind = RELOAD_RANGE;
        request->files = load_list;
        request->start = start;
        request->end = end;
        load_queue.tail = (tail + 1) % LOAD_REQUESTS;
    }
    return result;
}

int load_queue_list(unsigned short map, unsigned short owner)
{
    unsigned char tail = load_queue.tail;
    int result = 0;
    LoadRequest *request = &load_queue.requests[tail];

    if (request->state == LOAD_FREE) {
        load_request_reset(request);
        result = 1;
        request->state = LOAD_QUEUED;
        request->kind = LOAD_LIST;
        request->map = map;
        request->owner = owner;
        request->files = load_list;
        load_queue.tail = (tail + 1) % LOAD_REQUESTS;
    }
    return result;
}

int load_queue_bound_list(unsigned short map, unsigned short owner)
{
    unsigned char tail = load_queue.tail;
    int result = 0;
    LoadRequest *request = &load_queue.requests[tail];

    if (request->state == LOAD_FREE) {
        load_request_reset(request);
        result = 1;
        request->state = LOAD_QUEUED;
        request->kind = LOAD_BOUND_LIST;
        request->map = map;
        request->owner = owner;
        request->files = load_list;
        load_queue.tail = (tail + 1) % LOAD_REQUESTS;
    }
    return result;
}

int file_blocks_keep_owner(unsigned short owner)
{
    for (int i = 0; i < FILE_BLOCKS; i++) {
        FileBlock *block = &file_blocks[i];
        if (block->used && block->owner != FILE_KEY_NONE &&
            owner == block->owner) {
            block->kept = 1;
        }
    }
    return 1;
}

int file_blocks_unkeep_owner(unsigned short owner)
{
    for (int i = 0; i < FILE_BLOCKS; i++) {
        FileBlock *block = &file_blocks[i];
        if (block->used && block->owner != FILE_KEY_NONE &&
            owner == block->owner) {
            block->kept = 0;
        }
    }
    return 1;
}

int load_queue_unload_owner(unsigned short owner)
{
    unsigned char tail = load_queue.tail;
    int result = 0;
    LoadRequest *request = &load_queue.requests[tail];

    if (request->state == LOAD_FREE) {
        load_request_reset(request);
        result = 1;
        request->state = LOAD_QUEUED;
        request->kind = UNLOAD_OWNER;
        request->owner = owner;
        load_queue.tail = (tail + 1) % LOAD_REQUESTS;
    }
    return result;
}

int load_queue_list_near_owner(unsigned short map, unsigned short owner)
{
    unsigned char tail = load_queue.tail;
    int result = 0;
    LoadRequest *request = &load_queue.requests[tail];

    if (request->state == LOAD_FREE) {
        load_request_reset(request);
        result = 1;
        request->state = LOAD_QUEUED;
        request->kind = LOAD_LIST_NEAR_OWNER;
        request->map = map;
        request->owner = owner;
        request->files = load_list;
        load_queue.tail = (tail + 1) % LOAD_REQUESTS;
    }
    return result;
}

int file_blocks_keep_listed(unsigned short owner)
{
    for (int i = 0; i < load_list.count; i++) {
        unsigned short file = load_list.files[i];
        unsigned char j;
        for (j = 0; j < FILE_BLOCKS; j++) {
            FileBlock *block = &file_blocks[j];
            if (owner != FILE_KEY_ANY && owner != block->owner) {
                continue;
            }
            if (block->scene != FILE_KEY_NONE) {
                continue;
            }
            if (file != FILE_KEY_ANY && file != block->file) {
                continue;
            }
            if (block->used) {
                break;
            }
        }
        // @bug memory: a miss reads beyond file_blocks
        if (file_blocks[j].unrecorded && j != FILE_BLOCK_NONE) {
            file_blocks[j].kept = 1;
        }
    }
    return 1;
}

int file_blocks_unkeep_listed(unsigned short owner)
{
    for (int i = 0; i < load_list.count; i++) {
        unsigned short file = load_list.files[i];
        unsigned char j;
        for (j = 0; j < FILE_BLOCKS; j++) {
            FileBlock *block = &file_blocks[j];
            if (!block->kept) {
                continue;
            }
            if (owner != FILE_KEY_ANY && owner != block->owner) {
                continue;
            }
            if (block->scene != FILE_KEY_NONE) {
                continue;
            }
            if (file != FILE_KEY_ANY && file != block->file) {
                continue;
            }
            if (block->used) {
                break;
            }
        }
        // @bug memory: as in file_blocks_keep_listed
        if (file_blocks[j].unrecorded && j != FILE_BLOCK_NONE) {
            file_blocks[j].kept = 0;
        }
    }
    return 1;
}

int load_queue_unload_list(unsigned short owner)
{
    unsigned char tail = load_queue.tail;
    int result = 0;
    LoadRequest *request = &load_queue.requests[tail];

    if (request->state == LOAD_FREE) {
        load_request_reset(request);
        result = 1;
        request->state = LOAD_QUEUED;
        request->kind = UNLOAD_LIST;
        request->owner = owner;
        request->files = load_list;
        load_queue.tail = (tail + 1) % LOAD_REQUESTS;
    }
    return result;
}

int load_queue_list_near_owner_here(unsigned short owner)
{
    unsigned char tail = load_queue.tail;
    int result = 0;
    LoadRequest *request = &load_queue.requests[tail];

    if (request->state == LOAD_FREE) {
        load_request_reset(request);
        result = 1;
        request->state = LOAD_QUEUED;
        request->kind = LOAD_LIST_NEAR_OWNER;
        request->map = map_current;
        request->scene = scene_current;
        request->owner = owner;
        request->files = load_list;
        load_queue.tail = (tail + 1) % LOAD_REQUESTS;
    }
    return result;
}

int file_blocks_keep_listed_here(unsigned short owner)
{
    for (int i = 0; i < load_list.count; i++) {
        unsigned short file = load_list.files[i];
        unsigned char j;
        for (j = 0; j < FILE_BLOCKS; j++) {
            FileBlock *block = &file_blocks[j];
            if (owner != FILE_KEY_ANY && owner != block->owner) {
                continue;
            }
            if (scene_current != FILE_KEY_ANY &&
                scene_current != block->scene) {
                continue;
            }
            if (file != FILE_KEY_ANY && file != block->file) {
                continue;
            }
            if (block->used) {
                break;
            }
        }
        if (j != FILE_BLOCK_NONE) {
            file_blocks[j].kept = 1;
        }
    }
    return 1;
}

int file_blocks_unkeep_listed_here(unsigned short owner)
{
    for (int i = 0; i < load_list.count; i++) {
        unsigned short file = load_list.files[i];
        unsigned char j;
        for (j = 0; j < FILE_BLOCKS; j++) {
            FileBlock *block = &file_blocks[j];
            if (!block->kept) {
                continue;
            }
            if (owner != FILE_KEY_ANY && owner != block->owner) {
                continue;
            }
            if (scene_current != FILE_KEY_ANY &&
                scene_current != block->scene) {
                continue;
            }
            if (file != FILE_KEY_ANY && file != block->file) {
                continue;
            }
            if (block->used) {
                break;
            }
        }
        if (j != FILE_BLOCK_NONE) {
            file_blocks[j].kept = 0;
        }
    }
    return 1;
}

int load_queue_unload_list_here(unsigned short owner)
{
    unsigned char tail = load_queue.tail;
    int result = 0;
    LoadRequest *request = &load_queue.requests[tail];

    if (request->state == LOAD_FREE) {
        load_request_reset(request);
        result = 1;
        request->state = LOAD_QUEUED;
        request->kind = UNLOAD_LIST;
        request->scene = scene_current;
        request->owner = owner;
        request->files = load_list;
        load_queue.tail = (tail + 1) % LOAD_REQUESTS;
    }
    return result;
}

int load_queue_kept_list(unsigned short scene, unsigned short map,
                         unsigned short owner)
{
    unsigned char tail = load_queue.tail;
    int result = 0;
    LoadRequest *request = &load_queue.requests[tail];

    if (request->state == LOAD_FREE) {
        load_request_reset(request);
        result = 1;
        request->state = LOAD_QUEUED;
        request->kind = LOAD_KEPT_LIST;
        request->map = map;
        request->scene = scene;
        request->owner = owner;
        request->files = load_list;
        load_queue.tail = (tail + 1) % LOAD_REQUESTS;
    }
    return result;
}

int load_queue_kept_bound_list(unsigned short scene, unsigned short map,
                               unsigned short owner)
{
    unsigned char tail = load_queue.tail;
    int result = 0;
    LoadRequest *request = &load_queue.requests[tail];

    if (request->state == LOAD_FREE) {
        load_request_reset(request);
        result = 1;
        request->state = LOAD_QUEUED;
        request->kind = LOAD_KEPT_BOUND_LIST;
        request->scene = scene;
        request->map = map;
        request->owner = owner;
        request->files = load_list;
        load_queue.tail = (tail + 1) % LOAD_REQUESTS;
    }
    return result;
}

int load_queue_unload_scene(unsigned short scene)
{
    unsigned char tail = load_queue.tail;
    int result = 0;
    LoadRequest *request = &load_queue.requests[tail];

    if (request->state == LOAD_FREE) {
        load_request_reset(request);
        result = 1;
        request->state = LOAD_QUEUED;
        request->kind = UNLOAD_SCENE;
        request->scene = scene;
        load_queue.tail = (tail + 1) % LOAD_REQUESTS;
    }
    return result;
}

int load_queue_reserve(int size, unsigned short map, unsigned short owner)
{
    unsigned char tail = load_queue.tail;
    int result = 0;
    LoadRequest *request = &load_queue.requests[tail];

    if (request->state == LOAD_FREE) {
        load_request_reset(request);
        result = 1;
        request->state = LOAD_QUEUED;
        request->kind = LOAD_RESERVE;
        request->map = map;
        request->owner = owner;
        request->files.tail = size;
        load_queue.tail = (tail + 1) % LOAD_REQUESTS;
    }
    return result;
}

void load_list_add_stage_row(unsigned short stage, int trail)
{
    file_list_add_stage_row(&load_list, stage, ROW_CHOSEN, trail);
}

void load_list_add_stage_row_at(unsigned short stage, int trail,
                                unsigned char row)
{
    file_list_add_stage_row(&load_list, stage, row, trail);
}

void load_list_add(unsigned short file)
{
    if (file != FILE_KEY_NONE) {
        file_list_add(&load_list, file, 0);
    }
}

bool load_queue_busy(void)
{
    bool busy = false;

    for (int i = 0; i < LOAD_REQUESTS; i++) {
        if (load_queue.requests[i].state != LOAD_FREE) {
            busy = true;
            break;
        }
    }
    return busy;
}
