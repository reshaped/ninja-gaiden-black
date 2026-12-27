#include <limits.h>
#include <string.h>
#ifdef NGB_ARM64
#include "file_usage.h"
#include "motion_bindings.h"
#include "group_bindings.h"
#include "pack_bindings.h"
#include "model_bindings.h"
#endif
#include "ai/group.h"
#include "file/block.h"
#include "file/directory.h"
#include "file/list.h"
#include "file/load.h"
#include "file/loaded.h"
#include "file/pack.h"
#include "model/file.h"
#include "sound/channel.h"
#include "stage/dispatch.h"
#include "unit/remove.h"
#include "unit/unit.h"

FileAddress file_heap_find_low(FileAddress low, FileAddress high,
                               unsigned int size);
FileAddress file_heap_find_high(FileAddress low, FileAddress high,
                                unsigned int size);

static inline bool file_block_is_releasable(const FileBlock *block)
{
    return block->used && file_heap_low() <= block->start &&
           file_heap_high() >= block->end && !block->kept;
}

// @hack link: use static __forceinline instead of static inline to keep the
// code for the three file_heap_place functions in place. all three inline
// file_heap_release_unkept
static __forceinline void file_heap_release_unkept(void)
{
    for (int i = 0; i < FILE_BLOCKS; i++) {
        FileBlock *block = &file_blocks[i];
        if (file_block_is_releasable(block)) {
            file_block_release(block);
        }
    }
}

// clip the gap to [low, high]. write its start to *result only if size fits
static inline void file_heap_gap_fit(FileAddress *result, FileAddress from,
                                     FileAddress to, FileAddress low,
                                     FileAddress high, unsigned int size)
{
    FileAddress start = from;
    if (low > start) {
        start = low;
    }
    FileAddress end = to;
    if (high < end) {
        end = high;
    }
    // @hack redundant: clipping and start <= end imply the next four tests
    if (start <= end && low <= start && high >= start && low <= end &&
        high >= end && end - start >= size) {
        *result = start;
    }
}

// like file_heap_gap_fit, but choose the highest start where size fits
//
// @hack spelling: store the start through result as in file_heap_gap_fit
static inline void file_heap_gap_fit_top(FileAddress *result, FileAddress from,
                                         FileAddress to, FileAddress low,
                                         FileAddress high, unsigned int size)
{
    FileAddress start = from;
    if (low > start) {
        start = low;
    }
    FileAddress end = to;
    if (high < end) {
        end = high;
    }
    // @hack redundant: the tests after start <= end, as in file_heap_gap_fit
    if (start <= end && low <= start && high >= start && low <= end &&
        high >= end && end - start >= size) {
        *result = end - size;
    }
}

char file_blocks_sorted;

unsigned char file_block_find(FileAddress low, FileAddress high,
                              unsigned short owner, unsigned short scene,
                              unsigned short file, char kept)
{
    unsigned char i;
    for (i = 0; i < FILE_BLOCKS; i++) {
        FileBlock *block = &file_blocks[i];
        if (kept && !block->kept) {
            continue;
        }
        if (low && (low > block->start || low > block->end)) {
            continue;
        }
        if (high && (high < block->start || high < block->end)) {
            continue;
        }
        if (owner != FILE_KEY_ANY && owner != block->owner) {
            continue;
        }
        if (scene != FILE_KEY_ANY && scene != block->scene) {
            continue;
        }
        if (file != FILE_KEY_ANY && file != block->file) {
            continue;
        }
        if (block->used) {
            break;
        }
    }
    return i;
}

unsigned char file_block_find_bound(unsigned short owner, char kept,
                                    FileAddress low, FileAddress high,
                                    unsigned short scene, unsigned short file)
{
    unsigned char i;
    unsigned short map = load_record_map(owner);
    for (i = 0; i < FILE_BLOCKS; i++) {
        FileBlock *block = &file_blocks[i];
        if (kept && !block->kept) {
            continue;
        }
        if (block->bound_map >= MAP_NONE || map != block->bound_map) {
            continue;
        }
        if (low && (low > block->start || low > block->end)) {
            continue;
        }
        if (high && (high < block->start || high < block->end)) {
            continue;
        }
        if (scene != FILE_KEY_ANY && scene != block->scene) {
            continue;
        }
        if (file != FILE_KEY_ANY && file != block->file) {
            continue;
        }
        if (block->used) {
            break;
        }
    }
    return i;
}

