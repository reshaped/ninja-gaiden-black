// the load task processes one request at a time. each request loads or releases
// file blocks. records track which owner requested each load
#ifndef FILE_LOAD_H
#define FILE_LOAD_H

#include "file/block.h"
#include "file/list.h"

// blocks default to unkept, unbound and recorded, with only the keys listed
// below. all requests except RELOAD_RANGE use file_list_order
//
// list loads skip retained files and need one contiguous gap. except for
// LOAD_LIST_LOWEST, an entirely resident list skips loading and can leave a
// record unfinished. only LOAD_RESERVE checks for space. on the xbox other
// requests can read into FILE_HEAP_NO_ROOM
//
// only LOAD_LIST and its bound and kept variants handle trailing blocks and
// room. LOAD_RESERVE also respects tail. other requests can read later files
// past their assigned blocks
enum LoadRequestKind {
    LOAD_NONE,
    // load at start unless the file already has a block without owner or scene
    LOAD_FILE,
    // load from start into kept, unrecorded blocks
    LOAD_LIST_AT,
    // release the first block with no owner or scene unless kept
    UNLOAD_FILE,
    UNLOAD_RANGE, // release the unkept blocks from start to end
    // release all blocks in range, including kept blocks. reload in list order
    // and keep the new blocks
    RELOAD_RANGE,
    // keep the list in the lowest gap. never queued
    LOAD_LIST_LOWEST,
    LOAD_LIST, // place the list, as blocks of owner and map
    LOAD_BOUND_LIST, // LOAD_LIST, bound to map
    // keep a map block unless a block with no owner or scene holds the file.
    // never queued
    LOAD_FILE_PLACED,
    UNLOAD_OWNER, // release owner's unkept blocks
    // allocate near the owner. each unrecorded block carries owner, scene and
    // map
    LOAD_LIST_NEAR_OWNER,
    // release the owner's unrecorded blocks for this scene, including kept
    // ones. skip files that file_list_drop_resident removes for this owner with
    // no scene
    UNLOAD_LIST,
    LOAD_KEPT_LIST, // LOAD_LIST as kept blocks, of scene too
    LOAD_KEPT_BOUND_LIST, // LOAD_KEPT_LIST, bound to map
    UNLOAD_SCENE, // release scene's unkept blocks
    // reserve only the tail. keep it bound to the map with no file. skip if the
    // heap is full
    LOAD_RESERVE,
    LOAD_REQUEST_KINDS
};

enum LoadRequestState {
    LOAD_RUNNING,
    LOAD_QUEUED,
    LOAD_DELAYED, // becomes LOAD_QUEUED at its turn. nothing sets it
    LOAD_FREE
};

struct LoadRequest {
    struct FileList files;
    FileAddress start;
    FileAddress end;
    int kept; // 0 in every request
    unsigned short owner;
    unsigned short scene;
    unsigned short file;
    unsigned short map;
    char state; // a LoadRequestState
    unsigned char kind; // a LoadRequestKind
};

#define LOAD_REQUESTS 32

// head runs next. tail takes the next insertion
struct LoadQueue {
    struct LoadRequest requests[LOAD_REQUESTS];
    unsigned char head;
    unsigned char tail;
};

// block being added or released. fields mirror FileBlock
struct Load {
    FileAddress start;
    FileAddress end;
    FileAddress trail; // set as the block is added
    int size;
    int trail_size; // the bytes of the trailing block, or 0
    unsigned short owner;
    unsigned short scene;
    unsigned short file;
    unsigned short map;
    unsigned short bound_map;
    char active; // 0 for no load
    char kind; // the request's LoadRequestKind, or LOAD_NONE for a reserve
    char kept;
    char unrecorded;
};

enum LoadRecordState { LOAD_RECORD_FREE, LOAD_RECORD_BEGUN, LOAD_RECORD_DONE };

// releasing a block frees the record with the same keys. if two complete
// records differ only by map, release the later entry
struct LoadRecord {
    unsigned short scene;
    unsigned short owner;
    char state; // a LoadRecordState
    // releasing any fileless block with the same keys frees this reserve record
    char reserve_only;
    unsigned short map;
    unsigned short bound_map; // the map the blocks are bound to, or MAP_NONE
};

#define LOAD_RECORDS 10

#ifdef __cplusplus
extern "C" {
#endif
extern struct LoadQueue load_queue;
// clear and fill before queueing. each request takes a copy
extern struct FileList load_list;
extern struct Load load_current;
// trailing block for load_current
extern struct Load load_trail;
extern struct LoadRecord load_records[LOAD_RECORDS];
#ifdef __cplusplus
}
#endif

#define LOAD_QUEUE_TASK 15 // load_queue_task's index in tasks

