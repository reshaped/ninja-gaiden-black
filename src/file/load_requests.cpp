// each turn of the load task dispatches the first queued request by kind

#include "file/pointer_word.h"
#include "file/block.h"
#include "file/directory.h"
#include "file/list.h"
#include "file/load.h"
#include "file/read.h"

#define ROUND_UP(size, align) (((size) + (align) - 1) & ~((align) - 1))

// advance one request. completion sets LOAD_FREE but leaves the kind, keys,
// range and partially consumed list in place
typedef void (*LoadRequestHandler)(LoadRequest *request);

void load_none_request_run(LoadRequest *request);
void load_file_request_run(LoadRequest *request);
void load_list_at_request_run(LoadRequest *request);
void unload_file_request_run(LoadRequest *request);
void unload_range_request_run(LoadRequest *request);
void reload_range_request_run(LoadRequest *request);
void load_list_lowest_request_run(LoadRequest *request);
void load_list_request_run(LoadRequest *request);
void load_bound_list_request_run(LoadRequest *request);
void load_file_placed_request_run(LoadRequest *request);
void unload_owner_request_run(LoadRequest *request);
void load_list_near_owner_request_run(LoadRequest *request);
void unload_list_request_run(LoadRequest *request);
void load_kept_list_request_run(LoadRequest *request);
void load_kept_bound_list_request_run(LoadRequest *request);
void unload_scene_request_run(LoadRequest *request);
void load_reserve_request_run(LoadRequest *request);

static inline void load_begin(Load *load, const LoadRequest *request)
{
    load_reset(load);
    load->active = 1;
    load->kind = request->kind;
}

LoadRequestHandler load_request_handlers[LOAD_REQUEST_KINDS] = {
    load_none_request_run,
    load_file_request_run,
    load_list_at_request_run,
    unload_file_request_run,
    unload_range_request_run,
    reload_range_request_run,
    load_list_lowest_request_run,
    load_list_request_run,
    load_bound_list_request_run,
    load_file_placed_request_run,
    unload_owner_request_run,
    load_list_near_owner_request_run,
    unload_list_request_run,
    load_kept_list_request_run,
    load_kept_bound_list_request_run,
    unload_scene_request_run,
    load_reserve_request_run,
};

void load_queue_run(void)
{
    LoadRequest *request = &load_queue.requests[load_queue.head];
    if (request->state == LOAD_FREE) {
        for (int i = 0; i < LOAD_REQUESTS; i++) {
            if (load_queue.tail == load_queue.head) {
                break;
            }
            load_queue.head++;
            load_queue.head %= LOAD_REQUESTS;
            if (load_queue.requests[load_queue.head].state != LOAD_FREE) {
                break;
            }
        }
        request = &load_queue.requests[load_queue.head];
    }
    if (request->state == LOAD_FREE) {
        return;
    }
    load_request_handlers[request->kind](request);
    if (request->state == LOAD_FREE) {
        for (int i = 0; i < LOAD_REQUESTS; i++) {
            load_queue.head++;
            load_queue.head %= LOAD_REQUESTS;
            if (load_queue.tail == load_queue.head) {
                break;
            }
            if (load_queue.requests[load_queue.head].state != LOAD_FREE) {
                break;
            }
        }
    }
}

void load_none_request_run(LoadRequest *request)
{
    request->state = LOAD_FREE;
}

void load_file_request_run(LoadRequest *request)
{
    if (request->state == LOAD_DELAYED) {
        request->state = LOAD_QUEUED;
        return;
    }
    // @hack redundant: state tested against LOAD_DELAYED again, which the
    // return above rules out
    if (request->state != LOAD_DELAYED && request->state == LOAD_QUEUED) {
        load_record_begin(request->map, MAP_NONE, request->scene,
                          request->owner, 0);
        int size = file_block_size(request->file);
        FileAddress end = request->start + size;
        load_reset(&load_current);
        load_current.active = 1;
        load_current.kind = request->kind;
        unsigned short file = request->file;
        load_current.file = file;
        FileAddress start = request->start;
        load_current.start = start;
        load_current.end = end;
        load_current.size = size;
        if (file_block_find(0, 0, load_current.owner, load_current.scene, file,
                            0) == FILE_BLOCK_NONE) {
            // @bug logic: ignoring read_queue_add failure lets the next turn
            // relocate and register an unread block
            read_queue_add((void *)start, file);
            request->state = LOAD_RUNNING;
            return;
        }
    } else if (request->state == LOAD_RUNNING) {
        if (read_queue_status(load_current.file)) {
            return;
        }
        load_relocate(&load_current);
        if (file_block_add(&load_current)) {
            load_record_finish(request->map, MAP_NONE, request->scene,
                               request->owner, 0);
        }
    } else {
        return;
    }
    load_reset(&load_current);
    request->state = LOAD_FREE;
}