void file_blocks_sort(void)
{
    if (file_blocks_sorted == 1) {
        return;
    }
    FileBlock copies[FILE_BLOCKS];
    unsigned char count = 0;
    for (unsigned char i = 0; i < FILE_BLOCKS; i++) {
        if (file_blocks[i].used) {
            copies[count] = file_blocks[i];
            count++;
        }
        file_block_reset(&file_blocks[i]);
    }
    for (unsigned char n = 0; n < count; n++) {
        unsigned char lowest = 0;
        FileAddress lowest_start = (FileAddress)-1;
        for (unsigned char i = 0; i < count; i++) {
            if (copies[i].used && lowest_start > copies[i].start) {
                lowest = i;
                lowest_start = copies[i].start;
            }
        }
        file_blocks[n] = copies[lowest];
        file_block_reset(&copies[lowest]);
    }
    file_blocks_sorted = 1;
}

void load_queue_compact(void)
{
    int index = load_queue.tail;
    int i, later_index, k;
    for (i = 0; i < LOAD_REQUESTS; i++) {
        if (load_queue.head == index) {
            break;
        }
        load_request_reset(&load_queue.requests[index]);
        index = (index + 1) % LOAD_REQUESTS;
    }
    // @bug logic: a full queue has tail == head. both walks exit immediately,
    // leaving gaps and duplicates. dropping the head then stalls the queue
    // until another request arrives
    index = load_queue.head;
    for (i = 0; i < LOAD_REQUESTS; i++) {
        if (load_queue.tail == index) {
            break;
        }
        index = (index + 1) % LOAD_REQUESTS;
        LoadRequest *request = &load_queue.requests[index];
        if (request->state == LOAD_FREE) {
            load_request_reset(request);
        } else if (request->state == LOAD_QUEUED) {
            later_index = index;
            for (k = 0; k < LOAD_REQUESTS; k++) {
                if (load_queue.tail == later_index) {
                    break;
                }
                later_index = (later_index + 1) % LOAD_REQUESTS;
                int differs = memcmp(request, &load_queue.requests[later_index],
                                     sizeof(LoadRequest));
                if (differs == 0) {
                    load_request_reset(request);
                    break;
                }
            }
        }
    }
    index = load_queue.head;
    for (i = 0; i < LOAD_REQUESTS; i++) {
        if (load_queue.tail == index) {
            break;
        }
        index = (index + 1) % LOAD_REQUESTS;
        LoadRequest *request = &load_queue.requests[index];
        if (request->state == LOAD_FREE) {
            later_index = index;
            for (k = 0; k < LOAD_REQUESTS; k++) {
                if (load_queue.tail == later_index) {
                    break;
                }
                later_index = (later_index + 1) % LOAD_REQUESTS;
                LoadRequest *later = &load_queue.requests[later_index];
                if (later->state != LOAD_FREE) {
                    *request = *later;
                    load_request_reset(later);
                    break;
                }
            }
        }
    }
    index = load_queue.head;
    for (i = 0; i < LOAD_REQUESTS; i++) {
        if (load_queue.tail == index) {
            break;
        }
        index = (index + 1) % LOAD_REQUESTS;
        if (load_queue.requests[index].state == LOAD_FREE) {
            break;
        }
    }
    load_queue.tail = index;
}

bool file_list_add(FileList *list, unsigned short file, int trail)
{
    bool added = false;
    if (list->count >= FILE_LIST_FILES) {
        return false;
    }
    unsigned char i;
    for (i = 0; i < list->count; i++) {
        if (list->files[i] == file) {
            break;
        }
    }
    if (i >= list->count) {
        list->files[i] = file;
        list->trails[i] =
            (trail + FILE_PAGE_ALIGN - 1) & ~(FILE_PAGE_ALIGN - 1);
        list->count++;
        added = true;
    }
    return added;
}

int file_list_size(FileList *list)
{
    int size = 0;
    for (unsigned char i = 0; i < list->count; i++) {
        size +=
            file_block_size(list->files[i]) +
            ((list->trails[i] + FILE_PAGE_ALIGN - 1) & ~(FILE_PAGE_ALIGN - 1));
    }
    size += (list->tail + FILE_BLOCK_ALIGN - 1) & ~(FILE_BLOCK_ALIGN - 1);
    return (size + FILE_PAGE_ALIGN - 1) & ~(FILE_PAGE_ALIGN - 1);
}

