// preload boxes request maps. neighbour areas queue individual stages

#include <stddef.h>
#include "event/template.h"
#include "file/block.h"
#include "file/list.h"
#include "file/load.h"
#include "file/loaded.h"
#include "game/boot.h"
#include "map/file.h"
#include "map/frame.h"
#include "map/ids.h"
#include "map/link.h"
#include "map/load.h"
#include "map/load_list.h"
#include "map/map.h"
#include "map/memory.h"
#include "map/room.h"
// @hack link: including switch.h before stream.h preserves the code in
// stage_end_and_move_units and stage_files_release
#include "map/switch.h"
#include "map/stream.h"
#include "map/suspend.h"
#include "math/box.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "menu/request.h"
#include "scene/loads.h"
#include "scene/scene.h"
#include "scene/snapshot.h"
#include "stage/collision.h"
#include "stage/stage.h"
#include "system/compiler.h"
#include "ui/bank_slots.h"
#include "unit/unit.h"

// snapshot the request and the stages the map keeps
struct MapPreload {
    int reserve;
    unsigned short stage;
    unsigned short scene;
    // kept stages. STAGE_ID_NONE means the files were already resident
    unsigned short stages[STAGES];
    unsigned short map; // MAP_NONE while there is no preload
    unsigned short exit;
    unsigned char stage_count; // of stages
    unsigned char family_mask;
};

bool preload_boxes_check(void);
bool exit_boxes_check(void);
bool neighbour_areas_list(void);
bool extent_contains(const Vector *point, const AxisBox *extent,
                     const Matrix *inverse);
void preload_take_request(void);
void preload_map_file_load(void);
void preload_stages_release(void);
void preload_stages_queue(void);
void preload_stage_queue(void);
void preload_stage_build(void);
void preload_request_reset(void);
void neighbour_queue_merge(void);
unsigned char neighbour_step_queue(void);

MapPreloadStep map_preload_steps[MAP_PRELOAD_STEPS] = {
    preload_take_request, preload_map_file_load, preload_stages_release,
    preload_stages_queue, preload_stage_queue,   preload_stage_build,
};

StagePreloadStep stage_preload_steps[NEIGHBOUR_STEPS + AREA_STAGE_STEPS] = {
    neighbour_step_take,
    neighbour_step_release,
    neighbour_step_wait_release,
    neighbour_step_queue,
    neighbour_step_wait_load,
    neighbour_step_finish,
    area_stages_wanted,
    (StagePreloadStep)area_stages_collect_unwanted,
    (StagePreloadStep)area_stages_release_listed,
    (StagePreloadStep)area_stages_load_wanted,
    (StagePreloadStep)area_stages_keep_listed,
    (StagePreloadStep)area_stages_build_listed,
};

unsigned char player_in_preload_box; // at the last step. nothing reads it
unsigned short area_stages_listed[AREA_STAGES];
unsigned char neighbour_step;
unsigned short neighbour_loaded_stages[AREA_STAGES];
unsigned short neighbour_wanted_maps[AREA_STAGES];
unsigned int *other_map_sections[MAP_SECTIONS]; // of the other frame's map
unsigned char map_preload_step_state;
unsigned char neighbour_queue_flags[AREA_STAGES];
unsigned char player_in_stage_area;
unsigned short neighbour_loaded_maps[AREA_STAGES];
unsigned char player_was_in_stage_area;
unsigned short script_stages[AREA_STAGES];
unsigned char neighbour_pending_flag;
unsigned char neighbour_loaded_flags[AREA_STAGES];
unsigned char neighbour_wanted_flags[AREA_STAGES];
unsigned short neighbour_queue_stages[AREA_STAGES];
unsigned short neighbour_wanted_stages[AREA_STAGES];
MapPreload map_preload;
unsigned char player_in_neighbour_area; // at the last step
// the last map preloaded, or MAP_NONE. it isn't asked for again until the
// player has left its box
unsigned short preload_done_map;
int preload_request_reserve;
unsigned short preload_request_stage;
unsigned short preload_request_scene;
unsigned short preload_request_map;
unsigned short preload_request_exit;
unsigned char preload_request_family_mask;
unsigned short neighbour_pending_stage;
// last preloaded map awaiting preload_map_key_take, or MAP_NONE
unsigned short preload_key_map;
unsigned short area_stage_maps[AREA_STAGES];
unsigned short neighbour_queue_maps[AREA_STAGES];
unsigned short area_stages[AREA_STAGES];
unsigned char unread_94660a;
unsigned short neighbour_pending_map;
unsigned char player_in_exit_box; // at the last step. nothing reads it

