#include "file/block.h"
#include "file/list.h"
#include "file/load.h"
#include "file/loaded.h"
#include "map/data.h"
#include "map/file.h"
#include "map/frame.h"
#include "map/link.h"
#include "map/load.h"
#include "map/map.h"
#include "map/stream.h"
#include "scene/scene.h"
#include "stage/stage.h"
#include "unit/unit.h"

// check whether the neighbouring stage needs this map. MAP_NONE means the
// current map. LINK_NEXT_CHAPTER never matches
static inline bool neighbour_map_wants(unsigned short wanted,
                                       unsigned short map)
{
    if (wanted == MAP_NONE) {
        if (map == map_current) {
            return true;
        }
    } else if (wanted != LINK_NEXT_CHAPTER && map == wanted) {
        return true;
    }
    return false;
}

void neighbour_pending_drop_unwanted(void)
{
    if (neighbour_pending_stage < STAGE_ID_NONE) {
        int i;
        for (i = 0; i < AREA_STAGES; i++) {
            if (neighbour_wanted_stages[i] == neighbour_pending_stage &&
                neighbour_wanted_maps[i] == neighbour_pending_map &&
                neighbour_wanted_flags[i] == neighbour_pending_flag) {
                break;
            }
        }
        if (i >= AREA_STAGES) {
            load_queue_cancel_heap();
            neighbour_pending_stage = STAGE_ID_NONE;
            neighbour_pending_map = MAP_NONE;
            neighbour_pending_flag = 0;
            neighbour_step = NEIGHBOUR_STEP_TAKE;
        }
    }
}

unsigned char neighbour_step_take(void)
{
    int i;
    for (i = 0; i < AREA_STAGES; i++) {
        if (neighbour_queue_stages[i] != STAGE_ID_NONE) {
            neighbour_pending_stage = neighbour_queue_stages[i];
            neighbour_pending_map = neighbour_queue_maps[i];
            neighbour_pending_flag = neighbour_queue_flags[i];
            break;
        }
    }
    if (i < AREA_STAGES) {
        if (map_preload_step != MAP_PRELOAD_STEP_TAKE) {
            load_queue_cancel_heap();
            preload_reset();
            map_preload_step = MAP_PRELOAD_STEP_TAKE;
        }
        return NEIGHBOUR_STEP_RELEASE;
    }
    return NEIGHBOUR_STEP_TAKE;
}

unsigned char neighbour_step_release(void)
{
    int at = 0;
    char state;
    unsigned char reserve_only;
    unsigned short map;
    unsigned short stage;
    // a flagged stage only takes a reserve, so its flag means reserve_only
    while (load_record_next(&at, &state, &reserve_only, &map, &stage)) {
        if (state != LOAD_RECORD_DONE || stage == FILE_KEY_NONE ||
            units[0].stage == stage) {
            continue;
        }
        if (neighbour_pending_stage == stage &&
            neighbour_pending_flag == reserve_only &&
            neighbour_map_wants(neighbour_pending_map, map)) {
            continue;
        }
        bool let_go = false;
        for (int i = 0; i < AREA_STAGES; i++) {
            if (stage == neighbour_wanted_stages[i] &&
                neighbour_wanted_maps[i] == LINK_NEXT_CHAPTER &&
                reserve_only == neighbour_wanted_flags[i]) {
                let_go = true;
                break;
            }
        }
        if (!let_go) {
            bool wanted = false;
            for (int i = 0; i < AREA_STAGES; i++) {
                // @bug logic: a neighbour entry for this stage on another map
                // skips area_stages[i]. if only that slot needs the stage, this
                // releases it and area_stages_update pauses play to reload it
                if (stage == neighbour_wanted_stages[i] &&
                    reserve_only == neighbour_wanted_flags[i]) {
                    if (neighbour_map_wants(neighbour_wanted_maps[i], map)) {
                        wanted = true;
                        break;
                    }
                } else if (stage == area_stages[i]) {
                    wanted = true;
                    break;
                }
            }
            if (wanted) {
                continue;
            }
        }
        stage_release_unless_kept(stage);
    }
    if (neighbour_pending_map != LINK_NEXT_CHAPTER &&
        neighbour_pending_map != MAP_NONE) {
        int frame = map_frame_current ^ 1;
        if (map_frame_maps[frame] != neighbour_pending_map) {
            MapFile *current = map_file;
            map_file = (MapFile *)loaded_files[LOADED_MAP_FILES + frame].data;
            load_queue_unload_range((FileAddress)map_file,
                                    (FileAddress)map_file +
                                        MAP_FILE_RELEASE_SIZE);
            file_list_clear(&load_list);
            load_queue_map_row(neighbour_pending_map, (FileAddress)map_file,
                               (FileAddress)map_file + LOADED_MAP_FILE_SIZE);
            map_frame_maps[frame] = MAP_NONE;
            map_file = current;
        }
    }
    return NEIGHBOUR_STEP_WAIT_RELEASE;
}