void load_list_at_request_run(LoadRequest *request)
{
    if (request->state == LOAD_DELAYED) {
        request->state = LOAD_QUEUED;
        return;
    }
    // @hack redundant: state tested against LOAD_DELAYED again, which the
    // return above rules out
    if (request->state != LOAD_DELAYED && request->state == LOAD_QUEUED) {
        file_list_order(&request->files);
        file_list_reverse(&request->files);
        load_reset(&load_current);
        load_current.active = 1;
        load_current.unrecorded = 1;
        load_current.kind = request->kind;
        load_current.start = request->start;
        file_list_read(&request->files, load_current.start);
        request->state = LOAD_RUNNING;
        return;
    }
    if (request->state != LOAD_RUNNING) {
        return;
    }
    if (request->files.count > 0) {
        unsigned short file = request->files.files[request->files.count - 1];
        if (file != FILE_KEY_NONE) {
            FileAddress start = load_current.start;
            int size = file_block_size(file);
            load_reset(&load_current);
            load_current.active = 1;
            load_current.kind = request->kind;
            load_current.kept = 1;
            load_current.unrecorded = 1;
            load_current.file = file;
            load_current.start = start;
            load_current.end = start + size;
            load_current.size = size;
            request->files.files[request->files.count - 1] = FILE_KEY_NONE;
            return;
        }
        if (read_queue_status(load_current.file)) {
            return;
        }
        load_relocate(&load_current);
        file_block_add(&load_current);
        // @bug memory: file_list_read skips the trailing block but this
        // calculation omits it. relocation and registration then use an address
        // below the actual file
        load_current.start = load_current.end;
        request->files.count--;
    } else {
        load_reset(&load_current);
        request->state = LOAD_FREE;
    }
}

void unload_file_request_run(LoadRequest *request)
{
    if (request->state == LOAD_QUEUED) {
        load_begin(&load_current, request);
        load_current.file = request->file;
        request->state = LOAD_RUNNING;
    } else if (request->state == LOAD_RUNNING) {
        unsigned char i = file_block_find(
            0, 0, load_current.owner, load_current.scene, load_current.file, 0);
        // @hack spelling: each arm calls load_reset and sets request->state to
        // LOAD_FREE. both lines can follow the test, written once
        if (i != FILE_BLOCK_NONE) {
            if (!file_blocks[i].kept) {
                file_block_release(&file_blocks[i]);
            }
            load_reset(&load_current);
            request->state = LOAD_FREE;
        } else {
            load_reset(&load_current);
            request->state = LOAD_FREE;
        }
    }
}

void unload_range_request_run(LoadRequest *request)
{
    if (request->state == LOAD_QUEUED) {
        load_begin(&load_current, request);
        load_current.start = request->start;
        load_current.end = request->end;
        request->state = LOAD_RUNNING;
    } else if (request->state == LOAD_RUNNING) {
        FileBlock *block = file_blocks;
        for (int i = 0; i < FILE_BLOCKS; i++, block++) {
            if (block->used && load_current.start <= block->start &&
                load_current.end >= block->end && !block->kept) {
                file_block_release(block);
            }
        }
        load_reset(&load_current);
        request->state = LOAD_FREE;
    }
}

void reload_range_request_run(LoadRequest *request)
{
    if (request->state == LOAD_DELAYED) {
        request->state = LOAD_QUEUED;
        return;
    }
    if (request->state == LOAD_QUEUED) {
        load_record_begin(request->map, MAP_NONE, request->scene,
                          request->owner, 0);
        for (int i = 0; i < FILE_BLOCKS; i++) {
            FileBlock *block = &file_blocks[i];
            if (request->start <= block->start && request->end >= block->end) {
                file_block_release(block);
            }
        }
        file_blocks_sort();
        file_list_reverse(&request->files);
        load_reset(&load_current);
        load_current.active = 1;
        load_current.kind = request->kind;
        load_current.kept = 1;
        load_current.start = request->start;
        file_list_read(&request->files, load_current.start);
        request->state = LOAD_RUNNING;
        return;
    }
    if (request->state != LOAD_RUNNING) {
        return;
    }
    if (request->files.count > 0) {
        unsigned short file = request->files.files[request->files.count - 1];
        if (file != FILE_KEY_NONE) {
            FileAddress start = load_current.start;
            int size = file_block_size(file);
            load_reset(&load_current);
            load_current.active = 1;
            load_current.kind = request->kind;
            load_current.kept = 1;
            load_current.file = file;
            load_current.start = start;
            load_current.end = start + size;
            load_current.size = size;
            request->files.files[request->files.count - 1] = FILE_KEY_NONE;
            return;
        }
        if (read_queue_status(load_current.file)) {
            return;
        }
        load_relocate(&load_current);
        file_block_add(&load_current);
        // @bug memory: file_list_read skips the trailing block but this
        // calculation omits it. relocation and registration then use an address
        // below the actual file
        load_current.start = load_current.end;
        request->files.count--;
    } else {
        load_reset(&load_current);
        load_record_finish(request->map, MAP_NONE, request->scene,
                           request->owner, 0);
        request->state = LOAD_FREE;
    }
}