bool stream_step(void)
{
    map_updating = 1;
    player_in_exit_box = exit_boxes_check();
    bool switched = map_switch_run();
    area_stages_update();
    player_in_preload_box = preload_boxes_check();
    map_preload_steps[map_preload_step]();
    if (map_preload_step_state == MAP_PRELOAD_DONE) {
        map_preload_step++;
        map_preload_step_state = MAP_PRELOAD_START;
        if (map_preload_step >= MAP_PRELOAD_STEPS) {
            map_preload_step = MAP_PRELOAD_STEP_TAKE;
        }
    }
    preload_map_key_take();
    player_in_neighbour_area = neighbour_areas_list();
    if (player_in_neighbour_area) {
        neighbour_queue_merge();
        neighbour_pending_drop_unwanted();
    } else {
        for (int i = 0; i < AREA_STAGES; i++) {
            neighbour_loaded_stages[i] = STAGE_ID_NONE;
            neighbour_loaded_maps[i] = MAP_NONE;
            neighbour_loaded_flags[i] = 0;
        }
    }
    neighbour_step = stage_preload_steps[neighbour_step]();
    if (neighbour_step >= NEIGHBOUR_STEPS) {
        neighbour_step = NEIGHBOUR_STEP_TAKE;
    }
    player_was_in_stage_area = player_in_stage_area;
    map_updating = 0;
    return switched;
}

void stream_reset(void)
{
    for (int i = 0; i < AREA_STAGES; i++) {
        script_stages[i] = STAGE_ID_NONE;
        snapshot_script_stages[i] = STAGE_ID_NONE;
    }
    for (int i = 0; i < AREA_STAGES; i++) {
        area_stages_listed[i] = STAGE_ID_NONE;
        area_stages[i] = STAGE_ID_NONE;
        area_stage_maps[i] = MAP_NONE;
    }
    for (int i = 0; i < AREA_STAGES; i++) {
        neighbour_loaded_stages[i] = STAGE_ID_NONE;
        neighbour_loaded_maps[i] = MAP_NONE;
        neighbour_loaded_flags[i] = 0;
    }
    for (int i = 0; i < AREA_STAGES; i++) {
        neighbour_queue_stages[i] = STAGE_ID_NONE;
        neighbour_queue_maps[i] = MAP_NONE;
        neighbour_queue_flags[i] = 0;
    }
    for (int i = 0; i < AREA_STAGES; i++) {
        neighbour_wanted_stages[i] = STAGE_ID_NONE;
        neighbour_wanted_maps[i] = MAP_NONE;
        neighbour_wanted_flags[i] = 0;
    }
    preload_request_reset();
    map_preload_step = MAP_PRELOAD_STEP_TAKE;
    map_preload_step_state = MAP_PRELOAD_START;
    preload_reset();
    preload_done_map = MAP_NONE;
    preload_key_map = MAP_NONE;
    followed_link_clear();
    map_switch_clear();
    player_in_neighbour_area = 0;
    neighbour_pending_stage = STAGE_ID_NONE;
    neighbour_pending_map = MAP_NONE;
    neighbour_pending_flag = 0;
    neighbour_step = NEIGHBOUR_STEP_TAKE;
    player_in_stage_area = 0;
    player_was_in_stage_area = 0;
    unread_94660a = 0;
}

// ignore repeat requests for the same map. a different destination cancels the
// current preload
bool preload_boxes_check(void)
{
    bool found = false;
    if (!stream_tests_on) {
        return false;
    }
    if (scene_current != SCENE_NONE) {
        return false;
    }
    if (units[0].family == UNIT_NO_FAMILY) {
        return false;
    }
    Vector point;
    vector_copy(&point, &units[0].positions[0]);
    for (int i = 0; i < LINK_BOXES; i++) {
        LinkBox *box = &preload_boxes[i];
        if (box->key == MAP_NONE) {
            break;
        }
        if (extent_contains(&point, &box->extent, &box->inverse)) {
            preload_request_find(box->key, false);
            found = true;
            break;
        }
    }
    if (preload_request_kind) {
        if (preload_request_map == preload_done_map) {
            preload_request_reset();
        } else if (map_preload_step > MAP_PRELOAD_STEP_TAKE) {
            if (preload_request_map == map_preload.map) {
                preload_request_reset();
            } else {
                load_queue_cancel_heap();
                preload_reset();
                map_preload_step = MAP_PRELOAD_STEP_TAKE;
                map_preload_step_state = MAP_PRELOAD_START;
            }
        }
    } else {
        preload_done_map = MAP_NONE;
    }
    return found;
}

