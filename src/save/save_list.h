// saved games on the hard disk, indexed by slot
#ifndef SAVE_SAVE_LIST_H
#define SAVE_SAVE_LIST_H
#include <windef.h>
#include <winnt.h>
#include <xbox.h>
#include "save/system_save.h"

// file sizes in bytes
#define SAVED_GAME_FILE_SIZE 0x174a8
#define SYSTEM_SAVE_FILE_SIZE 0x550
// disk space is reported in blocks of this many bytes
#define SAVE_BLOCK_SIZE 0x4000
// overhead per save
#define SAVED_GAME_EXTRA_BLOCKS 2

// round the file size up to a cluster boundary before counting blocks.
// cluster is a byte count and must be nonzero
inline unsigned int saved_game_blocks(unsigned int cluster)
{
    return (SAVED_GAME_FILE_SIZE + cluster - 1) / cluster * cluster /
               SAVE_BLOCK_SIZE +
           SAVED_GAME_EXTRA_BLOCKS;
}

#define SAVE_LIST_EMPTY (-1) // the result of a slot with no save game
// save_list_write_new found no disk space. SAVE_IO_FAILED is the same number
#define SAVE_LIST_NO_ROOM (-5)

// a slot's save game. its name begins with the slot's number, from 1
struct SaveListEntry {
    char directory[MAX_PATH];
    WCHAR name[MAX_GAMENAME];
    // the SAVE_ result of its last read or write, or SAVE_LIST_EMPTY
    int result;
};

struct SaveList {
    HANDLE thread; // the thread save_list_read_start started
    struct SaveListEntry entries[SAVE_SLOTS];
    int status; // what save_list_write_new or _over last returned
};

extern struct SaveList save_slots; // the only SaveList

#ifdef NGB_ARM64
int save_space_for_new(void);

// another session can store other saves under a list that is shown. return
// whether name's slot shows the save in directory, or shows none
bool save_list_shows(const WCHAR *name, const char *directory);
// the next two read all they need before they change what the player sees. a
// failed read changes nothing and returns false

// after a stale load, show what the listed slots hold now. a save in a slot
// that shows none stays unlisted, and the order stays
bool save_list_update_rows(void);
// after a write conflict, list all saves again and update the order
bool save_list_rebuild(void);
#endif

// clear the list and start a worker to read saves and summaries, update
// slot order and selection, and check the other title's difficulty unlocks.
// the worker changes system_save in memory only.
//
// wait for list->thread before any other save I/O. the worker owns list,
// save_summaries, saved_game_copy, system_save and save_heap until it exits
void save_list_read_start(SaveList *list);
// requires an empty slot. append the first free slot to save_order on
// success and return SAVE_OK. insufficient space returns SAVE_LIST_NO_ROOM.
// a failed write returns SAVE_LIST_EMPTY, except a slot conflict on arm64
// returns SAVE_CHANGED
int __stdcall save_list_write_new(SaveList *list);
// delete the old save before writing. a failed deletion goes unreported
// and can leave two saves in the slot. return the write result, except
// that a failed write to an empty slot returns SAVE_LIST_EMPTY
//
// on arm64 one transaction replaces the old save. a failed write leaves it and
// the list's entry as they were
int __stdcall save_list_write_over(SaveList *list, int slot);

// storage_notice's kinds. the first two show the same text
#define STORAGE_NOTICE_NO_SAVES 0 // the title has no save games
#define STORAGE_NOTICE_SOME_SAVES 1 // it has some
#define STORAGE_NOTICE_NONE 2 // show nothing, and return

// tell the player that the disk is `needed` blocks short, until PAD_A is
// pressed. PAD_B stops the sound system and launches the dashboard, to make
// room for total blocks. if the launch fails, it returns with the sound
// stopped. call it from a task
void storage_notice(unsigned char kind, int total, int needed);

#endif
