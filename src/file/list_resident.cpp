#include "file/block.h"
#include "file/directory.h"
#include "file/list.h"
#include "file/loaded.h"

// file_list_add, without its tests or its rounding
static inline void file_list_put(FileList *list, unsigned short file, int trail)
{
    list->files[list->count] = file;
    list->trails[list->count] = trail;
    list->count++;
}

bool file_list_is_resident(FileAddress low, FileAddress high, FileList *list,
                           unsigned short owner, char kept)
{
    bool resident = true;
    for (unsigned char i = 0; i < list->count; i++) {
        unsigned short file = list->files[i];
        if (file_block_find(low, high, FILE_KEY_NONE, FILE_KEY_NONE, file,
                            kept) == FILE_BLOCK_NONE &&
            file_block_find_bound(owner, kept, low, high, FILE_KEY_ANY, file) ==
                FILE_BLOCK_NONE &&
            file_block_find(low, high, owner, FILE_KEY_ANY, file, kept) ==
                FILE_BLOCK_NONE) {
            resident = false;
            break;
        }
    }
    return resident;
}

void file_list_drop_resident(unsigned short owner, unsigned short scene,
                             FileList *list)
{
    FileList copy = *list;
    list->count = 0;
    for (unsigned char i = 0; i < copy.count; i++) {
        list->files[i] = FILE_KEY_NONE;
    }
    unsigned char count = 0;
    for (unsigned char i = 0; i < copy.count; i++) {
        unsigned short file = copy.files[i];
        if (file_block_find(file_heap_low(), file_heap_high(), owner, scene,
                            file, 1) != FILE_BLOCK_NONE) {
            continue;
        }
        if (file_block_find(file_heap_low(), file_heap_high(), FILE_KEY_NONE,
                            FILE_KEY_NONE, file, 1) != FILE_BLOCK_NONE) {
            continue;
        }
        if (file_block_find(
                (FileAddress)loaded_files[LOADED_PLAYER_FILES].data,
                (FileAddress)loaded_files[LOADED_PLAYER_FILES + 1].data,
                FILE_KEY_NONE, FILE_KEY_NONE, file, 1) != FILE_BLOCK_NONE) {
            continue;
        }
        if (file_block_find((FileAddress)loaded_files[LOADED_BELOW_HEAP].data,
                            file_heap_low(), FILE_KEY_NONE, FILE_KEY_NONE, file,
                            1) != FILE_BLOCK_NONE) {
            continue;
        }
        if (scene != FILE_KEY_NONE &&
            file_block_find(file_heap_low(), file_heap_high(), owner,
                            FILE_KEY_NONE, file, 1) != FILE_BLOCK_NONE) {
            continue;
        }
        if (file_block_find_bound(owner, 1, file_heap_low(), file_heap_high(),
                                  FILE_KEY_ANY, file) != FILE_BLOCK_NONE) {
            continue;
        }
        list->files[count] = file;
        list->trails[count] = copy.trails[i];
        list->count++;
        count++;
    }
}

void file_list_order(FileList *list)
{
    FileList copy = *list;
    list->count = 0;
    for (unsigned char i = 0; i < copy.count; i++) {
        list->files[i] = FILE_KEY_NONE;
    }
    // files whose blocks are whole pages go first, so each starts on a page
    for (unsigned char i = 0; i < copy.count; i++) {
        if (copy.files[i] != FILE_KEY_NONE &&
            file_kind(copy.files[i]) == FILE_MODEL) {
            file_list_put(list, copy.files[i], copy.trails[i]);
            copy.files[i] = FILE_KEY_NONE;
        }
    }
    for (unsigned char i = 0; i < copy.count; i++) {
        if (copy.files[i] != FILE_KEY_NONE &&
            (file_block_size(copy.files[i]) & (FILE_PAGE_ALIGN - 1)) == 0) {
            file_list_put(list, copy.files[i], copy.trails[i]);
            copy.files[i] = FILE_KEY_NONE;
        }
    }
    for (unsigned char i = 0; i < copy.count; i++) {
        if (copy.files[i] != FILE_KEY_NONE) {
            file_list_put(list, copy.files[i], copy.trails[i]);
            // @hack redundant: a store into the copy that nothing reads
            copy.files[i] = FILE_KEY_NONE;
        }
    }
}