void load_list_lowest_request_run(LoadRequest *request)
{
    if (request->state == LOAD_DELAYED) {
        request->state = LOAD_QUEUED;
        return;
    }
    // @hack redundant: state tested against LOAD_DELAYED again, which the
    // return above rules out
    if (request->state != LOAD_DELAYED && request->state == LOAD_QUEUED) {
        load_record_begin(request->map, MAP_NONE, request->scene,
                          request->owner, 0);
        file_list_order(&request->files);
        file_list_drop_resident(FILE_KEY_NONE, FILE_KEY_NONE, &request->files);
        FileAddress start =
            file_heap_place_lowest(file_list_size(&request->files));
        // @bug memory: start goes untested, as in load_list_request_run
        file_list_reverse(&request->files);
        load_reset(&load_current);
        load_current.active = 1;
        load_current.kind = request->kind;
        load_current.kept = 1;
        load_current.start = start;
        file_list_read(&request->files, start);
        request->state = LOAD_RUNNING;
        return;
    }
    if (request->state != LOAD_RUNNING) {
        return;
    }
    if (request->files.count > 0) {
        unsigned short file = request->files.files[request->files.count - 1];
        if (file != FILE_KEY_NONE) {
            FileAddress start = load_current.start;
            int size = file_block_size(file);
            load_reset(&load_current);
            load_current.active = 1;
            load_current.kind = request->kind;
            load_current.kept = 1;
            load_current.file = file;
            load_current.start = start;
            load_current.end = start + size;
            load_current.size = size;
            request->files.files[request->files.count - 1] = FILE_KEY_NONE;
            return;
        }
        if (read_queue_status(load_current.file)) {
            return;
        }
        load_relocate(&load_current);
        file_block_add(&load_current);
        // @bug memory: file_list_read skips the trailing block but this
        // calculation omits it. relocation and registration then use an address
        // below the actual file
        load_current.start = load_current.end;
        request->files.count--;
    } else {
        load_reset(&load_current);
        load_record_finish(request->map, MAP_NONE, request->scene,
                           request->owner, 0);
        request->state = LOAD_FREE;
    }
}

