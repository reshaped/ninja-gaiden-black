#include "character/info.h"
#include "event/template.h"
#include "file/list.h"
#include "file/load.h"
#include "file/loaded.h"
#include "game/data_file.h"
#include "game/mode.h"
#include "game/play.h"
#include "hud/corner_icons.h"
#include "hud/hud.h"
#include "input/rumble.h"
#include "item/info.h"
#include "item/state.h"
#include "map/file.h"
#include "map/frame.h"
#include "map/ids.h"
#include "map/load.h"
#include "map/map.h"
#include "map/memory.h"
#include "map/placement.h"
#include "map/room.h"
#include "map/stream.h"
#include "map/suspend.h"
#include "object/info.h"
#include "scene/list.h"
#include "scene/scene.h"
#include "stage/stage.h"
#include "system/task.h"
#include "unit/create.h"
#include "unit/remove.h"
#include "unit/unit.h"

// true while the neighbour queue holds a stage required to resume play
static inline bool neighbour_queue_has_waited(void)
{
    bool waited = false;
    for (int i = 0; i < AREA_STAGES; i++) {
        if (neighbour_queue_flags[i] == AREA_STAGE_WAITED) {
            waited = true;
        }
    }
    return waited;
}

WordPair scene_maps[SCENE_MAPS] = {
#include "map/load/scene_maps.inc"
};

void stage_files_load_blocking(unsigned short stage, unsigned short map)
{
    // @bug logic: every valid map ID passes <= MAP_NONE. only out-of-range
    // values reach load_queue_bound_list
    bool as_current_map = map <= MAP_NONE;
    if (file_list_is_resident(0, 0, &load_list, stage, 0)) {
        return;
    }
    load_cover_start();
    if (map_state == MAP_STATE_RUNNING) {
        if (load_queue_busy_inline()) {
            tasks_hold_for_load();
            while (load_queue_busy_inline()) {
                task_yield(1);
                load_cover_queue();
            }
            tasks_release_after_load();
        }
        if (file_list_is_resident(0, 0, &load_list, stage, 0)) {
            return;
        }
        tasks_hold_for_load();
        if (as_current_map) {
            load_queue_list(map_current, stage);
        } else {
            load_queue_bound_list(map, stage);
        }
        while (load_queue_busy_inline()) {
            task_yield(1);
            load_cover_queue();
        }
        tasks_release_after_load();
    } else {
        tasks_hold_for_load();
        if (as_current_map) {
            load_queue_list(map_current, stage);
        } else {
            load_queue_bound_list(map, stage);
        }
        while (load_queue_busy_inline()) {
            task_yield(1);
            load_cover_queue();
        }
        tasks_release_after_load();
    }
}

void stream_wait_flagged(void)
{
    if (!neighbour_queue_has_waited()) {
        return;
    }
    load_cover_start();
    world_paused = 1;
    tasks_hold(play_tasks);
    if (game_mode_running != MODE_MISSION_PLAY &&
        (tasks[RUMBLE_TASK].flags & TASK_ALIVE)) {
        tasks[RUMBLE_TASK].flags |= TASK_HELD;
    }
    play_hold = PLAY_TASKS_HELD;
    // stream_step is held with the rest of play, so take its steps here
    while (neighbour_queue_has_waited()) {
        task_yield(1);
        load_cover_queue();
        map_preload_steps[map_preload_step]();
        if (map_preload_step_state == MAP_PRELOAD_DONE) {
            map_preload_step++;
            map_preload_step_state = MAP_PRELOAD_START;
            if (map_preload_step >= MAP_PRELOAD_STEPS) {
                map_preload_step = MAP_PRELOAD_STEP_TAKE;
            }
        }
        preload_map_key_take();
        neighbour_step = stage_preload_steps[neighbour_step]();
        if (neighbour_step >= NEIGHBOUR_STEPS) {
            neighbour_step = NEIGHBOUR_STEP_TAKE;
        }
    }
    tasks_release_after_load();
}