// look up the link for the exit box containing the player
bool exit_boxes_check(void)
{
    bool found = false;
    if (!stream_tests_on) {
        return false;
    }
    if (scene_current != SCENE_NONE) {
        return false;
    }
    if (units[0].family == UNIT_NO_FAMILY) {
        return false;
    }
    Vector point;
    vector_copy(&point, &units[0].positions[0]);
    for (int i = 0; i < LINK_BOXES; i++) {
        LinkBox *box = &exit_boxes[i];
        if (box->key == MAP_NONE) {
            break;
        }
        if (extent_contains(&point, &box->extent, &box->inverse)) {
            exit_link_find(box->key);
            found = true;
            break;
        }
    }
    return found;
}

// list stages for the neighbour area containing the player
bool neighbour_areas_list(void)
{
    bool found = false;
    if (!stream_tests_on) {
        return false;
    }
    if (scene_current != SCENE_NONE) {
        return false;
    }
    if (units[0].family == UNIT_NO_FAMILY) {
        return false;
    }
    Vector point;
    vector_copy(&point, &units[0].positions[0]);
    for (int i = 0; i < STREAM_AREAS; i++) {
        StreamArea *area = &neighbour_areas[i];
        if (!area->count) {
            break;
        }
        if (!extent_contains(&point, &area->extent, &area->inverse)) {
            continue;
        }
        // @bug logic: clearing the lists on each match leaves only the last
        // overlapping area's stages. earlier stages drop out of the queue or
        // unload
        for (int j = 0; j < AREA_STAGES; j++) {
            neighbour_wanted_stages[j] = STAGE_ID_NONE;
            neighbour_wanted_maps[j] = MAP_NONE;
            neighbour_wanted_flags[j] = 0;
        }
        for (int k = 0; k < area->count; k++) {
            for (int j = 0; j < AREA_STAGES; j++) {
                int flag_index = k;
                if (area->stages[k] == neighbour_wanted_stages[j] &&
                    area->maps[k] == neighbour_wanted_maps[j] &&
                    area->flags[flag_index] == neighbour_wanted_flags[j]) {
                    break;
                }
                if (neighbour_wanted_stages[j] == STAGE_ID_NONE) {
                    neighbour_wanted_stages[j] = area->stages[k];
                    neighbour_wanted_maps[j] = area->maps[k];
                    neighbour_wanted_flags[j] = area->flags[flag_index];
                    found = true;
                    break;
                }
            }
        }
    }
    // neighbour requests on MAP_BOFF_01 cancel a preload immediately. elsewhere
    // neighbour_step_take cancels only when a stage still needs loading
    if (found && map_current == MAP_BOFF_01 &&
        map_preload_step != MAP_PRELOAD_STEP_TAKE) {
        load_queue_cancel_heap();
        preload_reset();
        map_preload_step = MAP_PRELOAD_STEP_TAKE;
    }
    return found;
}

bool stage_areas_list(void)
{
    bool found = false;
    if (!stream_tests_on) {
        return false;
    }
    if (scene_current != SCENE_NONE) {
        return false;
    }
    if (units[0].family == UNIT_NO_FAMILY) {
        return false;
    }
    Vector point;
    vector_copy(&point, &units[0].positions[0]);
    for (int i = 0; i < AREA_STAGES; i++) {
        area_stages[i] = STAGE_ID_NONE;
        area_stage_maps[i] = MAP_NONE;
    }
    for (int i = 0; i < STREAM_AREAS; i++) {
        StreamArea *area = &stage_areas[i];
        if (!area->count) {
            break;
        }
        if (!extent_contains(&point, &area->extent, &area->inverse)) {
            continue;
        }
        for (int k = 0; k < area->count; k++) {
            unsigned short stage = area->stages[k];
            for (int j = 0; j < AREA_STAGES; j++) {
                if (stage == area_stages[j]) {
                    break;
                }
                if (area_stages[j] == STAGE_ID_NONE) {
                    area_stages[j] = stage;
                    break;
                }
            }
        }
        found = true;
    }
    int first;
    for (first = 0; first < AREA_STAGES; first++) {
        if (script_stages[first] != STAGE_ID_NONE) {
            break;
        }
    }
    if (first < AREA_STAGES) {
        for (int j = 0; j < AREA_STAGES; j++) {
            area_stages[j] = script_stages[j];
        }
        found = true;
    }
    return found;
}