void stage_release_unless_kept(unsigned short stage)
{
    unsigned char index = stage_find_inline(stage);
    if (index == STAGE_NONE || !stages[index].kept) {
        file_blocks_unkeep_owner(stage);
        load_queue_unload_owner(stage);
        stage_end_and_move_units(stage);
    }
}

unsigned char neighbour_step_wait_release(void)
{
    if (load_queue_busy_inline()) {
        return NEIGHBOUR_STEP_WAIT_RELEASE;
    }
    return NEIGHBOUR_STEP_QUEUE;
}

unsigned char neighbour_step_wait_load(void)
{
    if (load_queue_busy_inline()) {
        return NEIGHBOUR_STEP_WAIT_LOAD;
    }
    return NEIGHBOUR_STEP_FINISH;
}

unsigned char neighbour_step_finish(void)
{
    if (neighbour_pending_stage < STAGE_ID_NONE) {
        for (int i = 0; i < AREA_STAGES; i++) {
            if (neighbour_loaded_stages[i] == STAGE_ID_NONE) {
                neighbour_loaded_maps[i] = neighbour_pending_map;
                neighbour_loaded_stages[i] = neighbour_pending_stage;
                neighbour_loaded_flags[i] = neighbour_pending_flag;
                break;
            }
        }
        // the stage's entries for another map or flag go too, until
        // neighbour_queue_merge puts back those still to load
        for (int i = 0; i < AREA_STAGES; i++) {
            if (neighbour_pending_stage == neighbour_queue_stages[i]) {
                neighbour_queue_stages[i] = STAGE_ID_NONE;
                neighbour_queue_maps[i] = MAP_NONE;
                neighbour_queue_flags[i] = 0;
            }
        }
        neighbour_pending_stage = STAGE_ID_NONE;
        neighbour_pending_map = MAP_NONE;
        neighbour_pending_flag = 0;
    }
    return NEIGHBOUR_STEPS;
}

unsigned char area_stages_wanted(void)
{
    if (player_in_stage_area) {
        return 1;
    }
    if (player_was_in_stage_area) {
        return 1;
    }
    return map_state == MAP_STATE_STARTED;
}

bool area_stages_collect_unwanted(void)
{
    int listed = 0;
    for (int i = 0; i < STAGES; i++) {
        Stage *entry = &stages[i];
        if (entry->used && !entry->kept && entry->id != units[0].stage) {
            unsigned short stage = entry->id;
            int j;
            for (j = 0; j < AREA_STAGES; j++) {
                // @hack redundant: a loaded stage cannot match STAGE_ID_NONE
                if (area_stages[j] != STAGE_ID_NONE &&
                    stage == area_stages[j]) {
                    break;
                }
            }
            if (j >= AREA_STAGES) {
                file_blocks_unkeep_owner(stage);
                area_stages_listed[listed] = stage;
                listed++;
            }
        }
    }
    if (listed < AREA_STAGES) {
        area_stages_listed[listed] = STAGE_ID_NONE;
    }
    return true;
}

bool area_stages_release_listed(void)
{
    unsigned short *next = area_stages_listed;
    for (int i = 0; i < AREA_STAGES; i++) {
        unsigned short stage = *next++;
        unsigned char index = stage_find_inline(stage);
        if (stage == STAGE_ID_NONE) {
            break;
        }
        if (index == STAGE_NONE || !stages[index].kept) {
            stage_end_and_move_units(stage);
        }
    }
    return true;
}

bool area_stages_keep_listed(void)
{
    for (int i = 0; i < AREA_STAGES; i++) {
        unsigned short stage = area_stages_listed[i];
        if (stage == STAGE_ID_NONE) {
            break;
        }
        file_blocks_keep_owner(stage);
    }
    return true;
}