unsigned short scene_map(unsigned short scene)
{
    for (int i = 0; scene_maps[i].key != SCENE_NONE; i++) {
        if (scene == scene_maps[i].key) {
            return scene_maps[i].value;
        }
    }
    return MAP_YASIKI_00;
}

void scene_files_load_blocking(unsigned short scene)
{
    map_state = MAP_STATE_STARTING;
    load_cover_start();
    world_paused = 1;
    tasks_hold(play_tasks);
    if (game_mode_running != MODE_MISSION_PLAY &&
        (tasks[RUMBLE_TASK].flags & TASK_ALIVE)) {
        tasks[RUMBLE_TASK].flags |= TASK_HELD;
    }
    play_hold = PLAY_TASKS_HELD;
    file_list_clear(&load_list);
    load_list_add_scene_files(scene);
    load_queue_reload_range((FileAddress)loaded_files[LOADED_SCENE_FILES].data,
                            (FileAddress)loaded_files[LOADED_SCENE_FILES].data +
                                LOADED_SCENE_FILES_SIZE);
    while (load_queue_busy_inline()) {
        task_yield(1);
        load_cover_queue();
    }
    tasks_release_after_load();
    load_cover_end(); // restores the HUD, so hide it again
    hud_shown = 0;
    corner_icons_reset();
    map_state = MAP_STATE_NONE;
}

void other_map_load(unsigned short map)
{
    map_state = MAP_STATE_STARTING;
    world_paused = 1;
    tasks_hold(play_tasks);
    if (game_mode_running != MODE_MISSION_PLAY &&
        (tasks[RUMBLE_TASK].flags & TASK_ALIVE)) {
        tasks[RUMBLE_TASK].flags |= TASK_HELD;
    }
    play_hold = PLAY_TASKS_HELD;
    if (map != MAP_NONE) {
        MapFile *current = map_file;
        int frame = map_frame_current ^ 1;
        map_file = (MapFile *)loaded_files[LOADED_MAP_FILES + frame].data;
        // this range extends into later buffers from loaded_files_lay_out.
        // only unkept blocks are unloaded
        load_queue_unload_range((FileAddress)map_file,
                                (FileAddress)map_file + MAP_FILE_RELEASE_SIZE);
        file_list_clear(&load_list);
        load_queue_map_row(map, (FileAddress)map_file,
                           (FileAddress)map_file + LOADED_MAP_FILE_SIZE);
        map_frame_maps[frame] = MAP_NONE;
        while (load_queue_busy_inline()) {
            task_yield(1);
        }
        map_frame_maps[frame] = map;
        unsigned int *sections[MAP_SECTIONS];
        map_file_sections_resolve(sections, map_file);
        map_memory_restore_placements(
            map, (MapPlacement *)sections[MAP_SECTION_PLACEMENTS]);
        map_file = current;
    }
    tasks_release_after_load();
    map_state = MAP_STATE_NONE;
}

void stage_end_and_move_units(unsigned short stage)
{
    unsigned char index = stage_find_inline(stage);
    if (index == STAGE_NONE) {
        return;
    }
    stage_unload(&stages[index]);
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit->family == UNIT_NO_FAMILY) {
            continue;
        }
        if (i == 0) {
            continue;
        }
        if (unit->carrier == 0) {
            continue;
        }
        if (unit->family == UNIT_ITEM &&
            item_states[units[(unsigned char)i].record].first_owner == 0) {
            continue;
        }
        if (stage != unit->bound_stage) {
            continue;
        }
        unsigned short found_stage;
        unsigned char room;
        if (rooms_find_unit_files_any(unit, &found_stage, &room)) {
            if (found_stage == stage) {
                continue;
            }
            template_unit = *unit;
            template_unit.stage = found_stage;
            template_unit.room = room;
            template_unit.start_move = unit->move;
            if (unit->family == UNIT_CHARACTER) {
                template_info = character_infos[unit->record];
            } else if (unit->family == UNIT_OBJECT) {
                template_object_info = object_infos[unit->record];
            } else if (unit->family == UNIT_ITEM) {
                template_item_info = item_infos[unit->record];
            }
            unit_rebuild(i, unit);
        } else {
            unit_remove(i, unit);
        }
    }
}