// whether point, turned by inverse about extent's corner, lies within it
bool extent_contains(const Vector *point, const AxisBox *extent,
                     const Matrix *inverse)
{
    float size_x = extent->size.x;
    float size_y = extent->size.y;
    float size_z = extent->size.z;
    Vector offset;
    offset.x = point->x - extent->corner.x;
    offset.y = point->y - extent->corner.y;
    offset.z = point->z - extent->corner.z;
    // @hack redundant: offset's w set, which the transform never reads
    offset.w = 1.0F;
    matrix_push(inverse);
    matrix_current_transform_direction_in_place(&offset.x);
    matrix_pop(1);
    if (offset.x > size_x || offset.x < 0.0F || offset.y > size_y ||
        offset.y < 0.0F || offset.z > size_z || offset.z < 0.0F) {
        return false;
    }
    return true;
}

void preload_take_request(void)
{
    map_preload_step_state = MAP_PRELOAD_WAITING;
    if (preload_request_kind) {
        preload_reset();
        map_preload.map = preload_request_map;
        map_preload.stage = preload_request_stage;
        map_preload.scene = preload_request_scene;
        map_preload.exit = preload_request_exit;
        map_preload.family_mask = preload_request_family_mask;
        map_preload.reserve = preload_request_reserve;
        preload_key_map = MAP_NONE;
        map_preload_step_state = MAP_PRELOAD_DONE;
        preload_request_reset();
        stream_lists_clear();
    }
}

// load the other frame if necessary and list the stages the map keeps
void preload_map_file_load(void)
{
    // @hack redundant: map_file saved and put back, though it isn't changed
    MapFile *saved = map_file;
    int frame = map_frame_current ^ 1;
    if (map_frame_maps[frame] == map_preload.map) {
        map_preload_step_state = MAP_PRELOAD_DONE;
        map_file_sections_resolve(
            other_map_sections,
            (MapFile *)loaded_files[LOADED_MAP_FILES + frame].data);
        if (map_preload.exit == MAP_NONE) {
            map_frame_place_between(map_current, map_preload.map, frame);
        } else {
            map_frame_clear(frame);
        }
        map_preload.stage_count = space_kept_stages_collect(
            other_map_sections[MAP_SECTION_SPACE], map_preload.stages, STAGES);
        return;
    }
    // @hack redundant: a compiler barrier before the read, needed by nothing
    _ReadWriteBarrier();
    char *data = (char *)loaded_files[LOADED_MAP_FILES + frame].data;
    if (map_preload_step_state == MAP_PRELOAD_START) {
        load_queue_unload_range((FileAddress)data,
                                (FileAddress)(data + MAP_FILE_RELEASE_SIZE));
        file_list_clear(&load_list);
        load_queue_map_row(map_preload.map, (FileAddress)data,
                           (FileAddress)(data + LOADED_MAP_FILE_SIZE));
        map_frame_maps[frame] = MAP_NONE;
        map_preload_step_state = MAP_PRELOAD_WAITING;
    } else if (map_preload_step_state == MAP_PRELOAD_WAITING &&
               !load_queue_busy()) {
        map_file_sections_resolve(other_map_sections, (MapFile *)data);
        map_frame_maps[frame] = map_preload.map;
        if (map_preload.exit == MAP_NONE) {
            map_frame_place_between(map_current, map_preload.map, frame);
        } else {
            map_frame_clear(frame);
        }
        map_preload.stage_count = space_kept_stages_collect(
            other_map_sections[MAP_SECTION_SPACE], map_preload.stages, STAGES);
        map_memory_restore_placements(
            map_preload.map,
            (MapPlacement *)other_map_sections[MAP_SECTION_PLACEMENTS]);
        map_preload_step_state = MAP_PRELOAD_DONE;
    }
    map_file = saved;
}

// free heap space without unloading the player's stage, kept stages or anything
// the area or preload needs
void preload_stages_release(void)
{
    if (map_preload_step_state == MAP_PRELOAD_START) {
        int at = 0;
        char state;
        unsigned char reserve_only;
        unsigned short stage;
        while (load_record_next(&at, &state, &reserve_only, NULL, &stage)) {
            if (state != LOAD_RECORD_DONE || stage == STAGE_ID_NONE ||
                units[0].stage == stage || map_preload.stage == stage) {
                continue;
            }
            // a reserve of a stage the map keeps goes too, since the stage's
            // files load next
            //
            // @hack redundant: 0 < map_preload.stage_count, which the
            // search's i < map_preload.stage_count implies
            if (0 < map_preload.stage_count && !reserve_only) {
                unsigned char i;
                for (i = 0; i < map_preload.stage_count; i++) {
                    if (map_preload.stages[i] == stage) {
                        break;
                    }
                }
                if (i < map_preload.stage_count) {
                    continue;
                }
            }
            int j;
            for (j = 0; j < AREA_STAGES; j++) {
                if (stage == area_stages[j]) {
                    break;
                }
            }
            if (j < AREA_STAGES) {
                continue;
            }
            stage_release_unless_kept(stage);
        }
        map_preload_step_state = MAP_PRELOAD_WAITING;
    } else if (map_preload_step_state == MAP_PRELOAD_WAITING &&
               !load_queue_busy_inline()) {
        map_preload_step_state = MAP_PRELOAD_DONE;
    }
}