bool area_stages_build_listed(void)
{
    for (int i = 0; i < AREA_STAGES; i++) {
        unsigned short stage = area_stages_listed[i];
        if (stage == STAGE_ID_NONE) {
            break;
        }
        stage_load_blocking(map_current, stage);
    }
    return true;
}

void stream_lists_clear(void)
{
    if (neighbour_step != NEIGHBOUR_STEP_TAKE) {
        load_queue_cancel_heap();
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
    neighbour_pending_stage = STAGE_ID_NONE;
    neighbour_pending_map = MAP_NONE;
    neighbour_pending_flag = 0;
    neighbour_step = NEIGHBOUR_STEP_TAKE;
    unread_94660a = 0;
}

unsigned char script_stages_add(unsigned short stage)
{
    unsigned char result = SCRIPT_STAGE_FULL;
    int i;
    for (i = 0; i < AREA_STAGES; i++) {
        if (stage == script_stages[i]) {
            result = SCRIPT_STAGE_PRESENT;
            break;
        }
    }
    if (i >= AREA_STAGES) {
        for (i = 0; i < AREA_STAGES; i++) {
            if (script_stages[i] == STAGE_ID_NONE) {
                script_stages[i] = stage;
                result = SCRIPT_STAGE_ADDED;
                break;
            }
        }
    }
    return result;
}

bool script_stages_remove(unsigned short stage)
{
    bool removed = false;
    for (int i = 0; i < AREA_STAGES; i++) {
        if (stage == script_stages[i]) {
            script_stages[i] = STAGE_ID_NONE;
            removed = true;
        }
    }
    return removed;
}

bool script_stages_clear(void)
{
    bool cleared = false;
    for (int i = 0; i < AREA_STAGES; i++) {
        if (script_stages[i] != STAGE_ID_NONE) {
            script_stages[i] = STAGE_ID_NONE;
            cleared = true;
        }
    }
    return cleared;
}

void area_stages_update(void)
{
    player_in_stage_area = stage_areas_list();
    if (player_in_stage_area || player_was_in_stage_area ||
        map_state == MAP_STATE_STARTED) {
        stream_wait_flagged();
        area_stages_collect_unwanted();
        area_stages_release_listed();
        area_stages_load_wanted();
        area_stages_keep_listed();
        area_stages_build_listed();
    }
}

void preload_request_find(unsigned short key, bool from_event)
{
    preload_request_map = MAP_NONE;
    preload_request_stage = STAGE_ID_NONE;
    preload_request_scene = SCENE_NONE;
    preload_request_exit = MAP_NONE;
    preload_request_family_mask = 0;
    preload_request_reserve = 0;
    preload_request_kind =
        from_event ? PRELOAD_REQUEST_EVENT : PRELOAD_REQUEST_BOX;
    if (key == MAP_NONE) {
        return;
    }
    unsigned char list = chapter;
    do {
        unsigned short map;
        unsigned short stage;
        unsigned short exit;
        if (data_link_find(list, &map, &stage, &exit, key)) {
            if (map != LINK_NEXT_CHAPTER) {
                preload_request_map = map;
                preload_request_stage = stage;
                preload_request_exit = exit;
                return;
            }
        } else {
            preload_request_kind = PRELOAD_REQUEST_NONE;
            preload_request_map = MAP_NONE;
            preload_request_stage = STAGE_ID_NONE;
            preload_request_scene = SCENE_NONE;
            preload_request_exit = MAP_NONE;
            preload_request_family_mask = 0;
            preload_request_reserve = 0;
            return;
        }
        list++;
    } while (list < CHAPTERS);
}

bool exit_link_find(unsigned short key)
{
    followed_link_clear();
    followed_link.active = 1;
    if (key != MAP_NONE) {
        unsigned char list = chapter;
        unsigned short map;
        unsigned short stage;
        unsigned short exit;
        for (;;) {
            if (data_link_find(list, &map, &stage, &exit, key)) {
                if (map == LINK_NEXT_CHAPTER) {
                    list++;
                    if (list < CHAPTERS) {
                        continue;
                    }
                    followed_link.chapter = list;
                    followed_link.map = LINK_NEXT_CHAPTER;
                    followed_link.stage = stage;
                    followed_link.exit = exit;
                } else {
                    followed_link.chapter = list;
                    followed_link.map = map;
                    followed_link.stage = stage;
                    followed_link.exit = exit;
                }
            } else {
                followed_link_clear();
            }
            break;
        }
    }
    if (map_current == followed_link.map) {
        followed_link_clear();
    }
    return followed_link.active;
}
