// save files. each save game holds one, and the title has one of its own, the
// system save. every file is signed, and enciphered under its own key
#ifndef SAVE_SAVE_FILE_H
#define SAVE_SAVE_FILE_H
#include <winnt.h>
#include "system/heap.h"

// take a file's contents, and return 0 to refuse them
typedef int (*SaveCheck)(void *data);

// which file save_write and save_read take
#define SAVE_FILE_GAME 0 // the file in the save game called name
#define SAVE_FILE_TITLE 1 // the system save. name is not read

// the results of a write or a read
#define SAVE_OK 0
#define SAVE_NOT_FOUND (-1) // there is no such save game or file
#define SAVE_WRONG_SIZE (-3) // the file is not for contents of this size
// the save game can't be made, or the file can't be opened
#define SAVE_NOT_OPENED (-4)
#define SAVE_IO_FAILED (-5) // the file can't be sized, written or read
// the SaveCheck refused the contents, the file can't be signed, or a read
// can't verify or decode the file
#define SAVE_REFUSED (-6)
#define SAVE_NO_MEMORY (-7) // there is no save heap, or it is too small
#ifdef NGB_ARM64
// the slot belongs to another save now. a new choice is needed
#define SAVE_CHANGED (-8)
#endif

// the bytes of work a write or a read takes when its caller gives none
#define SAVE_WORK_SIZE 0x44000

// the title whose files save_read_other_title reads
#define OTHER_TITLE_ID 0x54430003

extern const char saves_root[4]; // the save games' drive
extern const char title_root[4]; // the title's own drive
extern Heap *save_heap; // of the write or the read in progress, or null

// each write and read below returns a SAVE_ result. it makes save_heap in the
// work_size bytes at work, which must be aligned to 16 bytes. when work is
// null, it takes memory of its own instead. there is one save_heap, so only
// one write or read can run at a time.
//
// a heap that runs out at the cipher gives no SAVE_NO_MEMORY. a write can then
// return SAVE_OK for a file that a read with more room refuses, and a read can
// return SAVE_REFUSED for a good file.
//
// size counts bytes of contents. reads always fail when size % 8 == 6.
// if range_compress cannot compress the contents, the write returns SAVE_OK
// but reads return SAVE_REFUSED unless size % 8 == 5
//
// on arm64 save_game_write, save_game_read, save_read and the save_write of
// SAVE_FILE_TITLE go through the profile. they take no memory from work or
// save_heap, and none of the cases above arise. a write that fails there leaves
// everything as it was

// write data to a file, if check is null or accepts it. a save game with a new
// name is made first, and stays even when the write fails. SAVE_IO_FAILED
// loses the file's old contents. any other failure leaves the file as it
// was
int save_write(int which, const WCHAR *name, void *data, unsigned int size,
               SaveCheck check, void *work, unsigned int work_size);
// save_write to the save game called name. directory must have room for
// MAX_PATH bytes, and receives the save game's directory. SAVE_NOT_OPENED can
// leave saves_root in directory instead. on arm64 pass the directory listed
// for this save or an empty string for a new save. SAVE_CHANGED asks the
// caller to refresh the list before trying again
int save_game_write(char *directory, const WCHAR *name, void *data,
                    unsigned int size, SaveCheck check, void *work,
                    unsigned int work_size);
// read a file into data, if check is null or accepts the contents. data
// changes only on SAVE_OK. SAVE_NO_MEMORY can leave the file open, and then no
// later write or read can open it
int save_read(int which, const WCHAR *name, void *data, unsigned int size,
              SaveCheck check, void *work, unsigned int work_size);
// mount the drives for OTHER_TITLE_ID before reading. SAVE_FILE_TITLE selects
// the title file. SAVE_FILE_GAME selects save number index + 1, with index
// starting at zero
#ifdef NGB_ARM64
__declspec(nothrow)
#endif
int save_read_other_title(int which, int index, void *data, unsigned int size,
                          SaveCheck check, void *work, unsigned int work_size);
// save_read of the save game in directory. a null one gives SAVE_NOT_FOUND.
// on arm64 a save that another session has replaced gives SAVE_IO_FAILED, and
// both failures update the rows of save_slots
int save_game_read(const char *directory, void *data, unsigned int size,
                   SaveCheck check, void *work, unsigned int work_size);
// count saved games on saves_root. return -1 for an empty list or a failed
// search
int save_game_count(void);
// free memory from save_heap_new. it does nothing when save_heap is null
void save_heap_free(void *memory);
// allocate an array of count Ts on save_heap. it returns null when save_heap
// is null or full. a T that needs more than 32-byte alignment doesn't get it
template <class T> __forceinline T *save_heap_new(unsigned int count)
{
    if (!save_heap) {
        return 0;
    }
    unsigned int alignment = 1;
    while (alignment < __alignof(T) && alignment < 32) {
        alignment <<= 1;
    }
    return (T *)heap_alloc(save_heap, count * sizeof(T), alignment);
}

#endif
