#include <stddef.h>
#include <string.h>
#include "camera/rig.h"
#include "camera/script.h"
#include "camera/water.h"
#include "character/defeat.h"
#include "character/info.h"
#include "character/vitals.h"
#include "contact/task.h"
#include "effect/run.h"
#include "event/event.h"
#include "event/template.h"
#include "file/block.h"
#include "file/list.h"
#include "file/load.h"
#include "file/loaded.h"
#include "game/chapter.h"
#include "game/data_file.h"
#include "game/mode.h"
#include "game/play.h"
#include "game/world.h"
#include "hud/corner_icons.h"
#include "hud/hud.h"
#include "input/rumble.h"
#include "item/left.h"
#include "lighting/fog.h"
#include "lighting/lighting.h"
#include "map/camera_area.h"
#include "map/data.h"
#include "map/file.h"
#include "map/frame.h"
#include "map/ids.h"
#include "map/link.h"
#include "map/load.h"
#include "map/load_list.h"
#include "map/map.h"
#include "map/memory.h"
#include "map/placement.h"
#include "map/play.h"
#include "map/room.h"
#include "map/stream.h"
#include "map/suspend.h"
#include "map/switch.h"
#include "map/volume.h"
#include "render/color.h"
#include "save/player_state.h"
#include "save/saved_game.h"
#include "save/watched_totals.h"
#include "scene/list.h"
#include "scene/loads.h"
#include "scene/scene.h"
#include "screen/screen.h"
#include "sound/play.h"
#include "stage/collision.h"
#include "stage/dispatch.h"
#include "stage/piece.h"
#include "stage/stage.h"
#include "system/task.h"
#include "ui/loading_mark.h"
#include "unit/remove.h"
#include "unit/unit.h"

MapSwitch map_switch;
// screen clear colour for mission map changes outside MAP_LIVE_STORY_00 through
// MAP_LIVE_STORY_03
FloatColor switch_clear_color;
unsigned char scene_unit_files_due;
MissionLinkOffset mission_link_offsets[2];
unsigned char load_cover_active;

void map_file_load(bool hold_play);
bool map_stages_resident(unsigned short stage);
void map_stages_load(unsigned short map, unsigned short stage, bool hold_play);
void scene_stages_load(unsigned short scene, unsigned short map,
                       unsigned short stage, unsigned char with_characters,
                       unsigned char with_objects, unsigned char with_items,
                       int reserve);