void load_list_request_run(LoadRequest *request)
{
    if (request->state == LOAD_DELAYED) {
        request->state = LOAD_QUEUED;
        return;
    }
    if (request->state == LOAD_QUEUED) {
        load_record_begin(request->map, MAP_NONE, request->scene,
                          request->owner, 0);
        file_list_order(&request->files);
        file_list_drop_resident(request->owner, FILE_KEY_NONE, &request->files);
        if (file_list_is_resident(0, 0, &request->files, request->owner, 0)) {
            load_reset(&load_current);
            request->state = LOAD_FREE;
            return;
        }
        unsigned int size = file_list_size(&request->files);
        FileAddress start;
        if (request->files.room) {
            if (size > request->files.room) {
                request->files.room = size;
            }
            request->files.tail += request->files.room - size;
            start = file_heap_place(0, request->files.room);
        } else {
            start = file_heap_place(0, size);
        }
        // @bug memory: if the heap is full, start is FILE_HEAP_NO_ROOM. on the
        // xbox the read uses that value as an address
        file_list_reverse(&request->files);
        load_reset(&load_current);
        load_current.active = 1;
        load_current.kind = request->kind;
        load_current.map = request->map;
        load_current.owner = request->owner;
        load_current.start = start;
        file_list_read(&request->files, start);
        request->state = LOAD_RUNNING;
        return;
    }
    if (request->state != LOAD_RUNNING) {
        return;
    }
    if (request->files.count > 0) {
        unsigned short file = request->files.files[request->files.count - 1];
        int trail_bytes = request->files.trails[request->files.count - 1];
        if (file != FILE_KEY_NONE) {
            FileAddress start = load_current.start;
            int size = file_block_size(file);
            load_reset(&load_current);
            load_current.active = 1;
            load_current.kind = request->kind;
            load_current.map = request->map;
            load_current.owner = request->owner;
            load_current.start = start;
            load_current.end = start + size;
            load_current.file = file;
            load_current.size = size;
            load_current.trail_size = trail_bytes;
            request->files.files[request->files.count - 1] = FILE_KEY_NONE;
            return;
        }
        if (read_queue_status(load_current.file)) {
            return;
        }
        load_relocate(&load_current);
        if (load_current.trail_size) {
            FileAddress trail_start = load_current.end;
            int trail_size = ROUND_UP(load_current.trail_size, FILE_PAGE_ALIGN);
            FileAddress trail_end = trail_start + trail_size;
            load_reset(&load_trail);
            load_trail.active = 1;
            load_trail.kind = request->kind;
            load_trail.map = request->map;
            load_trail.owner = request->owner;
            load_trail.start = trail_start;
            load_trail.end = trail_end;
            load_trail.size = trail_size;
            file_block_add(&load_trail);
            load_reset(&load_trail);
            load_current.trail = trail_start;
            file_block_add(&load_current);
            load_current.start = trail_end;
        } else {
            file_block_add(&load_current);
            load_current.start = load_current.end;
        }
        request->files.count--;
    } else {
        FileAddress start = load_current.start;
        int size = ROUND_UP(request->files.tail, FILE_BLOCK_ALIGN);
        FileAddress end = ROUND_UP(start + size, FILE_PAGE_ALIGN);
        load_reset(&load_current);
        load_current.active = 1;
        load_current.kind = request->kind;
        load_current.map = request->map;
        load_current.owner = request->owner;
        load_current.end = end;
        load_current.start = start;
        load_current.size = SHORT_VALUE(int, end - start);
        if (file_block_add(&load_current)) {
            load_record_finish(request->map, MAP_NONE, request->scene,
                               request->owner, 0);
        }
        load_reset(&load_current);
        request->state = LOAD_FREE;
    }
}

void load_bound_list_request_run(LoadRequest *request)
{
    if (request->state == LOAD_DELAYED) {
        request->state = LOAD_QUEUED;
        return;
    }
    if (request->state == LOAD_QUEUED) {
        load_record_begin(request->map, request->map, request->scene,
                          request->owner, 0);
        file_list_order(&request->files);
        file_list_drop_resident(request->owner, FILE_KEY_NONE, &request->files);
        if (file_list_is_resident(0, 0, &request->files, request->owner, 0)) {
            load_reset(&load_current);
            request->state = LOAD_FREE;
            return;
        }
        unsigned int size = file_list_size(&request->files);
        FileAddress start;
        if (request->files.room) {
            if (size > request->files.room) {
                request->files.room = size;
            }
            request->files.tail += request->files.room - size;
            start = file_heap_place(1, request->files.room);
        } else {
            start = file_heap_place(1, size);
        }
        // @bug memory: start goes untested, as in load_list_request_run
        file_list_reverse(&request->files);
        load_reset(&load_current);
        load_current.active = 1;
        load_current.kind = request->kind;
        load_current.map = request->map;
        load_current.bound_map = request->map;
        load_current.owner = request->owner;
        load_current.start = start;
        file_list_read(&request->files, start);
        request->state = LOAD_RUNNING;
        return;
    }
    if (request->state != LOAD_RUNNING) {
        return;
    }
    if (request->files.count > 0) {
        int trail_bytes = request->files.trails[request->files.count - 1];
        unsigned short file = request->files.files[request->files.count - 1];
        if (file != FILE_KEY_NONE) {
            FileAddress start = load_current.start;
            int size = file_block_size(file);
            load_reset(&load_current);
            load_current.active = 1;
            load_current.kind = request->kind;
            load_current.map = request->map;
            load_current.bound_map = request->map;
            load_current.owner = request->owner;
            load_current.start = start;
            load_current.end = start + size;
            load_current.file = file;
            load_current.size = size;
            load_current.trail_size = trail_bytes;
            request->files.files[request->files.count - 1] = FILE_KEY_NONE;
            return;
        }
        if (read_queue_status(load_current.file)) {
            return;
        }
        load_relocate(&load_current);
        if (load_current.trail_size) {
            FileAddress trail_start = load_current.end;
            int trail_size = ROUND_UP(load_current.trail_size, FILE_PAGE_ALIGN);
            FileAddress trail_end = trail_start + trail_size;
            load_reset(&load_trail);
            load_trail.active = 1;
            load_trail.kind = request->kind;
            load_trail.map = request->map;
            load_trail.bound_map = request->map;
            load_trail.owner = request->owner;
            load_trail.start = trail_start;
            load_trail.end = trail_end;
            load_trail.size = trail_size;
            file_block_add(&load_trail);
            load_reset(&load_trail);
            load_current.trail = trail_start;
            file_block_add(&load_current);
            load_current.start = trail_end;
        } else {
            file_block_add(&load_current);
            load_current.start = load_current.end;
        }
        request->files.count--;
    } else {
        FileAddress start = load_current.start;
        int size = ROUND_UP(request->files.tail, FILE_BLOCK_ALIGN);
        FileAddress end = ROUND_UP(start + size, FILE_PAGE_ALIGN);
        load_reset(&load_current);
        load_current.active = 1;
        load_current.kind = request->kind;
        load_current.map = request->map;
        load_current.bound_map = request->map;
        load_current.owner = request->owner;
        load_current.end = end;
        load_current.start = start;
        load_current.size = SHORT_VALUE(int, end - start);
        if (file_block_add(&load_current)) {
            load_record_finish(request->map, request->map, request->scene,
                               request->owner, 0);
        }
        load_reset(&load_current);
        request->state = LOAD_FREE;
    }
}

