// start maps and scenes outside normal play and wait for the utility drive
// cache

#include "effect/wind.h"
#include "event/template.h"
#include "file/install.h"
#include "file/list.h"
#include "file/load.h"
#include "file/rows.h"
#include "game/mode.h"
#include "game/play.h"
#include "game/requests.h"
#include "game/world.h"
#include "map/file.h"
#include "map/frame.h"
#include "map/load.h"
#include "map/load_list.h"
#include "map/map.h"
#include "map/music.h"
#include "map/placement.h"
#include "map/play.h"
#include "map/room.h"
#include "map/stream.h"
#include "menu/install_screen.h"
#include "model/file.h"
#include "save/saved_game.h"
#include "save/watched_totals.h"
#include "scene/list.h"
#include "scene/scene.h"
#include "system/task.h"
#include "unit/unit.h"

void map_start(unsigned short map);

void install_sync(void)
{
    if (game_mode_running == MODE_MISSION_PLAY) {
        install_listed_remove();
    } else {
        install_chapter_lists_prune();
    }
    if (saved_game.player_kept) {
        if (install_extra_step(saved_game.install_list) == 1) {
            install_screen_set(INSTALL_SCREEN_LOADING);
            pad_notice_allowed_in_play = 0;
            for (;;) {
                if (!install_extra_step(saved_game.install_list)) {
                    install_waiting = 0;
                    pad_notice_allowed_in_play = 1;
                }
                if (install_screen_state == INSTALL_SCREEN_OFF) {
                    break;
                }
                task_yield(1);
            }
            pad_notice_allowed_in_play = 0;
        }
    } else if (game_mode_running != MODE_MISSION_PLAY) {
        if (install_chapter_list_step() == 1) {
            install_screen_set(INSTALL_SCREEN_LOADING);
            pad_notice_allowed_in_play = 0;
            for (;;) {
                if (!install_chapter_list_step()) {
                    install_waiting = 0;
                    pad_notice_allowed_in_play = 1;
                }
                if (install_screen_state == INSTALL_SCREEN_OFF) {
                    break;
                }
                task_yield(1);
            }
            pad_notice_allowed_in_play = 0;
        }
    } else {
        if (install_map_list_step(map_current) == 1) {
            install_screen_set(INSTALL_SCREEN_LOADING);
            pad_notice_allowed_in_play = 0;
            for (;;) {
                if (!install_map_list_step(map_current)) {
                    install_waiting = 0;
                    pad_notice_allowed_in_play = 1;
                }
                if (install_screen_state == INSTALL_SCREEN_OFF) {
                    break;
                }
                task_yield(1);
            }
            pad_notice_allowed_in_play = 0;
        }
    }
    install_partitions_use_copies();
}

void map_pending_task(void)
{
    play_new_reset();
    play_state_reset();
    play_reset();
    tasks_start(play_tasks);
    scene_count = SCENES_IN_PLAY;
    task_yield(1);
    tasks_hold(play_tasks);
    for (;;) {
        task_yield(1);
        map_pending_step();
    }
}

void map_pending_step(void)
{
    map_updating = 0;
    if (scene_current == SCENE_NONE) {
        template_family_mask = 0;
    }
    if (map_state == MAP_STATE_STARTED) {
        map_state = MAP_STATE_RUNNING;
    }
    Unit *unit = units;
    for (int i = 0; i < UNITS; i++, unit++) {
        unit->fresh = 0;
    }
    if (scene_current != SCENE_NONE) {
        rooms_update(ROOMS_HOLD_CAMERA_AND_MUSIC);
        stream_step();
        if (map_state == MAP_STATE_STARTED || map_state == MAP_STATE_RUNNING) {
            wind_step();
        }
    } else {
        stream_step();
        if (map_pending != MAP_NONE) {
            map_start(map_pending);
            map_pending = MAP_NONE;
        }
        if (scene_pending != SCENE_NONE) {
            music_up = 1;
            event_music_held = 0;
            music_overriding = 0;
            event_music = -1;
            music_override = -1;
            file_list_clear(&load_list);
            load_list_add_scene_files(scene_pending);
            if (!file_list_is_resident(0, 0, &load_list, FILE_KEY_NONE, 1)) {
                scene_files_load_blocking(scene_pending);
            }
            scene_play(scene_pending);
            scene_pending = SCENE_NONE;
        }
    }
    map_step_end();
    map_updating = 0;
}

// flip frames and load only the map file and the player's files. map_starting
// keeps loading_busy true until both loads finish
void map_start(unsigned short map)
{
    map_starting = 1;
    map_state = MAP_STATE_STARTING;
    map_current = map;
    watched_changed[WATCHED_MAP] = 1;
    play_reset();
    map_entrance = 0;
    row_choices_reset();
    map_file = map_frame_flip_load();
    map_file_sections_resolve(map_sections, map_file);
    inventory_start(map_sections[MAP_SECTION_START]);
    room_stage_ids_load(map_sections[MAP_SECTION_SPACE]);
    player_files_load((MapPlacement *)map_sections[MAP_SECTION_PLACEMENTS],
                      map_sections[MAP_SECTION_START]);
    map_starting = 0;
    player_start_place(true,
                       (MapPlacement *)map_sections[MAP_SECTION_PLACEMENTS],
                       map_sections[MAP_SECTION_START]);
}