// bind kept stages to the destination map
void preload_stages_queue(void)
{
    MapFile *saved = map_file;
    map_file =
        (MapFile *)loaded_files[LOADED_MAP_FILES + (map_frame_current ^ 1)]
            .data;
    unsigned char state = map_preload_step_state;
    if (state == MAP_PRELOAD_START) {
        unsigned char mask = template_family_mask;
        template_family_mask = map_preload.family_mask;
        if (map_preload.stage_count != 0) {
            // @hack spelling: xor the step state with itself to start at zero
            unsigned char i = map_preload_step_state;
            unsigned char &index = i;
            index ^= map_preload_step_state;
            if (map_preload.stage_count > 0) {
                do {
                    unsigned short *entry = &map_preload.stages[i];
                    unsigned short stage = *entry;
                    bool done;
                    if (map_preload.scene != SCENE_NONE) {
                        // @hack redundant: entry set to the address it holds
                        entry = &map_preload.stages[i];
                        done = load_record_done_without_scene(stage, 0,
                                                              map_preload.map);
                    } else {
                        done = load_record_done(stage, 0, map_preload.map);
                    }
                    if (done) {
                        file_blocks_keep_owner(stage);
                        *entry = STAGE_ID_NONE;
                        continue;
                    }
                    file_list_clear(&load_list);
                    int reserve;
                    if (map_preload.scene != SCENE_NONE) {
                        reserve = 0;
                    } else {
                        reserve = stage_reserve_find(
                            stage, other_map_sections[MAP_SECTION_RESERVES]);
                    }
                    load_list_add_placements(
                        other_map_sections[MAP_SECTION_SPACE], stage, reserve,
                        other_map_sections[MAP_SECTION_PLACEMENTS],
                        other_map_sections[MAP_SECTION_EVENTS]);
                    load_list_add_kinds(
                        other_map_sections[MAP_SECTION_FAMILIES], *entry);
                    if (map_preload.scene != SCENE_NONE) {
                        load_queue_kept_bound_list(map_preload.scene,
                                                   map_preload.map, *entry);
                    } else {
                        load_queue_bound_list(map_preload.map, *entry);
                    }
                } while (++i < map_preload.stage_count);
            }
            map_preload_step_state = MAP_PRELOAD_WAITING;
        } else {
            map_preload_step_state = MAP_PRELOAD_DONE;
        }
        template_family_mask = mask;
    } else if (state == MAP_PRELOAD_WAITING && !load_queue_busy_inline()) {
        for (unsigned char i = 0; i < map_preload.stage_count; i++) {
            unsigned short stage = map_preload.stages[i];
            if (stage != STAGE_ID_NONE) {
                file_blocks_keep_owner(stage);
            }
        }
        map_preload_step_state = MAP_PRELOAD_DONE;
    }
    map_file = saved;
}