void load_file_placed_request_run(LoadRequest *request)
{
    if (request->state == LOAD_DELAYED) {
        request->state = LOAD_QUEUED;
        return;
    }
    // @hack redundant: state tested against LOAD_DELAYED again, which the
    // return above rules out
    if (request->state != LOAD_DELAYED && request->state == LOAD_QUEUED) {
        load_record_begin(request->map, MAP_NONE, request->scene,
                          request->owner, 0);
        int size = file_block_size(request->file);
        FileAddress start = file_heap_place(0, size);
        // @bug memory: start goes untested. read_queue_add takes
        // FILE_HEAP_NO_ROOM as an address
        load_reset(&load_current);
        load_current.active = 1;
        load_current.kept = 1;
        load_current.kind = request->kind;
        load_current.map = request->map;
        load_current.file = request->file;
        load_current.start = start;
        load_current.end = start + size;
        load_current.size = size;
        if (file_block_find(0, 0, load_current.owner, load_current.scene,
                            load_current.file, 0) == FILE_BLOCK_NONE) {
            // @bug logic: read_queue_add's 0 goes untested, as in
            // load_file_request_run
            read_queue_add((void *)start, load_current.file);
            request->state = LOAD_RUNNING;
            return;
        }
    } else if (request->state == LOAD_RUNNING) {
        if (read_queue_status(load_current.file)) {
            return;
        }
        load_relocate(&load_current);
        if (file_block_add(&load_current)) {
            load_record_finish(request->map, MAP_NONE, request->scene,
                               request->owner, 0);
        }
    } else {
        return;
    }
    load_reset(&load_current);
    request->state = LOAD_FREE;
}

void unload_owner_request_run(LoadRequest *request)
{
    if (request->state == LOAD_QUEUED) {
        load_begin(&load_current, request);
        load_current.owner = request->owner;
        if (load_current.owner != FILE_KEY_NONE) {
            request->state = LOAD_RUNNING;
            return;
        }
        load_reset(&load_current);
        request->state = LOAD_FREE;
    } else if (request->state == LOAD_RUNNING) {
        for (int i = 0; i < FILE_BLOCKS; i++) {
            FileBlock *block = &file_blocks[i];
            if (block->used && load_current.owner == block->owner &&
                !block->kept) {
                file_block_release(block);
            }
        }
        load_reset(&load_current);
        request->state = LOAD_FREE;
    }
}