#ifdef __cplusplus

// release all blocks and clear requests, lists, row choices and load records.
// run load_queue_run each step thereafter
void load_queue_task(void);
// advance the head request once. loads take several steps
void load_queue_run(void);
// cancel all requests and reads. clear load_list and release matching
// unrecorded blocks in the heap, including kept blocks and one starting exactly
// at the heap top. always returns 1
int load_queue_abort(void);
// cancel heap loads and releases, aborting the active load if needed. always
// returns 1. even an empty queue can clear load_list and cancel all reads
//
// keep UNLOAD_FILE, UNLOAD_LIST and LOAD_LIST_NEAR_OWNER. a later UNLOAD_LIST
// with the same list cancels LOAD_LIST_NEAR_OWNER unless it is first or the
// queue is full. removing the head of a full queue stalls it until the next
// request
int load_queue_cancel_heap(void);
// close gaps after the head and keep only the last duplicate request. both
// operations fail if the queue was full before cancellation
void load_queue_compact(void);
// true for queued or active requests
bool load_queue_busy(void);
inline bool load_queue_busy_inline(void)
{
    for (int i = 0; i < LOAD_REQUESTS; i++) {
        if (load_queue.requests[i].state != LOAD_FREE) {
            return true;
        }
    }
    return false;
}

// return 1 on success or 0 if full. list requests copy load_list. omitted keys
// default to none
//
// end is unchecked. load_queue_file and load_queue_list_at use it only to
// decide whether load_queue_cancel_heap can cancel the request
int load_queue_file(unsigned short file, FileAddress start, FileAddress end);
int load_queue_list_at(FileAddress start, FileAddress end);
int load_queue_unload_file(unsigned short file);
int load_queue_unload_range(FileAddress start, FileAddress end);
int load_queue_reload_range(FileAddress start, FileAddress end);
int load_queue_list(unsigned short map, unsigned short owner);
int load_queue_bound_list(unsigned short map, unsigned short owner);
int load_queue_unload_owner(unsigned short owner);
int load_queue_list_near_owner(unsigned short map, unsigned short owner);
int load_queue_unload_list(unsigned short owner);
int load_queue_kept_list(unsigned short scene, unsigned short map,
                         unsigned short owner);
int load_queue_kept_bound_list(unsigned short scene, unsigned short map,
                               unsigned short owner);
int load_queue_unload_scene(unsigned short scene);
// round the reserve up to FILE_BLOCK_ALIGN bytes
int load_queue_reserve(int size, unsigned short map, unsigned short owner);
// use map_current and scene_current
int load_queue_list_near_owner_here(unsigned short owner);
// use scene_current
int load_queue_unload_list_here(unsigned short owner);
// append the map row and queue RELOAD_RANGE. return 0 for a missing row or 1
// even if the queue is full. requires a loaded data file
int load_queue_map_row(unsigned short map, FileAddress start, FileAddress end);

// ignore FILE_KEY_NONE
void load_list_add(unsigned short file);
// file_list_add_stage_row on load_list, for stage's chosen row
void load_list_add_stage_row(unsigned short stage, int trail);
// the same for a row given by its index, or for ROW_CHOSEN
void load_list_add_stage_row_at(unsigned short stage, int trail,
                                unsigned char row);

// free request and empty it
void load_request_reset(LoadRequest *request);
// make load inactive and empty it
void load_reset(Load *load);
// make the file that load has read ready for use, by its kind
// (file/directory.h). nothing reads the result
unsigned char load_relocate(Load *load);

void load_records_reset(void);
// discard unfinished load records
void load_records_drop_begun(void);
// clear unfinished records and start a new one unless already complete. ignore
// FILE_KEY_NONE and leave the load unrecorded if all slots are taken
void load_record_begin(unsigned short map, unsigned short bound_map,
                       unsigned short scene, unsigned short owner,
                       char reserve_only);
// mark the load complete. skip FILE_KEY_NONE owners and loads that need a new
// record when none is free
void load_record_finish(unsigned short map, unsigned short bound_map,
                        unsigned short scene, unsigned short owner,
                        char reserve_only);
// free every record of a released block's keys
void load_record_release(unsigned short bound_map, unsigned short scene,
                         unsigned short owner, char reserve_only);
// whether a load for owner in map is recorded as done, of any scene. a
// reserve_only of 1 asks for a reserve's record, and 0 for any other
bool load_record_done(unsigned short owner, char reserve_only,
                      unsigned short map);
// load_record_done for a load of no scene
bool load_record_done_without_scene(unsigned short owner, char reserve_only,
                                    unsigned short map);
// the map of owner's first record that isn't a reserve's, or MAP_NONE
unsigned short load_record_map(unsigned short owner);

#endif

#endif
