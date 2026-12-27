// entering a stream area loads stages ahead of the player. entering a preload
// box loads the destination map in the other frame
#ifndef MAP_STREAM_H
#define MAP_STREAM_H
#include "collision/box.h"
#include "file/load.h"
#include "math/matrix.h"
#include "math/vector.h"

#define STREAM_AREAS 64
// a free slot holds STAGE_ID_NONE
#define AREA_STAGES 5
// reserve space without loading files. play waits until the reservation
// succeeds or the loader gives up
#define AREA_STAGE_WAITED 1

// subtract the corner from a world point, then apply inverse to test against
// the box dimensions
struct StreamArea {
    Matrix rotation; // about y, x and z by angles, in the current frame
    Matrix inverse; // rotation's inverse
    AxisBox extent;
    Vector angles; // in degrees, in the map
    unsigned short stages[AREA_STAGES];
    unsigned char count; // zero ends the table
    // only neighbour_areas set the two fields below
    unsigned char flags[AREA_STAGES]; // each stage's, AREA_STAGE_WAITED or 0
    // use MAP_NONE for the current map. LINK_NEXT_CHAPTER releases a loaded
    // stage and never loads a new one
    unsigned short maps[AREA_STAGES];
};

typedef void (*MapPreloadStep)(void);
// return the next step or NEIGHBOUR_STEPS to restart
typedef unsigned char (*StagePreloadStep)(void);

// neighbour areas load stages from any map in the background. stage areas pause
// play to load stages from the current map
extern StreamArea neighbour_areas[STREAM_AREAS];
extern StreamArea stage_areas[STREAM_AREAS];

#define MAP_PRELOAD_STEPS 6
#define MAP_PRELOAD_STEP_TAKE 0 // it waits for a request
#define MAP_PRELOAD_START 0
#define MAP_PRELOAD_WAITING 1
#define MAP_PRELOAD_DONE 2 // go on to the next step
extern MapPreloadStep map_preload_steps[MAP_PRELOAD_STEPS];
extern unsigned char map_preload_step; // the index of the step it is at
extern unsigned char map_preload_step_state;

#define PRELOAD_REQUEST_NONE 0
#define PRELOAD_REQUEST_EVENT 1
#define PRELOAD_REQUEST_SCENE 2 // scene location
#define PRELOAD_REQUEST_BOX 3 // player entered a preload box

// heap reserve in bytes. zero uses the map's default
extern int preload_request_reserve;
// a stage to load and build with the map, or STAGE_ID_NONE
extern unsigned short preload_request_stage;
extern unsigned short preload_request_scene; // SCENE_NONE for no scene
extern unsigned short preload_request_map;
// the exit the map is entered by, as in FollowedLink (map/link.h)
extern unsigned short preload_request_exit;
extern unsigned char preload_request_kind; // a PRELOAD_REQUEST_ kind
// bit 1 << family excludes that family's files from preloading
extern unsigned char preload_request_family_mask;

// load one neighbouring stage at a time
#define NEIGHBOUR_STEP_TAKE 0 // wait for a queued stage
#define NEIGHBOUR_STEP_RELEASE 1 // release unwanted stages
#define NEIGHBOUR_STEP_WAIT_RELEASE 2
#define NEIGHBOUR_STEP_QUEUE 3
#define NEIGHBOUR_STEP_WAIT_LOAD 4
#define NEIGHBOUR_STEP_FINISH 5
#define NEIGHBOUR_STEPS 6
#define AREA_STAGE_STEPS 6
// only the neighbour steps run through this table
extern StagePreloadStep stage_preload_steps[NEIGHBOUR_STEPS + AREA_STAGE_STEPS];
extern unsigned char neighbour_step;

// stage, map and flag arrays share an index in each list

// last matching area in table order. keep its list after the player leaves
extern unsigned short neighbour_wanted_stages[AREA_STAGES];
extern unsigned short neighbour_wanted_maps[AREA_STAGES];
extern unsigned char neighbour_wanted_flags[AREA_STAGES];
// play waits while the queue contains an AREA_STAGE_WAITED entry
extern unsigned short neighbour_queue_stages[AREA_STAGES];
extern unsigned short neighbour_queue_maps[AREA_STAGES];
extern unsigned char neighbour_queue_flags[AREA_STAGES];
// failed allocations also count as loaded. retry only after the player has left
// all neighbour areas
extern unsigned short neighbour_loaded_stages[AREA_STAGES];
extern unsigned short neighbour_loaded_maps[AREA_STAGES];
extern unsigned char neighbour_loaded_flags[AREA_STAGES];
// the stage being loaded, or STAGE_ID_NONE
extern unsigned short neighbour_pending_stage;
extern unsigned short neighbour_pending_map;
extern unsigned char neighbour_pending_flag;