void load_list_near_owner_request_run(LoadRequest *request)
{
    if (request->state == LOAD_DELAYED) {
        request->state = LOAD_QUEUED;
        return;
    }
    if (request->state == LOAD_QUEUED) {
        file_list_order(&request->files);
        file_list_drop_resident(request->owner, FILE_KEY_NONE, &request->files);
        if (file_list_is_resident(0, 0, &request->files, request->owner, 0)) {
            load_reset(&load_current);
            request->state = LOAD_FREE;
            return;
        }
        FileAddress start = file_heap_place_near_owner(
            request->owner, file_list_size(&request->files));
        // @bug memory: start goes untested, as in load_list_request_run
        file_list_reverse(&request->files);
        load_reset(&load_current);
        load_current.active = 1;
        load_current.kind = request->kind;
        load_current.map = request->map;
        load_current.unrecorded = 1;
        load_current.scene = request->scene;
        load_current.owner = request->owner;
        load_current.start = start;
        file_list_read(&request->files, start);
        request->state = LOAD_RUNNING;
        return;
    }
    if (request->state != LOAD_RUNNING) {
        return;
    }
    if (request->files.count > 0) {
        unsigned short file = request->files.files[request->files.count - 1];
        if (file != FILE_KEY_NONE) {
            FileAddress start = load_current.start;
            int size = file_block_size(file);
            load_reset(&load_current);
            load_current.active = 1;
            load_current.kind = request->kind;
            load_current.map = request->map;
            load_current.unrecorded = 1;
            load_current.scene = request->scene;
            load_current.owner = request->owner;
            load_current.file = file;
            load_current.start = start;
            load_current.end = start + size;
            load_current.size = size;
            request->files.files[request->files.count - 1] = FILE_KEY_NONE;
            return;
        }
        if (read_queue_status(load_current.file)) {
            return;
        }
        load_relocate(&load_current);
        file_block_add(&load_current);
        // @bug memory: file_list_read skips the trailing block but this
        // calculation omits it. relocation and registration then use an address
        // below the actual file
        load_current.start = load_current.end;
        request->files.count--;
    } else {
        load_reset(&load_current);
        request->state = LOAD_FREE;
    }
}

void unload_list_request_run(LoadRequest *request)
{
    if (request->state == LOAD_QUEUED) {
        file_list_drop_resident(request->owner, FILE_KEY_NONE, &request->files);
        load_begin(&load_current, request);
        load_current.map = request->map;
        load_current.kept = request->kept;
        load_current.unrecorded = 1;
        load_current.scene = request->scene;
        load_current.owner = request->owner;
        request->state = LOAD_RUNNING;
        return;
    }
    if (request->state != LOAD_RUNNING) {
        return;
    }
    for (int i = 0; i < request->files.count; i++) {
        unsigned short file = request->files.files[i];
        if (file != FILE_KEY_NONE) {
            load_begin(&load_current, request);
            load_current.map = request->map;
            load_current.kept = request->kept;
            load_current.unrecorded = 1;
            load_current.scene = request->scene;
            load_current.owner = request->owner;
            load_current.file = file;
            int found =
                file_block_find(0, 0, load_current.owner, load_current.scene,
                                load_current.file, 0);
            if (found != FILE_BLOCK_NONE && file_blocks[found].unrecorded) {
                file_block_release(&file_blocks[found]);
            }
            request->files.files[i] = FILE_KEY_NONE;
        }
    }
    load_reset(&load_current);
    request->state = LOAD_FREE;
}

