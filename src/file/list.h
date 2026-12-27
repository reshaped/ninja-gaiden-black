#ifndef FILE_LIST_H
#define FILE_LIST_H
#include "file/address.h"

#define FILE_LIST_FILES 255

// files to load, by directory id, in the list's order. each may reserve unused
// space directly after its data. sizes in bytes
struct FileList {
    int trails[FILE_LIST_FILES]; // the size of each trailing block, or 0
    int tail; // the size of one more block after the last file, or 0
    // minimum allocation for the list. any excess goes to tail
    unsigned int room;
    // FILE_KEY_NONE after a request claims the file
    unsigned short files[FILE_LIST_FILES];
    unsigned char count;
};

#ifdef __cplusplus

// clear the files, tail and minimum allocation
void file_list_clear(FileList *list);
// round the trailing block up to FILE_PAGE_ALIGN bytes. return false without
// changes for a full list or duplicate file
bool file_list_add(FileList *list, unsigned short file, int trail);
// heap bytes including trailing blocks and tail, ignoring the minimum
// allocation
int file_list_size(FileList *list);
void file_list_reverse(FileList *list);
// queue files in reverse order into consecutive blocks from start. a full read
// queue silently drops files on Xbox and stops the session on arm64
void file_list_read(FileList *list, FileAddress start);
// put FILE_MODEL first, then whole-page files, then the rest. omit claimed
// files
void file_list_order(FileList *list);

// resident files belong to the owner, have neither owner nor scene, or belong
// to the map in the owner's load record

// check every file in the address range. zero removes that bound. nonzero kept
// restricts the search to retained blocks
bool file_list_is_resident(FileAddress low, FileAddress high, FileList *list,
                           unsigned short owner, char kept);
// remove files in retained heap blocks. the owner's blocks must match scene or
// have no scene. blocks without owner or scene also count in
// LOADED_PLAYER_FILES and LOADED_BELOW_HEAP
void file_list_drop_resident(unsigned short owner, unsigned short scene,
                             FileList *list);

#define ROW_CHOSEN 0 // the row chosen for the kind or the stage

// add the row if present. the data file must already be loaded
void file_list_add_kind_row(FileList *list, unsigned char family,
                            unsigned short kind, unsigned char row);
// reserve trail bytes after the file in column STAGE_ROW_MODEL
void file_list_add_stage_row(FileList *list, unsigned short stage,
                             unsigned char row, int trail);

#endif

#endif