// script_stages overrides the player's stage areas while nonempty
extern unsigned short area_stages[AREA_STAGES];
// all entries use MAP_NONE to select the current map
extern unsigned short area_stage_maps[AREA_STAGES];
// pass stages between loading steps
extern unsigned short area_stages_listed[AREA_STAGES];
// event or scene override
extern unsigned short script_stages[AREA_STAGES];
extern unsigned char player_in_stage_area;
extern unsigned char player_was_in_stage_area;
extern unsigned char unread_94660a; // only ever 0
// 0 while an event keeps the stream from testing its boxes and areas
extern unsigned char stream_tests_on;

// check exits and start nearby loads. return true if the map changed. runs on a
// task and can cancel other queued heap loads
bool stream_step(void);
// restart both loaders. discard requests, lists, the preload, followed_link,
// map_switch and snapshot_script_stages
void stream_reset(void);
// restart neighbour loading and clear area and neighbour lists. preserve
// script_stages. restarting an active load cancels the heap queue
void stream_lists_clear(void);
// hold play under the loading screen until no flagged stages remain queued. run
// on a task and call load_cover_end afterward
void stream_wait_flagged(void);

// call after map_space_reset with the current map's non-null space section
void stream_areas_load(const unsigned int *commands);
// apply the current frame transform to every area and link box
void stream_areas_rebase(void);
// list area stages and return true if an area matched or a script supplied
// stages. during scenes, with tests disabled or without a player, return false
// without changing the list
bool stage_areas_list(void);
// load required stages on a task with play paused. retain the player's stage
// and any the map keeps. update on map start, inside a stage area and for one
// step after leaving
void area_stages_update(void);

// all steps except area_stages_wanted return true

// unused. area_stages_update repeats this check directly
unsigned char area_stages_wanted(void);
// release file blocks for unwanted stages except the player's and any the map
// keeps
bool area_stages_collect_unwanted(void);
bool area_stages_release_listed(void);
// load and list missing stages
bool area_stages_load_wanted(void);
// retain file blocks for listed stages
bool area_stages_keep_listed(void);
bool area_stages_build_listed(void);

// script_stages_add's results
#define SCRIPT_STAGE_FULL 0
#define SCRIPT_STAGE_PRESENT 1
#define SCRIPT_STAGE_ADDED 2
unsigned char script_stages_add(unsigned short stage);
// take stage out of script_stages, and return whether it was there
bool script_stages_remove(unsigned short stage);
// empty script_stages, and return whether it held any stage
bool script_stages_clear(void);

// neighbour preload steps. stream.cpp handles NEIGHBOUR_STEP_QUEUE
unsigned char neighbour_step_take(void);
unsigned char neighbour_step_release(void);
unsigned char neighbour_step_wait_release(void);
unsigned char neighbour_step_wait_load(void);
unsigned char neighbour_step_finish(void);
// drop the pending stage once unwanted, and cancel the heap's queued loads
void neighbour_pending_drop_unwanted(void);
// unload a stage's files and end it, unless it is one the map keeps
void stage_release_unless_kept(unsigned short stage);

// look up a link for an event or preload box. missing links clear the request.
// a MAP_NONE key or a link beyond the last chapter still requests MAP_NONE
void preload_request_find(unsigned short key, bool from_event);
// forget the map in preload, but keep its queued loads and map_preload_step
void preload_reset(void);
// forget the previous preload after the inventory closes. no key is requested
void preload_map_key_take(void);

// advance *at even on failure. all outputs are optional and left alone past the
// last record
inline bool load_record_next(int *at, char *state, unsigned char *reserve_only,
                             unsigned short *map, unsigned short *owner)
{
    bool result;
    if (*at >= LOAD_RECORDS) {
        result = false;
    } else {
        LoadRecord *record = &load_records[*at];
        if (0 != state) {
            *state = record->state;
        }
        if (0 != reserve_only) {
            *reserve_only = record->reserve_only;
        }
        if (0 != map) {
            *map = record->map;
        }
        if (0 != owner) {
            *owner = record->owner;
        }
        result = true;
    }
    (*at)++;
    return result;
}

#endif