// load the requested stage after load_list_kept. only a scene rebuilds a stage
// whose files are already resident
void preload_stage_queue(void)
{
    MapFile *saved = map_file;
    map_file =
        (MapFile *)loaded_files[LOADED_MAP_FILES + (map_frame_current ^ 1)]
            .data;
    if (map_preload_step_state == MAP_PRELOAD_START) {
        unsigned char mask = template_family_mask;
        template_family_mask = map_preload.family_mask;
        unsigned short stage = map_preload.stage;
        if (map_preload.scene == SCENE_NONE &&
            load_record_done(stage, 0, map_preload.map)) {
            file_blocks_keep_owner(stage);
            map_preload.stage = STAGE_ID_NONE;
        } else if (map_preload.stage < STAGE_ID_NONE) {
            load_list = load_list_kept;
            // @hack redundant: load_list_kept set to the copy made of it
            load_list_kept = load_list;
            int reserve = map_preload.reserve;
            if (!reserve) {
                reserve = stage_reserve_find(
                    stage, other_map_sections[MAP_SECTION_RESERVES]);
            }
            load_list_add_placements(other_map_sections[MAP_SECTION_SPACE],
                                     map_preload.stage, reserve,
                                     other_map_sections[MAP_SECTION_PLACEMENTS],
                                     other_map_sections[MAP_SECTION_EVENTS]);
            if (!map_preload.stage_count) {
                load_list_add_kinds(other_map_sections[MAP_SECTION_FAMILIES],
                                    stage);
            }
            if (map_preload.scene != SCENE_NONE) {
                load_queue_kept_list(map_preload.scene, map_preload.map, stage);
            } else {
                load_queue_list(map_preload.map, stage);
            }
        }
        template_family_mask = mask;
        map_preload_step_state = MAP_PRELOAD_WAITING;
    } else if (map_preload_step_state == MAP_PRELOAD_WAITING &&
               !load_queue_busy_inline()) {
        if (map_preload.stage != STAGE_ID_NONE) {
            file_blocks_keep_owner(map_preload.stage);
        }
        map_preload_step_state = MAP_PRELOAD_DONE;
    }
    map_file = saved;
}

// build the requested stage using the current map's layout
void preload_stage_build(void)
{
    if (load_queue_busy_inline()) {
        return;
    }
    int built = 0;
    if (map_preload.stage != STAGE_ID_NONE && map_state == MAP_STATE_RUNNING) {
        built = stage_build(map_preload.map, map_preload.stage,
                            map_sections[MAP_SECTION_SPACE]);
        if (built == STAGE_BUILD_DONE) {
            stage_rooms_take(map_preload.stage,
                             map_sections[MAP_SECTION_ROOMS]);
            room_stage_ids_load(map_sections[MAP_SECTION_SPACE]);
            stage_collision_rebuild(map_preload.stage);
        }
    }
    // leave the map unmarked on a missing model so the box can request it again
    if (built != STAGE_BUILD_NO_MODEL) {
        preload_done_map = map_preload.map;
    }
    preload_key_map = map_preload.map;
    preload_reset();
    map_preload_step_state = MAP_PRELOAD_DONE;
}

void preload_map_key_take(void)
{
    int other = map_frame_current ^ 1;
    switch (menu_task_request) {
    case MENU_REQUEST_INVENTORY:
    case MENU_REQUEST_INVENTORY_CARDS:
    case MENU_REQUEST_DESCRIBED_ITEM:
    case MENU_REQUEST_MAP_ITEM:
        return;
    }
    if (preload_key_map < MAP_NONE) {
        // @hack redundant: language tested here and again in map_key_take
        if (language == LANGUAGE_JAPANESE) {
            // @bug logic: preload_stage_build already cleared map_preload.map.
            // using that value here drops the pending key for preload_key_map
            map_key_take(map_preload.map, other);
        }
        preload_key_map = MAP_NONE;
    }
}

void preload_request_reset(void)
{
    preload_request_kind = PRELOAD_REQUEST_NONE;
    preload_request_map = MAP_NONE;
    preload_request_stage = STAGE_ID_NONE;
    preload_request_scene = SCENE_NONE;
    preload_request_exit = MAP_NONE;
    preload_request_family_mask = 0;
    preload_request_reserve = 0;
}

void preload_reset(void)
{
    map_preload.map = MAP_NONE;
    map_preload.stage = STAGE_ID_NONE;
    map_preload.exit = MAP_NONE;
    map_preload.scene = SCENE_NONE;
    map_preload.stage_count = 0;
    for (int i = 0; i < STAGES; i++) {
        map_preload.stages[i] = STAGE_ID_NONE;
    }
    map_preload.family_mask = 0;
    map_preload.reserve = 0;
}

static inline bool neighbour_loaded_has(unsigned short stage,
                                        unsigned short map, unsigned char flag)
{
    for (int i = 0; i < AREA_STAGES; i++) {
        if (neighbour_loaded_stages[i] == stage &&
            neighbour_loaded_maps[i] == map &&
            neighbour_loaded_flags[i] == flag) {
            return true;
        }
    }
    return false;
}