FileAddress file_heap_place_lowest(unsigned int size)
{
    FileAddress start =
        file_heap_find_low(file_heap_low(), file_heap_high(), size);
    if (start == FILE_HEAP_NO_ROOM) {
        file_heap_release_unkept();
        start = file_heap_find_low(file_heap_low(), file_heap_high(), size);
    }
    return start;
}

// the end of the heap that file_heap_place searches from. HEAP_END_UNCHOSEN is
// for a size that fits at neither end, and searches from the bottom
#define HEAP_END_UNCHOSEN 0
#define HEAP_END_BOTTOM 1
#define HEAP_END_TOP 2

FileAddress file_heap_place(char with_bound, unsigned int size)
{
    unsigned char from = HEAP_END_UNCHOSEN;
    FileAddress start;
    file_blocks_sort();
    // the lowest block above the heap's bottom that counts
    int first;
    for (first = 0; first < FILE_BLOCKS; first++) {
        FileBlock *block = &file_blocks[first];
        if (block->used && block->start > file_heap_low() &&
            (with_bound || block->bound_map >= MAP_NONE) &&
            (block->owner != FILE_KEY_NONE || block->scene != FILE_KEY_NONE)) {
            break;
        }
    }
    if (first < FILE_BLOCKS) {
        FileAddress below_end = file_blocks[first].start;
        FileAddress below_start = file_heap_low();
        if (first > 0 && file_blocks[first - 1].end > below_start) {
            below_start = file_blocks[first - 1].end;
        }
        if (below_end - below_start < size) {
            // include blocks with no owner or scene. if the highest block lies
            // above the heap, above_end - above_start wraps and the search
            // starts at the top
            int last;
            for (last = FILE_BLOCKS - 1; last >= 0; last--) {
                FileBlock *block = &file_blocks[last];
                if ((with_bound || block->bound_map >= MAP_NONE) &&
                    block->used) {
                    break;
                }
            }
            if (last >= 0) {
                FileAddress above_end = file_heap_high();
                FileAddress above_start = file_heap_low();
                if (file_blocks[last].end > above_start) {
                    above_start = file_blocks[last].end;
                }
                // @bug memory: with every slot used and last at the final
                // index, file_blocks[last + 1] overlaps load_trail. an empty
                // load_trail makes used read as 0
#ifdef NGB_ARM64
                if (last + 1 < FILE_BLOCKS && file_blocks[last + 1].used) {
#else
                if (file_blocks[last + 1].used) {
#endif
                    above_end = file_blocks[last + 1].start;
                }
                if (above_end - above_start >= size) {
                    from = HEAP_END_TOP;
                }
                // @hack spelling: put a search in each branch and join the
                // branches with goto searched instead of searching once after
                // choosing the heap end
                if (from == HEAP_END_UNCHOSEN) {
                    start = file_heap_find_low(file_heap_low(),
                                               file_heap_high(), size);
                    goto searched;
                }
                start = file_heap_find_high(file_heap_low(), file_heap_high(),
                                            size);
                goto searched;
            }
        }
    }
    from = HEAP_END_BOTTOM;
    start = file_heap_find_low(file_heap_low(), file_heap_high(), size);
searched:
    if (start != FILE_HEAP_NO_ROOM) {
        return start;
    }
    file_heap_release_unkept();
    file_blocks_sort();
    for (first = 0; first < FILE_BLOCKS; first++) {
        FileBlock *block = &file_blocks[first];
        if (block->used && block->start > file_heap_low() &&
            (with_bound || block->bound_map >= MAP_NONE) &&
            (block->owner != FILE_KEY_NONE || block->scene != FILE_KEY_NONE)) {
            break;
        }
    }
    if (first < FILE_BLOCKS) {
        FileAddress below_end = file_blocks[first].start;
        FileAddress below_start = file_heap_low();
        if (first > 0 && file_blocks[first - 1].end > below_start) {
            below_start = file_blocks[first - 1].end;
        }
        if (below_end - below_start < size && from != HEAP_END_BOTTOM) {
            int last;
            for (last = FILE_BLOCKS - 1; last >= 0; last--) {
                FileBlock *block = &file_blocks[last];
                if ((with_bound || block->bound_map >= MAP_NONE) &&
                    block->used) {
                    break;
                }
            }
            if (last >= 0) {
                FileAddress above_end = file_heap_high();
                FileAddress above_start = file_heap_low();
                if (file_blocks[last].end > above_start) {
                    above_start = file_blocks[last].end;
                }
#ifdef NGB_ARM64
                if (last + 1 < FILE_BLOCKS && file_blocks[last + 1].used) {
#else
                if (file_blocks[last + 1].used) {
#endif
                    above_end = file_blocks[last + 1].start;
                }
                if (above_end - above_start >= size) {
                    from = HEAP_END_TOP;
                }
            } else {
                from = HEAP_END_BOTTOM;
            }
        } else {
            from = HEAP_END_BOTTOM;
        }
    } else {
        from = HEAP_END_BOTTOM;
    }
    if (from == HEAP_END_TOP) {
        goto top;
    }
    if (from == HEAP_END_BOTTOM) {
        goto bottom;
    }
    goto unchosen;
bottom:
    start = file_heap_find_low(file_heap_low(), file_heap_high(), size);
    goto searched_twice;
top:
    start = file_heap_find_high(file_heap_low(), file_heap_high(), size);
    goto searched_twice;
unchosen:
    start = file_heap_find_low(file_heap_low(), file_heap_high(), size);
searched_twice:
    // @hack redundant: search from the bottom again. the first pass already
    // ruled out these gaps
    if (start == FILE_HEAP_NO_ROOM) {
        start = file_heap_find_low(file_heap_low(), file_heap_high(), size);
    }
    return start;
}

FileAddress file_heap_place_near_owner(unsigned short owner, unsigned int size)
{
    FileAddress start = FILE_HEAP_NO_ROOM;
    file_blocks_sort();
    FileAddress low = file_heap_low();
    // @hack spelling: the loops written out, as in file_heap_place
    int first;
    for (first = 0; first < FILE_BLOCKS; first++) {
        FileBlock *block = &file_blocks[first];
        if (block->used && block->start > low && !block->unrecorded &&
            block->bound_map >= MAP_NONE && owner == block->owner) {
            break;
        }
    }
    if (first < FILE_BLOCKS) {
        int last;
        for (last = FILE_BLOCKS - 1; last >= 0; last--) {
            FileBlock *block = &file_blocks[last];
            if (block->used && block->start > low && !block->unrecorded &&
                block->bound_map >= MAP_NONE && owner == block->owner) {
                break;
            }
        }
        FileAddress high = file_heap_high();
        if (file_blocks[first].start - low < high - file_blocks[last].end) {
            start = file_heap_find_low(low, high, size);
        } else {
            start = file_heap_find_high(low, high, size);
        }
    }
    if (start == FILE_HEAP_NO_ROOM) {
        file_heap_release_unkept();
        file_blocks_sort();
        low = file_heap_low();
        for (first = 0; first < FILE_BLOCKS; first++) {
            FileBlock *block = &file_blocks[first];
            if (block->used && block->start > low && !block->unrecorded &&
                block->bound_map >= MAP_NONE && owner == block->owner) {
                break;
            }
        }
        if (first < FILE_BLOCKS) {
            int last;
            for (last = FILE_BLOCKS - 1; last >= 0; last--) {
                FileBlock *block = &file_blocks[last];
                if (block->used && block->start > low && !block->unrecorded &&
                    block->bound_map >= MAP_NONE && owner == block->owner) {
                    break;
                }
            }
            FileAddress high = file_heap_high();
            if (file_blocks[first].start - low < high - file_blocks[last].end) {
                return file_heap_find_low(low, high, size);
            }
            return file_heap_find_high(low, high, size);
        }
    }
    return start;
}

// the lowest start from low to high that size fits at, or FILE_HEAP_NO_ROOM
FileAddress file_heap_find_low(FileAddress low, FileAddress high,
                               unsigned int size)
{
    FileAddress start = FILE_HEAP_NO_ROOM;
    file_blocks_sort();
    FileAddress end = (FileAddress)loaded_files[LOADED_BOTTOM].data;
    int i;
    for (i = 0; i < FILE_BLOCKS; i++) {
        FileBlock *block = &file_blocks[i];
        if (!block->used) {
            break;
        }
        file_heap_gap_fit(&start, end, block->start, low, high, size);
        end = block->end;
        if (start != FILE_HEAP_NO_ROOM) {
            break;
        }
    }
    // @bug logic: with no block used, no gap is tried in the empty heap
    if (start == FILE_HEAP_NO_ROOM && i > 0) {
        file_heap_gap_fit(&start, file_blocks[i - 1].end, file_heap_high(), low,
                          high, size);
    }
    return start;
}

// the highest start from low to high that size fits at, or FILE_HEAP_NO_ROOM
FileAddress file_heap_find_high(FileAddress low, FileAddress high,
                                unsigned int size)
{
    FileAddress start = FILE_HEAP_NO_ROOM;
    file_blocks_sort();
    FileAddress top = file_heap_high();
    for (int i = FILE_BLOCKS - 1; i >= 0; i--) {
        FileBlock *block = &file_blocks[i];
        if (block->used) {
            file_heap_gap_fit_top(&start, block->end, top, low, high, size);
            top = block->start;
            if (start != FILE_HEAP_NO_ROOM) {
                break;
            }
        }
    }
    // @bug logic: as in file_heap_find_low, with no block used
    if (start == FILE_HEAP_NO_ROOM && file_blocks[0].used) {
        file_heap_gap_fit_top(&start,
                              (FileAddress)loaded_files[LOADED_BOTTOM].data,
                              file_blocks[0].start, low, high, size);
    }
    return start;
}

bool file_block_add(Load *load)
{
    if (!load->active) {
        return false;
    }
    if (load->size) {
        unsigned char i;
        for (i = 0; i < FILE_BLOCKS; i++) {
            if (!file_blocks[i].used) {
                break;
            }
        }
        // @bug memory: with every entry used, the block is written past
        // file_blocks, over load_trail (file/load.h), and lost. the gap
        // searches then take its memory as free
#ifdef NGB_ARM64
        if (i == FILE_BLOCKS) {
            ngb::refuse_load(load->file, "file block table full");
        }
        if (ngb::file_usage) {
            unsigned used = i + 1;
            for (int j = i + 1; j < FILE_BLOCKS; ++j) {
                used += file_blocks[j].used != 0;
            }
            if (used > ngb::file_usage->most_blocks) {
                ngb::file_usage->most_blocks = used;
            }
        }
#endif
        FileBlock *block = &file_blocks[i];
        block->used = 1;
        block->kept = load->kept;
        block->unrecorded = load->unrecorded;
        block->map = load->map;
        block->bound_map = load->bound_map;
        block->owner = load->owner;
        block->scene = load->scene;
        block->file = load->file;
        block->start = load->start;
        block->end = load->end;
        block->size = load->size;
        block->trail = load->trail;
        file_blocks_sorted = 0;
    }
    return true;
}

unsigned char load_relocate(Load *load)
{
#ifdef NGB_ARM64
    // the load task binds this file and registers both blocks without a
    // yield. check the table before publishing any native pointers
    if (load->active && load->size) {
        int needed = load->trail_size ? 2 : 1;
        for (const auto &block : file_blocks) {
            if (!block.used && !--needed) {
                break;
            }
        }
        if (needed) {
            ngb::refuse_load(load->file, "no file blocks for relocation");
        }
    }
#endif
    unsigned char result = 10;
    switch (file_kind(load->file)) {
#ifdef NGB_ARM64
    case FILE_SOUND_BANK:
        ngb::validate_sound_bank(
            (void *)load->start,
            loaded_directory->directory->files[load->file].size);
        break;
#endif
    case FILE_MAP:
#ifdef NGB_ARM64
        map_file_relocate((Pack *)load->start,
                          loaded_directory->directory->files[load->file].size);
#else
        map_file_relocate((Pack *)load->start);
#endif
        result = 0;
        break;
    case FILE_SCENE:
#ifdef NGB_ARM64
        scene_file_relocate(
            (Pack *)load->start,
            loaded_directory->directory->files[load->file].size);
#else
        scene_file_relocate((Pack *)load->start);
#endif
        result = 1;
        break;
    case FILE_CAMERA_SCRIPT:
#ifdef NGB_ARM64
        ngb::bind_camera((void *)load->start,
                         loaded_directory->directory->files[load->file].size);
#else
        camera_script_file_relocate((int *)load->start, false);
#endif
        result = 2;
        break;
    case FILE_MOTION_KEY_SETS:
#ifdef NGB_ARM64
        ngb::bind_motion((void *)load->start,
                         loaded_directory->directory->files[load->file].size,
                         false);
#else
        pointer_tree_relocate((unsigned int *)load->start,
                              (unsigned int)load->start, 2);
#endif
        result = 3;
        break;
    case FILE_MOTIONS: {
#ifdef NGB_ARM64
        ngb::bind_motion((void *)load->start,
                         loaded_directory->directory->files[load->file].size,
                         true);
        pack_relocate((Pack *)load->start);
#else
        pack_relocate((Pack *)load->start);
        unsigned int *first =
            (unsigned int *)pack_entry((Pack *)load->start, 0);
        pointer_tree_relocate(first, (unsigned int)first, 2);
        unsigned int *second =
            (unsigned int *)pack_entry((Pack *)load->start, 1);
        pointer_tree_relocate(second, (unsigned int)second, 1);
#endif
        result = 4;
        break;
    }
    case FILE_UNIT:
#ifdef NGB_ARM64
        ngb::bind_unit((Pack *)load->start,
                       loaded_directory->directory->files[load->file].size);
        pack_relocate((Pack *)load->start);
#else
        pack_relocate((Pack *)load->start);
        model_camera_section_relocate(
            (int *)pack_entry((Pack *)load->start, UNIT_OWN_FILE_CAMERA),
            false);
#endif
        result = 5;
        break;
#ifdef NGB_ARM64
    case FILE_GROUPS:
        ngb::bind_groups((void *)load->start,
                         loaded_directory->directory->files[load->file].size);
        break;
#endif
    case FILE_PACK_6:
        pack_relocate((Pack *)load->start);
        result = 6;
        break;
    case FILE_PACK_14:
#ifdef NGB_ARM64
        ngb::bind_object((Pack *)load->start,
                         loaded_directory->directory->files[load->file].size);
#endif
        pack_relocate((Pack *)load->start);
        result = 7;
        break;
    case FILE_MODEL: {
#ifdef NGB_ARM64
        ngb::bind_model((ModelFile *)load->start,
                        loaded_directory->directory->files[load->file].size);
#endif
        model_file_load((ModelFile *)load->start);
        ModelFileInfo *info = model_file_info((ModelFile *)load->start);
        result = 8;
        if (info->kind == MODEL_FILE_STAGE_HANDLED) {
            stage_dispatch_loaded((ModelFile *)load->start, load->owner);
            result = 9;
        }
        break;
    }
    }
    return result;
}

void file_block_unload(FileBlock *block)
{
    if (block->file == FILE_KEY_NONE) {
        return;
    }
    switch (file_kind(block->file)) {
#ifdef NGB_ARM64
    case FILE_MAP:
    case FILE_SCENE:
        ngb::release_pack((Pack *)block->start);
        break;
    case FILE_CAMERA_SCRIPT:
        ngb::release_camera((void *)block->start);
        break;
    case FILE_MOTION_KEY_SETS:
    case FILE_MOTIONS:
        ngb::release_motion((void *)block->start);
        break;
    case FILE_PACK_14:
        ngb::release_object((Pack *)block->start);
        break;
    case FILE_UNIT:
        ngb::release_unit((Pack *)block->start);
        break;
#endif
    case FILE_GROUPS:
        groups_release_file((GroupSetup **)block->start);
#ifdef NGB_ARM64
        ngb::release_groups((void *)block->start);
#endif
        break;
    case FILE_MODEL: {
        ModelFile *file = (ModelFile *)block->start;
        if (model_file_info(file)->kind == MODEL_FILE_STAGE_HANDLED) {
            stage_dispatch_released(file, block->owner);
        }
        units_remove_with_model_file((ModelFile *)block->start);
        file = (ModelFile *)block->start;
        xpr_data_cache(
            (XPR_HEADER *)pack_entry(&file->pack, MODEL_SECTION_XPR));
#ifdef NGB_ARM64
        ngb::release_model(file);
#endif
        break;
    }
    case FILE_SOUND_BANK:
        channels_stop_in_bank((SoundBank *)block->start);
        break;
    }
}