void load_kept_list_request_run(LoadRequest *request)
{
    if (request->state == LOAD_DELAYED) {
        request->state = LOAD_QUEUED;
        return;
    }
    if (request->state == LOAD_QUEUED) {
        load_record_begin(request->map, MAP_NONE, request->scene,
                          request->owner, 0);
        file_list_order(&request->files);
        file_list_drop_resident(request->owner, request->scene,
                                &request->files);
        if (file_list_is_resident(0, 0, &request->files, request->owner, 0)) {
            load_reset(&load_current);
            request->state = LOAD_FREE;
            return;
        }
        unsigned int size = file_list_size(&request->files);
        FileAddress start;
        if (request->files.room) {
            if (size > request->files.room) {
                request->files.room = size;
            }
            request->files.tail += request->files.room - size;
            start = file_heap_place(0, request->files.room);
        } else {
            start = file_heap_place(0, size);
        }
        // @bug memory: start goes untested, as in load_list_request_run
        file_list_reverse(&request->files);
        load_reset(&load_current);
        load_current.active = 1;
        load_current.kept = 1;
        load_current.kind = request->kind;
        load_current.map = request->map;
        load_current.scene = request->scene;
        load_current.owner = request->owner;
        load_current.start = start;
        file_list_read(&request->files, start);
        request->state = LOAD_RUNNING;
        return;
    }
    if (request->state != LOAD_RUNNING) {
        return;
    }
    if (request->files.count > 0) {
        int trail_bytes = request->files.trails[request->files.count - 1];
        unsigned short file = request->files.files[request->files.count - 1];
        if (file != FILE_KEY_NONE) {
            FileAddress start = load_current.start;
            int size = file_block_size(file);
            load_reset(&load_current);
            load_current.active = 1;
            load_current.kept = 1;
            load_current.kind = request->kind;
            load_current.map = request->map;
            load_current.scene = request->scene;
            load_current.owner = request->owner;
            load_current.start = start;
            load_current.end = start + size;
            load_current.file = file;
            load_current.size = size;
            load_current.trail_size = trail_bytes;
            request->files.files[request->files.count - 1] = FILE_KEY_NONE;
            return;
        }
        if (read_queue_status(load_current.file)) {
            return;
        }
        load_relocate(&load_current);
        if (load_current.trail_size) {
            FileAddress trail_start = load_current.end;
            int trail_size = ROUND_UP(load_current.trail_size, FILE_PAGE_ALIGN);
            FileAddress trail_end = trail_start + trail_size;
            load_reset(&load_trail);
            load_trail.active = 1;
            load_trail.kept = 1;
            load_trail.kind = request->kind;
            load_trail.map = request->map;
            load_trail.scene = request->scene;
            load_trail.owner = request->owner;
            load_trail.start = trail_start;
            load_trail.end = trail_end;
            load_trail.size = trail_size;
            file_block_add(&load_trail);
            load_reset(&load_trail);
            load_current.trail = trail_start;
            file_block_add(&load_current);
            load_current.start = trail_end;
        } else {
            file_block_add(&load_current);
            load_current.start = load_current.end;
        }
        request->files.count--;
    } else {
        FileAddress start = load_current.start;
        int size = ROUND_UP(request->files.tail, FILE_BLOCK_ALIGN);
        FileAddress end = ROUND_UP(start + size, FILE_PAGE_ALIGN);
        load_reset(&load_current);
        load_current.active = 1;
        load_current.kept = 1;
        load_current.kind = request->kind;
        load_current.map = request->map;
        load_current.scene = request->scene;
        load_current.owner = request->owner;
        load_current.end = end;
        load_current.start = start;
        load_current.size = SHORT_VALUE(int, end - start);
        if (file_block_add(&load_current)) {
            load_record_finish(request->map, MAP_NONE, request->scene,
                               request->owner, 0);
        }
        load_reset(&load_current);
        request->state = LOAD_FREE;
    }
}

void load_kept_bound_list_request_run(LoadRequest *request)
{
    if (request->state == LOAD_DELAYED) {
        request->state = LOAD_QUEUED;
        return;
    }
    if (request->state == LOAD_QUEUED) {
        load_record_begin(request->map, request->map, request->scene,
                          request->owner, 0);
        file_list_order(&request->files);
        file_list_drop_resident(request->owner, request->scene,
                                &request->files);
        if (file_list_is_resident(0, 0, &request->files, request->owner, 0)) {
            load_reset(&load_current);
            request->state = LOAD_FREE;
            return;
        }
        unsigned int size = file_list_size(&request->files);
        FileAddress start;
        if (request->files.room) {
            if (size > request->files.room) {
                request->files.room = size;
            }
            request->files.tail += request->files.room - size;
            start = file_heap_place(1, request->files.room);
        } else {
            start = file_heap_place(1, size);
        }
        // @bug memory: start goes untested, as in load_list_request_run
        file_list_reverse(&request->files);
        load_reset(&load_current);
        load_current.active = 1;
        load_current.kept = 1;
        load_current.kind = request->kind;
        load_current.map = request->map;
        load_current.scene = request->scene;
        load_current.bound_map = request->map;
        load_current.owner = request->owner;
        load_current.start = start;
        file_list_read(&request->files, start);
        request->state = LOAD_RUNNING;
        return;
    }
    if (request->state != LOAD_RUNNING) {
        return;
    }
    if (request->files.count > 0) {
        int trail_bytes = request->files.trails[request->files.count - 1];
        unsigned short file = request->files.files[request->files.count - 1];
        if (file != FILE_KEY_NONE) {
            FileAddress start = load_current.start;
            int size = file_block_size(file);
            load_reset(&load_current);
            load_current.active = 1;
            load_current.kept = 1;
            load_current.kind = request->kind;
            load_current.map = request->map;
            load_current.scene = request->scene;
            load_current.bound_map = request->map;
            load_current.owner = request->owner;
            load_current.start = start;
            load_current.end = start + size;
            load_current.file = file;
            load_current.size = size;
            load_current.trail_size = trail_bytes;
            request->files.files[request->files.count - 1] = FILE_KEY_NONE;
            return;
        }
        if (read_queue_status(load_current.file)) {
            return;
        }
        load_relocate(&load_current);
        if (load_current.trail_size) {
            FileAddress trail_start = load_current.end;
            int trail_size = ROUND_UP(load_current.trail_size, FILE_PAGE_ALIGN);
            FileAddress trail_end = trail_start + trail_size;
            load_reset(&load_trail);
            load_trail.active = 1;
            load_trail.kept = 1;
            load_trail.kind = request->kind;
            load_trail.map = request->map;
            load_trail.scene = request->scene;
            load_trail.bound_map = request->map;
            load_trail.owner = request->owner;
            load_trail.start = trail_start;
            load_trail.end = trail_end;
            load_trail.size = trail_size;
            file_block_add(&load_trail);
            load_reset(&load_trail);
            load_current.trail = trail_start;
            file_block_add(&load_current);
            load_current.start = trail_end;
        } else {
            file_block_add(&load_current);
            load_current.start = load_current.end;
        }
        request->files.count--;
    } else {
        FileAddress start = load_current.start;
        int size = ROUND_UP(request->files.tail, FILE_BLOCK_ALIGN);
        FileAddress end = ROUND_UP(start + size, FILE_PAGE_ALIGN);
        load_reset(&load_current);
        load_current.active = 1;
        load_current.kept = 1;
        load_current.kind = request->kind;
        load_current.map = request->map;
        load_current.scene = request->scene;
        load_current.bound_map = request->map;
        load_current.owner = request->owner;
        load_current.end = end;
        load_current.start = start;
        load_current.size = SHORT_VALUE(int, end - start);
        if (file_block_add(&load_current)) {
            load_record_finish(request->map, request->map, request->scene,
                               request->owner, 0);
        }
        load_reset(&load_current);
        request->state = LOAD_FREE;
    }
}