// match queued stages by stage, map and flag. drop obsolete entries and add
// missing ones
void neighbour_queue_merge(void)
{
    for (int i = 0; i < AREA_STAGES; i++) {
        unsigned short stage = neighbour_queue_stages[i];
        if (stage == STAGE_ID_NONE) {
            continue;
        }
        int j;
        for (j = 0; j < AREA_STAGES; j++) {
            // @hack redundant: the wanted stage tested against
            // STAGE_ID_NONE, which stage never is here
            if (neighbour_wanted_stages[j] != STAGE_ID_NONE &&
                stage == neighbour_wanted_stages[j] &&
                neighbour_queue_maps[i] == neighbour_wanted_maps[j] &&
                neighbour_queue_flags[i] == neighbour_wanted_flags[j]) {
                break;
            }
        }
        if (j >= AREA_STAGES) {
            neighbour_queue_stages[i] = STAGE_ID_NONE;
            neighbour_queue_maps[i] = MAP_NONE;
            neighbour_queue_flags[i] = 0;
        }
    }
    for (int i = 0; i < AREA_STAGES; i++) {
        unsigned short stage = neighbour_wanted_stages[i];
        unsigned short map = neighbour_wanted_maps[i];
        unsigned char flag = neighbour_wanted_flags[i];
        if (stage == STAGE_ID_NONE || map == LINK_NEXT_CHAPTER) {
            continue;
        }
        // a flagged stage takes only a reserve, so its flag stands for its
        // record's reserve_only
        bool done;
        if (map == MAP_NONE) {
            done = load_record_done_without_scene(stage, flag, map_current);
        } else {
            done = load_record_done_without_scene(stage, flag, map);
        }
        if (done) {
            continue;
        }
        if (neighbour_loaded_has(stage, map, flag)) {
            continue;
        }
        int last_free = AREA_STAGES;
        int add = 1;
        for (int j = 0; j < AREA_STAGES; j++) {
            if (stage == neighbour_queue_stages[j] &&
                map == neighbour_queue_maps[j] &&
                flag == neighbour_queue_flags[j]) {
                add = 0;
            } else if (neighbour_queue_stages[j] == STAGE_ID_NONE) {
                last_free = j;
            }
        }
        if (add && last_free != AREA_STAGES) {
            neighbour_queue_stages[last_free] = stage;
            neighbour_queue_maps[last_free] = map;
            neighbour_queue_flags[last_free] = flag;
        }
    }
}

