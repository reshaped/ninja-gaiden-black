// most loaded files occupy blocks in the heap between file_heap_low and
// file_heap_high
#ifndef FILE_BLOCK_H
#define FILE_BLOCK_H
#include "file/address.h"

#include "map/map.h"

struct ModelFile;
struct SoundBank;
struct Stage;
struct Unit;

// blocks use the stage ID as owner, except movie buffers, which use
// MOVIE_PLACES_OWNER (game/mode_files.h). FILE_KEY_NONE marks an absent owner,
// scene or file. MAP_NONE marks an absent map. FILE_KEY_ANY matches any owner,
// scene or file in a search
#define FILE_KEY_NONE 0xffff
#define FILE_KEY_ANY 0xfffe

// a block holds a file, trailing space for a file or list (file/list.h), or
// space reserved by LOAD_RESERVE or file_heap_reserve
struct FileBlock {
    FileAddress start;
    FileAddress end; // the address past the last byte
    int size;
    // the start of its file's trailing block, or 0 for none
    FileAddress trail;
    unsigned short owner;
    unsigned short scene;
    unsigned short file;
    unsigned short map;
    // the map the block is bound to, or MAP_NONE. a bound block is found for
    // any owner whose load record (file/load.h) is of that map
    unsigned short bound_map;
    char used;
    // nonzero to spare the block from UNLOAD_FILE, UNLOAD_RANGE, UNLOAD_OWNER
    // and UNLOAD_SCENE (file/load.h), and from the heap when it needs room
    char kept;
    // nonzero if the load skips record creation (file/load.h)
    char unrecorded;
    char pad_1d[3];
};

#define FILE_BLOCKS 255
#define FILE_BLOCK_NONE FILE_BLOCKS // the index of no block
// returned by file_heap_place functions when no gap fits
#define FILE_HEAP_NO_ROOM 0xffffffff
// round file blocks, list tails and reserves to FILE_BLOCK_ALIGN. models,
// trailing blocks and complete lists use FILE_PAGE_ALIGN
#define FILE_BLOCK_ALIGN 0x800
#define FILE_PAGE_ALIGN 0x1000

// a block as saved_game's kept_blocks records it (save/saved_game.h)
struct KeptBlock {
    unsigned short owner;
    unsigned short file;
};

#ifdef __cplusplus
extern "C" {
#endif
extern struct FileBlock file_blocks[FILE_BLOCKS];
#ifdef __cplusplus
}
#endif
// 1 from file_blocks_sort until a block is added or released
extern char file_blocks_sorted;

#ifdef __cplusplus

struct Load;

inline void file_block_reset(FileBlock *block)
{
    block->used = 0;
    block->kept = 0;
    block->unrecorded = 0;
    block->map = MAP_NONE;
    block->bound_map = MAP_NONE;
    block->owner = FILE_KEY_NONE;
    block->scene = FILE_KEY_NONE;
    block->file = FILE_KEY_NONE;
    block->start = 0;
    block->end = 0;
    block->size = 0;
    block->trail = 0;
}

// a search looks at the used blocks that lie wholly from low to high. a low or
// a high of 0 sets no limit

// first block for owner, scene and file, or FILE_BLOCK_NONE. a nonzero kept
// limits the search to kept blocks
unsigned char file_block_find(FileAddress low, FileAddress high,
                              unsigned short owner, unsigned short scene,
                              unsigned short file, char kept);
// file_block_find for a block bound to the map of owner's load record
unsigned char file_block_find_bound(unsigned short owner, char kept,
                                    FileAddress low, FileAddress high,
                                    unsigned short scene, unsigned short file);
// return the size of the block with no owner or scene. start and end are
// optional. a miss returns 0 and clears both outputs. FILE_KEY_NONE returns 0
// without touching either
int file_range(unsigned short file, FileAddress *start, FileAddress *end);
// file_range for file's kept block of any owner and scene
int file_range_kept(unsigned short file, FileAddress *start, FileAddress *end);
// the game's inline version of file_range
// @hack link: use __forceinline instead of plain inline to keep the callers'
// code in place. file_range, the load steps (file/loaded.h), mode_files_load,
// image_bank_files_load and prompt_file_load all inline it
__forceinline int file_range_inline(unsigned short file, FileAddress *start,
                                    FileAddress *end)
{
    int size = 0;
    if (file == FILE_KEY_NONE) {
        return 0;
    }
    unsigned char i =
        file_block_find(0, 0, FILE_KEY_NONE, FILE_KEY_NONE, file, 0);
    // @hack spelling: test 0 != start and 0 != end instead of testing start and
    // end directly
    if (0 != start) {
        *start = 0;
    }
    if (0 != end) {
        *end = 0;
    }
    if (i != FILE_BLOCK_NONE) {
        if (0 != start) {
            *start = file_blocks[i].start;
        }
        if (0 != end) {
            *end = file_blocks[i].end;
        }
        size = file_blocks[i].size;
    }
    return size;
}
// lowest address for this file kind or 0 on a miss. FILE_KIND_ANY includes
// blocks without files. a specific kind can also select a fileless block by
// reading the byte before the directory's file array
FileAddress file_of_kind_address(unsigned char kind, FileAddress low,
                                 FileAddress high);
