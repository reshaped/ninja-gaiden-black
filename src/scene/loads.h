// file and stage loading for scripted scenes
#ifndef SCENE_LOADS_H
#define SCENE_LOADS_H
#include "file/list.h"

// use the stage reserve from the map file
#define STAGE_FILE_RESERVE 0

// save scene unit files while load_list holds stage files. preload_stage_queue
// and scene_stages_load copy them back before queueing the requested stage
extern "C" struct FileList load_list_kept;

// update room assignments without changing the camera or music. reset unit
// trails, cloth and effects, clear both load lists and set MAP_STATE_STARTED
void scene_units_reset(void);

// scene_ready and scene_place_load assume scene < scene_count. both overwrite
// load_list and may also overwrite load_list_kept when the scene names a map

// ready when all scene and stage files are resident and the queue is idle.
// on the player's stage, assigning an item to slot 0, 1 or 2 queues its
// files again on every call, so the scene never becomes ready
unsigned char scene_ready(unsigned short scene);
// replace the previous scene's files if any are missing. return true after
// requesting a map preload, or false after queueing the scene's units for
// the player's current stage
bool scene_place_load(unsigned short scene);

// a zero with_ flag skips that family's units

// request a map and stage preload for this scene. save load_list in
// load_list_kept so its files load first. reserve is a byte count or
// STAGE_FILE_RESERVE
void preload_request_set(unsigned short scene, unsigned short map,
                         unsigned short stage, unsigned char with_characters,
                         unsigned char with_objects, unsigned char with_items,
                         int reserve);
// preload_request_set with a reserve of STAGE_FILE_RESERVE
void preload_request_set_file_reserve(unsigned short scene, unsigned short map,
                                      unsigned short stage,
                                      unsigned char with_characters,
                                      unsigned char with_objects,
                                      unsigned char with_items);
// zero hides the piece. ignore unused pieces and unloaded stages
void stage_piece_shown_set(unsigned short stage, unsigned char index,
                           unsigned char value);
// queue stage files and placements from map_current. overwrites load_list
void stage_placements_queue(unsigned short stage);
// filter placements by unit family for this request only
void stage_placements_queue_masked(unsigned short stage,
                                   unsigned char with_characters,
                                   unsigned char with_objects,
                                   unsigned char with_items);
// check stage and placement files for residency. overwrites load_list
bool stage_files_found(unsigned short stage);
// move or remove the stage's units and queue its files for unloading
void stage_files_release(unsigned short stage);
// release the stage. if it appears in script_stages, remove it and refresh
// the area stages. call from a task since the refresh can wait for loads
void stage_files_release_listed(unsigned short stage);

#endif