static inline bool load_record_next_byte(unsigned char *at, char *state,
                                         unsigned char *reserve_only,
                                         unsigned short *map,
                                         unsigned short *owner)
{
    bool result;
    int index = *at;
    if (index >= LOAD_RECORDS) {
        result = false;
    } else {
        LoadRecord *record = &load_records[index];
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

// the steps the lighting and the fog take to change to the new map's, where
// play goes on across the switch
#define SWITCH_BLEND_STEPS 60

bool map_switch_run(void)
{
    bool switched = false;
    if (followed_link.active) {
        map_switch_clear();
        if (followed_link.chapter >= CHAPTERS) {
            map_state = MAP_STATE_CLEARED;
        } else if (followed_link.map == LINK_PLAY_OVER) {
            map_state = MAP_STATE_OVER;
        } else if (followed_link.map == LINK_PLAY_CLEARED) {
            map_state = MAP_STATE_CLEARED;
        } else if (followed_link.map < MAP_NONE) {
            if (chapter != followed_link.chapter) {
                chapter = followed_link.chapter;
                watched_changed[WATCHED_CHAPTER] = 1;
            }
            map_switch.map = followed_link.map;
            map_switch.stage = followed_link.stage;
            map_switch.exit = followed_link.exit;
            map_switch.family_mask = followed_link.family_mask;
            map_switch.reserve = followed_link.reserve;
        }
        followed_link_clear();
        if (map_switch.map < MAP_NONE) {
            struct {
                unsigned int exit;
                unsigned short previous;
            } saved;
            unsigned short to = map_switch.map;
            saved.previous = map_current;
            unsigned short entry_stage = map_switch.stage;
            memcpy(&saved.exit,
                   (const char *)&map_switch + offsetof(MapSwitch, exit),
                   sizeof saved.exit);
            for (int i = 0; i < UNITS; i++) {
                if (units[i].family == UNIT_CHARACTER) {
                    CharacterInfo *info = &character_infos[units[i].record];
                    if (info->in_use && info->side == SIDE_FOE &&
                        info->health_total != 0) {
                        unit_defeat_finish(i);
                    }
                }
            }
            if (map_preload_step > MAP_PRELOAD_STEP_TAKE) {
                load_queue_cancel_heap();
                preload_reset();
                map_preload_step = MAP_PRELOAD_STEP_TAKE;
                map_preload_step_state = MAP_PRELOAD_START;
            }
            stream_lists_clear();
            map_memory_save(map_current);
            map_frame_current ^= 1;
            template_family_mask = map_switch.family_mask;
            map_current = to;
            watched_changed[WATCHED_MAP] = 1;
            mark_box_list = 0;
            left_items_clear();
            map_space_reset();
            unsigned int *const &exit_at = &saved.exit;
            unsigned int exit = *exit_at;
            if ((unsigned short)exit != MAP_NONE) {
                damage_guard = 0;
                item_hit_set = 0;
                pickup_notice_shown = 0;
                play_systems_reset();
                camera_system_reset(&camera_system);
                camera_request_script.start = 0;
                camera_request_script.unit = 0;
                camera_request_script.label = REQUEST_SCRIPT_NO_LABEL;
                effect_systems_end();
            }
            contact_clear();
            piece_matrices_reset();
            map_file =
                (MapFile *)loaded_files[LOADED_MAP_FILES + map_frame_current]
                    .data;
            if (map_current != map_frame_maps[map_frame_current]) {
                load_cover_start();
                if (map_state == MAP_STATE_RUNNING &&
                    load_queue_busy_inline()) {
                    tasks_hold_for_load();
                    while (load_queue_busy_inline()) {
                        task_yield(1);
                        load_cover_queue();
                    }
                    tasks_release_after_load();
                    map_file_load(true);
                } else {
                    map_file_load(true);
                }
            }
            if ((unsigned short)exit == MAP_NONE) {
                map_frame_place_between(saved.previous, to, map_frame_current);
            } else {
                map_frame_clear(map_frame_current);
            }
            map_file_sections_resolve(map_sections, map_file);
            room_stage_ids_load(map_sections[MAP_SECTION_SPACE]);
            // the stages the new map keeps, and a place for the entry stage
            unsigned short kept[STAGES + 1];
            // with an exit, the old map is left behind: end its loaded stages,
            // but for those the new map uses
            if ((unsigned short)saved.exit != MAP_NONE) {
                struct {
                    unsigned char reserve_only;
                    char state;
                    unsigned char at;
                    unsigned char count;
                } cursor;
                char &state = cursor.state;
                unsigned char &reserve_only = cursor.reserve_only;
                unsigned short stage;
                cursor.at = 0;
                cursor.count = space_kept_stages_collect(
                    map_sections[MAP_SECTION_SPACE], kept, STAGES);
                while (load_record_next_byte(&cursor.at, &state, &reserve_only,
                                             NULL, &stage)) {
                    if (state == LOAD_RECORD_DONE && reserve_only != 1 &&
                        stage != STAGE_ID_NONE && stage != entry_stage) {
                        int i;
                        for (i = 0; i < cursor.count; i++) {
                            if (stage == kept[i]) {
                                break;
                            }
                        }
                        // @hack redundant: the count tested above 0, which
                        // i < cursor.count implies
                        if (!(i < cursor.count && cursor.count > 0)) {
                            stage_end_and_move_units(stage);
                        }
                    }
                }
            }
            // let go of the neighbour machine's reserves
            {
                struct {
                    char state;
                    unsigned char reserve_only;
                    unsigned char count;
                    unsigned char at;
                } cursor;
                unsigned short stage;
                cursor.at = 0;
                while (load_record_next_byte(&cursor.at, &cursor.state,
                                             &cursor.reserve_only, NULL,
                                             &stage)) {
                    if (cursor.state == LOAD_RECORD_DONE &&
                        cursor.reserve_only == 1) {
                        file_blocks_unkeep_owner(stage);
                        load_queue_unload_owner(stage);
                        stage_end_and_move_units(stage);
                    }
                }
            }
            // leaving MAP_BOFF_01 also releases files for unbuilt stages
            if (saved.previous == MAP_BOFF_01) {
                struct {
                    char state;
                    unsigned char reserve_only;
                    unsigned char at;
                    unsigned char count;
                } cursor;
                unsigned short stage;
                cursor.at = 0;
                while (load_record_next_byte(&cursor.at, &cursor.state, NULL,
                                             NULL, &stage)) {
                    if (cursor.state == LOAD_RECORD_DONE &&
                        stage_find_inline(stage) == STAGE_NONE) {
                        file_blocks_unkeep_owner(stage);
                        load_queue_unload_owner(stage);
                        // @hack redundant: the end of a stage id no stage
                        // holds, which ends nothing
                        stage_end_and_move_units(stage);
                    }
                }
            }
            if (!map_stages_resident(entry_stage)) {
                load_cover_start();
                if (map_state == MAP_STATE_RUNNING) {
                    if (load_queue_busy_inline()) {
                        world_paused = 1;
                        tasks_hold(play_tasks);
                        if (game_mode_running != MODE_MISSION_PLAY &&
                            (tasks[RUMBLE_TASK].flags & TASK_ALIVE)) {
                            tasks[RUMBLE_TASK].flags |= TASK_HELD;
                        }
                        play_hold = PLAY_TASKS_HELD;
                        while (load_queue_busy_inline()) {
                            task_yield(1);
                            load_cover_queue();
                        }
                        world_paused = 0;
                        tasks_release(play_tasks);
                        tasks[RUMBLE_TASK].flags &= ~TASK_HELD;
                        play_hold = PLAY_TASKS_RUNNING;
                        if (menus_out) {
                            world_paused = 1;
                            tasks_hold(hold_tasks);
                        }
                    }
                    map_stages_load(to, entry_stage, true);
                } else {
                    map_stages_load(to, entry_stage, true);
                }
            }
            events_load(map_sections[MAP_SECTION_EVENTS]);
            volumes_load(map_sections[MAP_SECTION_VOLUMES]);
            stream_areas_load(map_sections[MAP_SECTION_SPACE]);
            placements_group_data_load();
            // unload stages placed by the old map, then rebuild resident stages
            // using the new map's placement commands
            Stage *slot = stages;
            for (int i = 0; i < STAGES; i++, slot++) {
                if (slot->used) {
                    stage_unload(slot);
                }
            }
            {
                struct {
                    char state;
                    unsigned char count;
                    unsigned char at;
                    unsigned char reserve_only;
                } cursor;
                unsigned short stage;
                cursor.at = 0;
                // @hack redundant: a search of kept and the entry stage for
                // each stage built, whose result nothing reads
                cursor.count = space_kept_stages_collect(
                    map_sections[MAP_SECTION_SPACE], kept, STAGES);
                kept[cursor.count++] = entry_stage;
                while (load_record_next_byte(&cursor.at, &cursor.state,
                                             &cursor.reserve_only, NULL,
                                             &stage)) {
                    if (cursor.state == LOAD_RECORD_DONE &&
                        cursor.reserve_only != 1 && stage != STAGE_ID_NONE) {
                        file_blocks_keep_owner(stage);
                        if (stage_build(to, stage,
                                        map_sections[MAP_SECTION_SPACE]) ==
                            STAGE_BUILD_DONE) {
                            stage_rooms_take(stage,
                                             map_sections[MAP_SECTION_ROOMS]);
                            for (unsigned char k = 0; k < cursor.count; ++k) {
                                if (stage == kept[k]) {
                                    break;
                                }
                            }
                            stage_collision_rebuild(stage);
                        }
                    }
                }
            }
            map_memory_restore_events(map_current);
            map_memory_restore_placements(
                map_current,
                (MapPlacement *)map_sections[MAP_SECTION_PLACEMENTS]);
            if ((unsigned short)saved.exit == MAP_NONE) {
                lighting_move_start_from_other_map(0, SWITCH_BLEND_STEPS);
                fog_change_ask(0, SWITCH_BLEND_STEPS);
                map_entrance = MAP_NONE;
                units[0].stage = entry_stage;
                units[0].room = ROOM_NONE;
                map_state = MAP_STATE_RUNNING;
            } else {
                lighting_move_start_from_other_map(0, 0);
                fog_change_ask(0, 0);
                map_entrance = (unsigned short)saved.exit;
                player_state_save_with_map_in_frame(INSTALL_LIST_NONE,
                                                    units[0].position,
                                                    &units[0].matrices[0]);
                unit_remove_character(0, &units[0]);
                player_start_place(
                    false, (MapPlacement *)map_sections[MAP_SECTION_PLACEMENTS],
                    map_sections[MAP_SECTION_START]);
                stage_pieces_hide(entry_stage);
                rooms_update(ROOMS_UPDATE_CAMERA_AND_MUSIC);
                map_state = MAP_STATE_STARTED;
            }
            camera_areas_paused = 0;
            camera_areas_paused_before = 0;
            camera_area_request.step = CAMERA_AREA_STEP_NONE;
            camera_area_request.unk_75 = 0;
            camera_area_request.command = 0;
            channels_filtered = 0;
            channels_filter_set(0);
            camera_water_state();
            water_lighting_above = WATER_NONE;
            water_lighting_under = WATER_NONE;
            if (map_sections[MAP_SECTION_FOG]) {
                // @hack redundant: all water states run the same code, so
                // the switch could be omitted
                switch (camera_water_state()) {
                case CAMERA_WATER_STAYED_ABOVE:
                case CAMERA_WATER_LEFT:
                    if (water_fogs_blending == 1) {
                        water_fogs_from[WATER_FOG_ABOVE] =
                            water_fogs_blended[WATER_FOG_ABOVE];
                        water_fogs_from[WATER_FOG_UNDER] =
                            water_fogs_blended[WATER_FOG_UNDER];
                        water_fogs_from[WATER_FOG_SURFACE] =
                            water_fogs_blended[WATER_FOG_SURFACE];
                    }
                    break;
                case CAMERA_WATER_ENTERED:
                case CAMERA_WATER_STAYED_UNDER:
                    if (water_fogs_blending == 1) {
                        water_fogs_from[WATER_FOG_ABOVE] =
                            water_fogs_blended[WATER_FOG_ABOVE];
                        water_fogs_from[WATER_FOG_UNDER] =
                            water_fogs_blended[WATER_FOG_UNDER];
                        water_fogs_from[WATER_FOG_SURFACE] =
                            water_fogs_blended[WATER_FOG_SURFACE];
                    }
                    break;
                }
                water_fog_indices[WATER_ABOVE][WATER_FOG_ABOVE] = WATER_NONE;
                water_fog_indices[WATER_ABOVE][WATER_FOG_UNDER] = WATER_NONE;
                water_fog_indices[WATER_ABOVE][WATER_FOG_SURFACE] = WATER_NONE;
                water_fog_indices[WATER_UNDER][WATER_FOG_ABOVE] = WATER_NONE;
                water_fog_indices[WATER_UNDER][WATER_FOG_UNDER] = WATER_NONE;
                water_fog_indices[WATER_UNDER][WATER_FOG_SURFACE] = WATER_NONE;
                water_fogs_blending = 0;
                water_fogs_blend_frame = 0;
                water_fogs_blend_frames = 0;
            }
            stage_signals_clear_unloaded();
            color_list_read(map_sections[MAP_SECTION_COLOURS], units[0].stage);
            // again, since map_memory_restore_placements has given placements
            // back their commands
            placements_group_data_load();
            saved_game.event_flags[EVENT_FLAG_LAST_MAP] = 0;
            if (game_mode_running == MODE_MISSION_PLAY) {
                unsigned short map = map_current;
                if (map < MAP_LIVE_STORY_00 || map > MAP_LIVE_STORY_03) {
                    // @hack redundant: the outer condition already selects a
                    // mission outside live story. mission_link_offsets always
                    // replaces the data file's link table here
#ifdef NGB_ARM64
                    const MissionLinkOffset *offsets = mission_link_offsets;
#else
                    int *offsets =
                        (int *)((char *)DATA_FILE + data_header()->links);
                    if (map < MAP_LIVE_STORY_00 || map > MAP_LIVE_STORY_03) {
                        offsets = mission_link_offsets;
                    }
#endif
                    // chapter_links_build links the last map to MAP_IDS
                    for (DataLink *link =
                             (DataLink *)((char *)DATA_FILE + offsets[0]);
                         link->map != MAP_NONE; link++) {
                        if (link->map == map && link->to == MAP_IDS) {
                            saved_game.event_flags[EVENT_FLAG_LAST_MAP] = 1;
                            break;
                        }
                    }
                    // @hack redundant: a search of the saved chapter row for
                    // the map, whose result nothing reads
                    int row = saved_game.chapter_row;
                    if (row <= CHAPTER_ROW_SEARCHED_LAST) {
                        for (int i = 0; i < CHAPTER_ROW_MAPS; i++) {
                            int entry = chapter_rows[row][i];
                            if (entry == CHAPTER_MAP_END ||
                                map == chapter_maps[entry].map) {
                                break;
                            }
                        }
                    }
                    switch_clear_color.c[0] = 255.0F;
                    switch_clear_color.c[1] = 255.0F;
                    switch_clear_color.c[2] = 255.0F;
                    switch_clear_color.c[3] = 255.0F;
                    screen_clear_pending = 1;
                    screen_clear_color = switch_clear_color;
                }
            }
            load_cover_end();
            stream_reset();
            switched = true;
        }
        map_switch_clear();
    }
    return switched;
}

// load the current map's file into its frame, and wait for it. where hold_play
// is 0, the wait counts as a menu out instead
void map_file_load(bool hold_play)
{
    if (hold_play) {
        world_paused = 1;
        tasks_hold(play_tasks);
        if (game_mode_running != MODE_MISSION_PLAY &&
            (tasks[RUMBLE_TASK].flags & TASK_ALIVE)) {
            tasks[RUMBLE_TASK].flags |= TASK_HELD;
        }
        play_hold = PLAY_TASKS_HELD;
    } else {
        menus_out++;
    }
    int frame = map_frame_current;
    map_file = (MapFile *)loaded_files[LOADED_MAP_FILES + frame].data;
    load_queue_unload_range((FileAddress)map_file,
                            (FileAddress)map_file + MAP_FILE_RELEASE_SIZE);
    file_list_clear(&load_list);
    load_queue_map_row(map_current, (FileAddress)map_file,
                       (FileAddress)map_file + LOADED_MAP_FILE_SIZE);
    map_frame_maps[frame] = MAP_NONE;
    while (load_queue_busy_inline()) {
        task_yield(1);
        load_cover_queue();
    }
    map_frame_maps[frame] = map_current;
    if (hold_play) {
        tasks_release_after_load();
    } else if (menus_out > 0) {
        menus_out--;
    }
}

// check residency of the requested stage and every stage the map keeps
bool map_stages_resident(unsigned short stage)
{
    unsigned short kept[STAGES];
    bool resident = true;
    unsigned char count = space_kept_stages_collect(
        map_sections[MAP_SECTION_SPACE], kept, STAGES);
    for (unsigned char i = 0; i < count; i++) {
        file_list_clear(&load_list);
        load_list_add_placements(map_sections[MAP_SECTION_SPACE], kept[i],
                                 stage_reserve(kept[i]),
                                 map_sections[MAP_SECTION_PLACEMENTS],
                                 map_sections[MAP_SECTION_EVENTS]);
        if (!file_list_is_resident(0, 0, &load_list, kept[i], 0)) {
            resident = false;
        }
    }
    file_list_clear(&load_list);
    int reserve = map_switch.reserve;
    if (!reserve) {
        reserve = stage_reserve(stage);
    }
    load_list_add_placements(map_sections[MAP_SECTION_SPACE], stage, reserve,
                             map_sections[MAP_SECTION_PLACEMENTS],
                             map_sections[MAP_SECTION_EVENTS]);
    if (!file_list_is_resident(0, 0, &load_list, stage, 0)) {
        resident = false;
    }
    return resident;
}

// load and keep the files of each stage the current map keeps, bound to map,
// and then those of stage. hold_play is as map_file_load has it
void map_stages_load(unsigned short map, unsigned short stage, bool hold_play)
{
    unsigned short kept[STAGES];
    if (hold_play) {
        world_paused = 1;
        tasks_hold(play_tasks);
        if (game_mode_running != MODE_MISSION_PLAY &&
            (tasks[RUMBLE_TASK].flags & TASK_ALIVE)) {
            tasks[RUMBLE_TASK].flags |= TASK_HELD;
        }
        play_hold = PLAY_TASKS_HELD;
    } else {
        menus_out++;
    }
    unsigned char count = space_kept_stages_collect(
        map_sections[MAP_SECTION_SPACE], kept, STAGES);
    for (unsigned char i = 0; i < count; i++) {
        file_list_clear(&load_list);
        load_list_add_placements(map_sections[MAP_SECTION_SPACE], kept[i],
                                 stage_reserve(kept[i]),
                                 map_sections[MAP_SECTION_PLACEMENTS],
                                 map_sections[MAP_SECTION_EVENTS]);
        load_list_add_kinds(map_sections[MAP_SECTION_FAMILIES], kept[i]);
        load_queue_bound_list(map, kept[i]);
        while (load_queue_busy_inline()) {
            task_yield(1);
            load_cover_queue();
        }
        file_blocks_keep_owner(kept[i]);
    }
    file_list_clear(&load_list);
    int reserve;
    if (map_switch.reserve) {
        reserve = map_switch.reserve;
    } else {
        reserve = stage_reserve(stage);
    }
    load_list_add_placements(map_sections[MAP_SECTION_SPACE], stage, reserve,
                             map_sections[MAP_SECTION_PLACEMENTS],
                             map_sections[MAP_SECTION_EVENTS]);
    if (!count) {
        load_list_add_kinds(map_sections[MAP_SECTION_FAMILIES], stage);
    }
    load_queue_list(map, stage);
    while (load_queue_busy_inline()) {
        task_yield(1);
        load_cover_queue();
    }
    file_blocks_keep_owner(stage);
    if (hold_play) {
        tasks_release_after_load();
    } else if (menus_out > 0) {
        menus_out--;
    }
}

void map_switch_for_scene(unsigned short map, unsigned short stage,
                          unsigned char with_characters,
                          unsigned char with_objects, unsigned char with_items,
                          int reserve)
{
    unsigned short kept[STAGES];
    map_state = MAP_STATE_NONE;
    if (load_queue_busy_inline()) {
        world_paused = 1;
        tasks_hold(play_tasks);
        if (game_mode_running != MODE_MISSION_PLAY &&
            (tasks[RUMBLE_TASK].flags & TASK_ALIVE)) {
            tasks[RUMBLE_TASK].flags |= TASK_HELD;
        }
        play_hold = PLAY_TASKS_HELD;
        while (load_queue_busy_inline()) {
            task_yield(1);
        }
        tasks_release_after_load();
    }
    play_reset();
    if (map != MAP_NONE && !map_row_file_address(map)) {
        other_map_load(map);
    }
    map_frame_current ^= 1;
    map_frame_clear(map_frame_current);
    template_family_mask =
        family_mask_from_flags(with_characters, with_objects, with_items);
    map_current = map;
    watched_changed[WATCHED_MAP] = 1;
    map_file =
        (MapFile *)loaded_files[LOADED_MAP_FILES + map_frame_current].data;
    map_file_sections_resolve(map_sections, map_file);
    file_blocks_set_kept_in_range(file_heap_low(), file_heap_high(), 0);
    unsigned char count = space_kept_stages_collect(
        map_sections[MAP_SECTION_SPACE], kept, STAGES);
    for (unsigned char i = 0; i < count; i++) {
        file_blocks_keep_owner(kept[i]);
    }
    file_blocks_keep_owner(stage);
    if (!scene_stages_resident(scene_current, map, stage, with_characters,
                               with_objects, with_items, reserve)) {
        scene_stages_load(scene_current, map, stage, with_characters,
                          with_objects, with_items, reserve);
    }
    room_stage_ids_load(map_sections[MAP_SECTION_SPACE]);
    events_load(map_sections[MAP_SECTION_EVENTS]);
    volumes_load(map_sections[MAP_SECTION_VOLUMES]);
    stream_areas_load(map_sections[MAP_SECTION_SPACE]);
    placements_group_data_load();
    count = space_kept_stages_collect(map_sections[MAP_SECTION_SPACE], kept,
                                      STAGES);
    for (unsigned char i = 0; i < count; i++) {
        stage_build(map, kept[i], map_sections[MAP_SECTION_SPACE]);
        stage_rooms_take(kept[i], map_sections[MAP_SECTION_ROOMS]);
        stage_collision_rebuild(kept[i]);
    }
    stage_build(map, stage, map_sections[MAP_SECTION_SPACE]);
    stage_rooms_take(stage, map_sections[MAP_SECTION_ROOMS]);
    stage_collision_rebuild(stage);
    player_start_place(false,
                       (MapPlacement *)map_sections[MAP_SECTION_PLACEMENTS],
                       map_sections[MAP_SECTION_START]);
    stage_pieces_hide(stage);
    lighting_reset();
    // load_cover_end, but for the HUD, which stays hidden
    if (load_cover_active == 1) {
        loading_mark_state = LOADING_MARK_SLIDING_OUT;
        load_cover_active = 0;
    }
    hud_shown = 0;
    corner_icons_reset();
}

bool scene_stages_resident(unsigned short scene, unsigned short map,
                           unsigned short stage, unsigned char with_characters,
                           unsigned char with_objects, unsigned char with_items,
                           int reserve)
{
    bool resident = true;
    if (map != MAP_NONE) {
        MapFile *file = (MapFile *)map_row_file_address(map);
        MapFile *saved = map_file;
        map_file = file;
        unsigned int *sections[MAP_SECTIONS];
        map_file_sections_resolve(sections, file);
        unsigned short kept[STAGES];
        unsigned char count = space_kept_stages_collect(
            sections[MAP_SECTION_SPACE], kept, STAGES);
        for (unsigned char i = 0; i < count; i++) {
            unsigned char mask = template_family_mask;
            template_family_mask = family_mask_from_flags(
                with_characters, with_objects, with_items);
            file_list_clear(&load_list);
            load_list_add_placements(
                sections[MAP_SECTION_SPACE], kept[i],
                stage_reserve_find(kept[i], sections[MAP_SECTION_RESERVES]),
                sections[MAP_SECTION_PLACEMENTS], sections[MAP_SECTION_EVENTS]);
            template_family_mask = mask;
            if (!file_list_is_resident(0, 0, &load_list, kept[i], 0)) {
                resident = false;
            }
        }
        unsigned char mask = template_family_mask;
        template_family_mask =
            family_mask_from_flags(with_characters, with_objects, with_items);
        file_list_clear(&load_list);
        load_list_add_placements(
            sections[MAP_SECTION_SPACE], stage,
            reserve ? reserve
                    : stage_reserve_find(stage, sections[MAP_SECTION_RESERVES]),
            sections[MAP_SECTION_PLACEMENTS], sections[MAP_SECTION_EVENTS]);
        template_family_mask = mask;
        if (!file_list_is_resident(0, 0, &load_list, stage, 0)) {
            resident = false;
        }
        map_file = saved;
    }
    file_list_clear(&load_list);
    if (scene_unit_files_due) {
        load_list_add_scene_units(scene);
        if (!file_list_is_resident(0, 0, &load_list, stage, 0)) {
            resident = false;
        }
        scene_unit_files_due = 0;
    } else {
        load_list = load_list_kept;
        file_list_clear(&load_list_kept);
        if (!file_list_is_resident(0, 0, &load_list, stage, 0)) {
            resident = false;
        }
    }
    load_list_kept = load_list;
    return resident;
}

// with play held, load and keep the files of the map's kept stages, of stage
// and of the scene's units. scene_stages_resident checks the kept stages with
// the map's reserves, not the 0 used here, and leaves out the unit families
//
// with a map, load_list_kept must hold the units' files, as
// scene_stages_resident leaves it, and is cleared. for MAP_NONE the units'
// files load for the player's stage
void scene_stages_load(unsigned short scene, unsigned short map,
                       unsigned short stage, unsigned char with_characters,
                       unsigned char with_objects, unsigned char with_items,
                       int reserve)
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
        unsigned int *sections[MAP_SECTIONS];
        map_file_sections_resolve(sections, map_file);
        template_family_mask =
            family_mask_from_flags(with_characters, with_objects, with_items);
        unsigned short kept[STAGES];
        unsigned char count = space_kept_stages_collect(
            sections[MAP_SECTION_SPACE], kept, STAGES);
        for (unsigned char i = 0; i < count; i++) {
            file_list_clear(&load_list);
            load_list_add_placements(sections[MAP_SECTION_SPACE], kept[i], 0,
                                     sections[MAP_SECTION_PLACEMENTS],
                                     sections[MAP_SECTION_EVENTS]);
            load_list_add_kinds(sections[MAP_SECTION_FAMILIES], kept[i]);
            load_queue_kept_bound_list(scene, map, kept[i]);
            while (load_queue_busy_inline()) {
                task_yield(1);
            }
            file_blocks_keep_owner(kept[i]);
        }
        load_list = load_list_kept;
        file_list_clear(&load_list_kept);
        load_list_add_placements(
            sections[MAP_SECTION_SPACE], stage,
            reserve ? reserve
                    : stage_reserve_find(stage, sections[MAP_SECTION_RESERVES]),
            sections[MAP_SECTION_PLACEMENTS], sections[MAP_SECTION_EVENTS]);
        if (!count) {
            load_list_add_kinds(map_sections[MAP_SECTION_FAMILIES], stage);
        }
        load_queue_list(map, stage);
        while (load_queue_busy_inline()) {
            task_yield(1);
        }
    } else {
        stage = units[0].stage;
        file_list_clear(&load_list);
        load_list_add_scene_units(scene);
        load_queue_kept_list(scene, MAP_NONE, stage);
        while (load_queue_busy_inline()) {
            task_yield(1);
        }
    }
    file_blocks_keep_owner(stage);
    tasks_release_after_load();
    map_state = MAP_STATE_NONE;
}