// the start of the lowest block that holds file, or 0
FileAddress file_address(unsigned short file, FileAddress low,
                         FileAddress high);
// file_of_kind_address over the buffer that holds a map frame's map file.
// frame is 0 or 1 (map/frame.h)
FileAddress map_file_of_kind_address(unsigned char frame, int kind);

// the next four functions search kept blocks for a file. first try the owner's
// blocks in any scene, then blocks with no owner or scene, then blocks bound to
// the map in the owner's load record. FILE_KEY_NONE accepts any owner. a unit's
// owner is its stage

// fill null file pointers from blocks between low and high. use the selected
// row for this unit kind or its first row by default (file/rows.h). missing
// files leave pointers null. model and second_model use model_acquire
// (model/model.h)
void unit_files_bind_between(Unit *unit, FileAddress low, FileAddress high);
// write the unit's file addresses, using null for missing blocks. pass null for
// unwanted outputs. a missing row leaves every output unchanged
void unit_file_addresses(Unit *unit, FileAddress low, FileAddress high,
                         ModelFile **file, ModelFile **model_file,
                         ModelFile **second_model_file, ModelFile **motion_file,
                         SoundBank **sound_bank);
// bind the stage row regardless of address. if the stage has no model yet, set
// collision_address to the start of the model file's trailing block or 0
void stage_files_bind(Stage *stage);
// the start of the block that holds one file of a unit kind's rows
// (file/rows.h), wherever it lies. row is an index: 0 is the first row, not the
// chosen one. column is a UnitRowColumn. it returns 0 for no row and for no
// block
FileAddress kind_file_address(unsigned short owner, unsigned char family,
                              unsigned short kind, unsigned char row,
                              unsigned char column);

// address of the first file in the map row, kept or not, or 0 on a miss. only
// blocks with no owner and no scene qualify
FileAddress map_row_file_address(unsigned short map);

// the next nine functions always return 1

// keep every block that lies wholly from low to high, or stop keeping it where
// kept is 0. a high of 0 marks nothing
int file_blocks_set_kept_in_range(FileAddress low, FileAddress high, char kept);
// keep, or stop keeping, every block of owner. FILE_KEY_NONE marks nothing
int file_blocks_keep_owner(unsigned short owner);
int file_blocks_unkeep_owner(unsigned short owner);
// stop keeping every block of scene
int file_blocks_unkeep_scene(unsigned short scene);
// for each file of load_list (file/load.h), keep owner's first block of no
// scene that holds it, if that block is unrecorded. an owner of FILE_KEY_ANY is
// any owner
int file_blocks_keep_listed(unsigned short owner);
// for each file of load_list, stop keeping owner's first kept block of no scene
// that holds it, if that block is unrecorded
int file_blocks_unkeep_listed(unsigned short owner);
// apply the same changes to scene_current, including recorded blocks
int file_blocks_keep_listed_here(unsigned short owner);
int file_blocks_unkeep_listed_here(unsigned short owner);
// release every block that starts in the heap or at its top, kept or not
int file_heap_release_all(void);
// save kept, unrecorded heap blocks in saved_game.kept_blocks. more than
// KEPT_BLOCKS entries will overrun the array on the xbox. arm64 leaves out the
// ones that kept_files_load would not read either
void kept_blocks_record(void);

// put the used blocks first, by start
void file_blocks_sort(void);
// whether size fits in the heap, below its blocks or above them. it releases
// nothing. it answers true for any size while no block lies in the heap, and
// while a file lies above the heap, as in MODE_MISSION_PLAY (game/mode.h)
bool file_heap_has_room(unsigned int size);
// true if a recorded block belonging to owner touches either end of the heap
bool file_heap_owner_at_edge(unsigned short owner);

// the file_heap_place functions return the start of a gap large enough for size
// bytes. if none fits, release all unkept heap blocks and retry once before
// returning FILE_HEAP_NO_ROOM. with no blocks in use, the search finds no gap

// search downward only if size fits above the heap blocks but not below them.
// otherwise search upward. with_bound at 0 excludes bound blocks from that test
FileAddress file_heap_place(char with_bound, unsigned int size);
// search up from the heap's bottom
FileAddress file_heap_place_lowest(unsigned int size);
// search from the end of the heap nearer owner's blocks. only recorded and
// unbound blocks that start above the heap's bottom count as owner's. an owner
// with none finds no gap
FileAddress file_heap_place_near_owner(unsigned short owner, unsigned int size);
// reserve size bytes rounded up to FILE_BLOCK_ALIGN. keep the block for owner,
// bind it to map and leave the file empty. return the start address or 0 if the
// heap is full. no load request may be active (file/load.h)
FileAddress file_heap_reserve(unsigned int size, unsigned short map,
                              unsigned short owner);

// add the block that load describes, unless its size is 0. it returns false for
// a load that isn't active. an entry of file_blocks must be free
bool file_block_add(Load *load);
// unloading releases groups and stops bank channels. stage-handled models
// notify the owner's released handler first. model users are removed only in
// MAP_STATE_STARTED and MAP_STATE_RUNNING
//
// second_model and pointers into other file types can still reference released
// data
void file_block_unload(FileBlock *block);
// unload block's file, free the block's load records and empty the block
void file_block_release(FileBlock *block);

#endif

#endif
