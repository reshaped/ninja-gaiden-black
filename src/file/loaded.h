// loaded_files tracks files that stay in memory across loads
#ifndef FILE_LOADED_H
#define FILE_LOADED_H
#include "file/address.h"

// each loaded_files slot holds a file or marks the start of a load buffer.
// buffers end at the start of the next buffer unless noted
enum LoadedFileIndex {
    LOADED_BOTTOM = 0, // the start of all the memory files load into
    // the buffer that LOADED_DATA_FILE to LOADED_INSTALL_LISTS load into
    LOADED_STEP_FILES = 1,
    LOADED_DATA_FILE = 2, // a DataFile (game/data_file.h)
    LOADED_SOUND_TABLE = 3, // a SoundTable (sound/table.h)
    // Item offset per item, or 0 if absent
    LOADED_ITEM_TABLE = 4,
    LOADED_ITEM_CATEGORIES = 5, // an ItemCategoryFile (item/category.h)
    // lists of archives to install (file/install.h), in place of the game's
    // own. it is always null, so the game's own are used
    LOADED_INSTALL_LISTS = 6,
    LOADED_MODEL_BUFFER = 7, // the buffer of LOADED_MODEL_FILE
    // the Model of the meshes that effects, drops, actors and others share
    LOADED_MODEL = 8,
    LOADED_MODEL_FILE = 9, // LOADED_MODEL's ModelFile
    // the buffer of image banks 0 and 1, up to LOADED_COMMON_MOTIONS. the
    // shared files come after the banks, and the bank slots (ui/bank_slots.h)
    // take the buffer's last bytes
    LOADED_IMAGE_BANK_FILES = 10,
    LOADED_IMAGE_BANK_0 = 11, // image bank 0's file
    LOADED_SHARED_FILES = 12, // the images of whichever screen is up
    // the key sets from MOTION_COMMON_FIRST up to MOTION_PARTNER_FIRST
    LOADED_COMMON_MOTIONS = 13,
    // the start of the files of play, which run up to the heap's top
    LOADED_PLAY_FILES = 14,
    LOADED_MAP_FILES = 15, // a buffer for each map frame (map/frame.h)
    // LOADED_SCENE_FILES_SIZE bytes. the next place marks the same start
    LOADED_SCENE_FILES = 18,
    // the buffer that player_files_load (map/load_list.h) loads into
    LOADED_PLAYER_FILES = 20,
    // the files of the items in the player's slots: a buffer for each span,
    // from 0 to SLOT_ITEM_SHARED_SPAN
    LOADED_SLOT_ITEM_FILES = 22,
    LOADED_BELOW_HEAP = 26, // ITEM_HAND's files, just below the heap
    // the bottom and the top of the block heap (file/block.h)
    LOADED_HEAP_LOW = 27,
    LOADED_HEAP_HIGH = 28,
    // always empty. loaded_files_split_heap makes two buffers after it, at
    // LOADED_UPPER_BUFFERS + 1 and LOADED_UPPER_BUFFERS + 2
    LOADED_UPPER_BUFFERS = 29,
    LOADED_TOP = 33, // the end of all the memory files load into
    LOADED_FILES = 34
};

// item slots through SLOT_ITEM_OWN_SPAN_LAST each have a separate buffer with
// the same index as the slot. later slots share SLOT_ITEM_SHARED_SPAN
#define SLOT_ITEM_OWN_SPAN_LAST 2
#define SLOT_ITEM_SHARED_SPAN (SLOT_ITEM_OWN_SPAN_LAST + 1)

// sizes in bytes
#define LOADED_HEAP_SIZE 0x173e000 // the whole heap's, before any split
#define LOADED_SCENE_FILES_SIZE 0x8a000
#define LOADED_MAP_FILE_SIZE 0x9d800 // each map frame's

#define IMAGE_BANK_0_FILE 0x644
#define IMAGE_BANK_1_FILE 0x645
#define COMMON_MOTIONS_FILE 0x4d

// only data and the end of LOADED_IMAGE_BANK_0 are read
struct LoadedFile {
#ifdef __cplusplus
    bool loaded;
#else
    unsigned char loaded;
#endif
    char pad_1[3];
    void *data; // the file, LOADED_MODEL's Model or the start of a buffer
    FileAddress end; // the address of the byte after the file
    int size;
};

#ifdef __cplusplus
extern "C" {
#endif
extern struct LoadedFile loaded_files[LOADED_FILES];
#ifdef __cplusplus
}
#endif

#define LOAD_STEPS 9
#define LOAD_STEP_START 0
#define LOAD_STEP_WAITING 1 // what the step queued isn't done yet
#define LOAD_STEP_DONE 2
// the step load_step_run runs next, or LOAD_STEPS once the last is done
extern unsigned char load_step_current;
extern unsigned char load_step_state; // a LOAD_STEP_ state

#ifdef __cplusplus

inline FileAddress file_heap_low(void)
{
    return (FileAddress)loaded_files[LOADED_HEAP_LOW].data;
}
inline FileAddress file_heap_high(void)
{
    return (FileAddress)loaded_files[LOADED_HEAP_HIGH].data;
}

// empty every place and lay the buffers out in system_state.blocks[0]
// (system/main.h). call it once, before anything loads
void loaded_files_lay_out(void);

// how many bytes of the heap's top loaded_files_split_heap gives to the buffers
// at LOADED_UPPER_BUFFERS + 1 and LOADED_UPPER_BUFFERS + 2
#define HEAP_SPLIT_KEEP 0 // the heap stays as the last split left it
#define HEAP_SPLIT_LARGE 1 // 0xfa000 and 0x600000
#define HEAP_SPLIT_SMALL 2 // 0 and 0x7d000
// release every block from LOADED_PLAY_FILES to the heap's top, kept or not,
// while the calling task waits. then split the heap as mode, a HEAP_SPLIT_,
// says. a new split replaces the last
void loaded_files_split_heap(unsigned short mode);

// release the old files and stop playback before loading the directory, common
// bank and files from LOADED_DATA_FILE through LOADED_MODEL_FILE. stop drawing
// from LOADED_MODEL first. difficulty_for_loads selects files through
// LOADED_ITEM_CATEGORIES
//
// callers pass null for online_directory. supplying a string requires an open
// ONLINE_ARCHIVE_PARTITION, loads LOADED_INSTALL_LISTS and selects
// INSTALL_MODEL_FILE

// run every load step, then load the texts and the font map. the calling task
// waits
void load_steps_run(const char *online_directory);
// start with load_step_current at 0 and load_step_state at LOAD_STEP_START. run
// one step per call and yield between calls so the loads can advance. return
// true after the final step
bool load_step_run(const char *online_directory);
// load image banks 0 and 1, and start LOADED_SHARED_FILES after them. the
// calling task waits. a bank that fails to load isn't reported, and its
// ImageBank.in_use (ui/image_bank.h) is set even so
void image_bank_files_load(void);
// load COMMON_MOTIONS_FILE. the calling task waits
void common_motions_load(void);

#endif

#endif