// queue files or reserve their size for a flagged stage. a flagged stage or
// another map's is read from the other frame, and skipped if it has no files
// left or the heap lacks room. this map's unflagged stages are always queued
unsigned char neighbour_step_queue(void)
{
    if (neighbour_pending_stage >= STAGE_ID_NONE) {
        return NEIGHBOUR_STEP_WAIT_LOAD;
    }
    if (neighbour_pending_flag == AREA_STAGE_WAITED) {
        int frame = map_frame_current ^ 1;
        MapFile *saved = map_file;
        map_file = (MapFile *)loaded_files[LOADED_MAP_FILES + frame].data;
        map_file_sections_resolve(other_map_sections, map_file);
        map_frame_maps[frame] = neighbour_pending_map;
        file_list_clear(&load_list);
        load_list_add_placements(
            other_map_sections[MAP_SECTION_SPACE], neighbour_pending_stage,
            stage_reserve_find(neighbour_pending_stage,
                               other_map_sections[MAP_SECTION_RESERVES]),
            other_map_sections[MAP_SECTION_PLACEMENTS],
            other_map_sections[MAP_SECTION_EVENTS]);
        load_list_add_kinds(other_map_sections[MAP_SECTION_FAMILIES],
                            neighbour_pending_stage);
        file_list_drop_resident(neighbour_pending_stage, FILE_KEY_NONE,
                                &load_list);
        int size = file_list_size(&load_list);
        if (size && file_heap_has_room(size) == 1) {
            load_queue_reserve(size, neighbour_pending_map,
                               neighbour_pending_stage);
        } else {
            for (int i = 0; i < AREA_STAGES; i++) {
                if (neighbour_loaded_stages[i] == STAGE_ID_NONE) {
                    neighbour_loaded_stages[i] = neighbour_pending_stage;
                    neighbour_loaded_maps[i] = neighbour_pending_map;
                    neighbour_loaded_flags[i] = neighbour_pending_flag;
                    break;
                }
            }
            for (int i = 0; i < AREA_STAGES; i++) {
                if (neighbour_pending_stage == neighbour_queue_stages[i] &&
                    neighbour_pending_map == neighbour_queue_maps[i] &&
                    neighbour_pending_flag == neighbour_queue_flags[i]) {
                    neighbour_queue_stages[i] = STAGE_ID_NONE;
                    neighbour_queue_maps[i] = MAP_NONE;
                    neighbour_queue_flags[i] = 0;
                }
            }
            neighbour_pending_stage = STAGE_ID_NONE;
            neighbour_pending_flag = 0;
            neighbour_pending_map = MAP_NONE;
        }
        map_file = saved;
    } else {
        if (neighbour_pending_map == MAP_NONE) {
            unsigned short kept[STAGES];
            file_list_clear(&load_list);
            load_list_add_placements(
                map_sections[MAP_SECTION_SPACE], neighbour_pending_stage,
                stage_reserve_find(neighbour_pending_stage,
                                   map_sections[MAP_SECTION_RESERVES]),
                map_sections[MAP_SECTION_PLACEMENTS],
                map_sections[MAP_SECTION_EVENTS]);
            if (!space_kept_stages_collect(map_sections[MAP_SECTION_SPACE],
                                           kept, STAGES)) {
                load_list_add_kinds(map_sections[MAP_SECTION_FAMILIES],
                                    neighbour_pending_stage);
            }
            load_queue_list(map_current, neighbour_pending_stage);
            return NEIGHBOUR_STEP_WAIT_LOAD;
        }
        if (neighbour_pending_map == LINK_NEXT_CHAPTER) {
            return NEIGHBOUR_STEP_WAIT_LOAD;
        }
        int frame = map_frame_current ^ 1;
        MapFile *saved = map_file;
        map_file = (MapFile *)loaded_files[LOADED_MAP_FILES + frame].data;
        map_file_sections_resolve(other_map_sections, map_file);
        map_frame_maps[frame] = neighbour_pending_map;
        file_list_clear(&load_list);
        load_list_add_placements(
            other_map_sections[MAP_SECTION_SPACE], neighbour_pending_stage,
            stage_reserve_find(neighbour_pending_stage,
                               other_map_sections[MAP_SECTION_RESERVES]),
            other_map_sections[MAP_SECTION_PLACEMENTS],
            other_map_sections[MAP_SECTION_EVENTS]);
        load_list_add_kinds(other_map_sections[MAP_SECTION_FAMILIES],
                            neighbour_pending_stage);
        file_list_drop_resident(neighbour_pending_stage, FILE_KEY_NONE,
                                &load_list);
        int size = file_list_size(&load_list);
        if (size && file_heap_has_room(size) == 1) {
            load_queue_bound_list(neighbour_pending_map,
                                  neighbour_pending_stage);
        } else {
            for (int i = 0; i < AREA_STAGES; i++) {
                if (neighbour_loaded_stages[i] == STAGE_ID_NONE) {
                    neighbour_loaded_stages[i] = neighbour_pending_stage;
                    neighbour_loaded_maps[i] = neighbour_pending_map;
                    neighbour_loaded_flags[i] = neighbour_pending_flag;
                    break;
                }
            }
            for (int i = 0; i < AREA_STAGES; i++) {
                if (neighbour_pending_stage == neighbour_queue_stages[i] &&
                    neighbour_pending_map == neighbour_queue_maps[i] &&
                    neighbour_pending_flag == neighbour_queue_flags[i]) {
                    neighbour_queue_stages[i] = STAGE_ID_NONE;
                    neighbour_queue_maps[i] = MAP_NONE;
                    neighbour_queue_flags[i] = 0;
                }
            }
            neighbour_pending_stage = STAGE_ID_NONE;
            neighbour_pending_flag = 0;
            neighbour_pending_map = MAP_NONE;
        }
        map_file = saved;
    }
    return NEIGHBOUR_STEP_WAIT_LOAD;
}

bool area_stages_load_wanted(void)
{
    unsigned short kept[STAGES];
    int listed = 0;
    for (int i = 0; i < AREA_STAGES; i++) {
        unsigned short stage = area_stages[i];
        if (stage == STAGE_ID_NONE) {
            continue;
        }
        int j;
        for (j = 0; j < STAGES; j++) {
            if (stages[j].used && stage == stages[j].id) {
                break;
            }
        }
        if (j < STAGES) {
            continue;
        }
        file_list_clear(&load_list);
        load_list_add_placements(map_sections[MAP_SECTION_SPACE], stage,
                                 stage_reserve(stage),
                                 map_sections[MAP_SECTION_PLACEMENTS],
                                 map_sections[MAP_SECTION_EVENTS]);
        if (!space_kept_stages_collect(map_sections[MAP_SECTION_SPACE], kept,
                                       STAGES)) {
            load_list_add_kinds(map_sections[MAP_SECTION_FAMILIES], stage);
        }
        stage_files_load_blocking(stage, MAP_NONE);
        area_stages_listed[listed++] = stage;
    }
    if (listed < AREA_STAGES) {
        area_stages_listed[listed] = STAGE_ID_NONE;
    }
    load_cover_end();
    return true;
}