void unload_scene_request_run(LoadRequest *request)
{
    if (request->state == LOAD_QUEUED) {
        load_begin(&load_current, request);
        load_current.scene = request->scene;
        if (load_current.scene != FILE_KEY_NONE) {
            request->state = LOAD_RUNNING;
            return;
        }
        load_reset(&load_current);
        request->state = LOAD_FREE;
    } else if (request->state == LOAD_RUNNING) {
        for (int i = 0; i < FILE_BLOCKS; i++) {
            FileBlock *block = &file_blocks[i];
            if (block->used && load_current.scene == block->scene &&
                !block->kept) {
                file_block_release(block);
            }
        }
        load_reset(&load_current);
        request->state = LOAD_FREE;
    }
}

void load_reserve_request_run(LoadRequest *request)
{
    if (request->state == LOAD_QUEUED) {
        load_record_begin(request->map, request->map, FILE_KEY_NONE,
                          request->owner, 1);
        int size = ROUND_UP(request->files.tail, FILE_BLOCK_ALIGN);
        FileAddress start = file_heap_place(1, size);
        if (start == FILE_HEAP_NO_ROOM) {
            load_reset(&load_current);
            request->state = LOAD_FREE;
            return;
        }
        load_reset(&load_current);
        load_current.active = 1;
        load_current.kept = 1;
        load_current.map = request->map;
        load_current.owner = request->owner;
        load_current.bound_map = request->map;
        load_current.start = start;
        load_current.size = size;
        load_current.end = start + size;
        request->state = LOAD_RUNNING;
        return;
    }
    if (request->state != LOAD_RUNNING) {
        return;
    }
    if (file_block_add(&load_current)) {
        load_record_finish(request->map, request->map, FILE_KEY_NONE,
                           request->owner, 1);
    }
    load_reset(&load_current);
    request->state = LOAD_FREE;
}

void load_request_reset(LoadRequest *request)
{
    request->state = LOAD_FREE;
    request->kind = LOAD_NONE;
    request->map = MAP_NONE;
    request->owner = FILE_KEY_NONE;
    request->scene = FILE_KEY_NONE;
    request->file = FILE_KEY_NONE;
    request->start = 0;
    request->end = 0;
    request->kept = 0;
    file_list_clear(&request->files);
}

void load_reset(Load *load)
{
    load->active = 0;
    load->kind = LOAD_NONE;
    load->kept = 0;
    load->unrecorded = 0;
    load->map = MAP_NONE;
    load->bound_map = MAP_NONE;
    load->owner = FILE_KEY_NONE;
    load->scene = FILE_KEY_NONE;
    load->file = FILE_KEY_NONE;
    load->start = 0;
    load->end = 0;
    load->size = 0;
    load->trail_size = 0;
    load->trail = 0;
}

void file_list_clear(FileList *list)
{
    list->count = 0;
    list->tail = 0;
    list->room = 0;
    for (unsigned char i = 0; i < FILE_LIST_FILES; i++) {
        list->files[i] = FILE_KEY_NONE;
        list->trails[i] = 0;
    }
}
