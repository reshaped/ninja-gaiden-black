#ifdef NGB_ARM64
#include <stdio.h>
#include <stdlib.h>
#endif
#include <string.h>
#include "file/block.h"
#include "file/list.h"
#include "file/load.h"
#include "file/loaded.h"
#include "file/rows.h"
#include "game/chapter.h"
#include "game/mode.h"
#include "game/play.h"
#include "game/screens.h"
#include "game/world.h"
#include "map/ids.h"
#include "map/link.h"
#include "map/map.h"
#include "map/request.h"
#include "online/logon_screen.h"
#include "save/player_state.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "scene/list.h"
#include "scene/loads.h"
#include "sound/play.h"
#include "stage/stage.h"
#include "system/task.h"

// chapter IDs at or above this limit fall back to 0
#define SAVED_CHAPTER_LIMIT 100

void saved_game_reset_keeping(void);

unsigned char chapter_rows[CHAPTER_ROWS][CHAPTER_ROW_MAPS] = {
#include "game/play_begin/chapter_rows.inc"
};

void play_begin(void)
{
    unsigned char row_maps[CHAPTER_ROW_MAPS];
    chapter_links_set();
    screens_reset();
    play_new_reset();
    play_state_reset();
    if (saved_game.player_kept == 1) {
        if (saved_game.reset_for_play) {
            saved_game_reset_for_play();
        } else if (saved_game.reset_keeping_slot) {
            unsigned char save_slot = saved_game.save_slot;
            saved_game_reset_keeping();
            saved_game.save_slot = save_slot;
        } else {
            play_state_restore();
        }
    } else {
        saved_game_reset_keeping();
        if (saved_game.online_map < MAP_NONE) {
#ifdef NGB_ARM64
            // the copy below has no source here, and nothing after it could
            // be trusted
            fprintf(stderr, "online level in map %d has no title to save\n",
                    saved_game.online_map);
            abort();
#else
            saved_game.online_xuid = online_identity.xuid;
            saved_game.tournament = 0;
            strcpy(saved_game.user_name, online_identity.name);
            // @hack spelling: pass the null pointer through a local
            const char *from = 0;
            // @bug memory: the save list takes its 64-byte title from address
            // 0. the copy faults if the first page is unmapped
            memcpy(saved_game.summary_title, from,
                   sizeof(saved_game.summary_title));
#endif
        }
    }
    if (!saved_game.difficulty) {
        system_save.difficulty_0_played = 1;
    }
    memset(puzzle_results, 0, sizeof(puzzle_results));
    channels_filtered = 0;
    channels_filter_set(0);
    // @hack redundant: all three branches set the same scene count
    if (saved_game.tournament <= 1) {
        scene_count = SCENES_IN_PLAY;
    } else if (saved_game.tournament == 2) {
        scene_count = SCENES_IN_PLAY;
    } else if (saved_game.tournament >= 3) {
        scene_count = SCENES_IN_PLAY;
    }
    player_script_setup_read();
    FileAddress low = (FileAddress)loaded_files[LOADED_PLAY_FILES].data;
    FileAddress high = (FileAddress)loaded_files[LOADED_HEAP_HIGH].data;
    file_blocks_set_kept_in_range(low, high, 0);
    load_queue_unload_range(low, high);
    while (load_queue_busy_inline()) {
        task_yield(1);
    }
    row_choices_reset();
    // @hack redundant: load_list is cleared before the copy is used
    load_list = load_list_kept;
    file_list_clear(&load_list_kept);
    file_list_clear(&load_list);
    if (game_mode_running == MODE_MISSION_PLAY && !saved_game.player_kept) {
        // @hack spelling: keep the same translation as play_mode_kind even
        // though only CHAPTER_SOURCE_ROW takes a separate path here
        int source = CHAPTER_SOURCE_DEFAULT;
        if (saved_game.play_mode == PLAY_MODE_CHAPTER_ROW) {
            source = CHAPTER_SOURCE_ROW;
        } else if (saved_game.play_mode == PLAY_MODE_MISSION) {
            source = CHAPTER_SOURCE_MISSION;
        }
        chapter = 0;
        chapter_current = chapter_current_of(0);
        if (saved_game.chapter >= SAVED_CHAPTER_LIMIT) {
            saved_game.chapter = 0;
        }
        if (source == CHAPTER_SOURCE_ROW) {
            saved_game.chapter_row = saved_game.chapter;
            if (saved_game.chapter != CHAPTER_ROW_LIVE_STORY) {
                saved_game.event_flags[EVENT_FLAG_LAST_MAP] = 0;
                map_next = chapter_map_at(chapter_rows[saved_game.chapter][0]);
                if (chapter_row_maps(saved_game.chapter, row_maps) < 2) {
                    saved_game.event_flags[EVENT_FLAG_LAST_MAP] = 1;
                }
            } else {
                map_next = MAP_LIVE_STORY_01;
            }
        } else {
            map_next = chapter_map_at(saved_game.chapter);
            saved_game.event_flags[EVENT_FLAG_LAST_MAP] = 1;
        }
        map_next_stage = STAGE_ID_NONE;
    }
    sound_stop_all();
    tasks_start(play_tasks);
    play_reset();
}

// keep the current selections across a reset
// @hack spelling: preserve fields out of declaration order
void saved_game_reset_keeping(void)
{
    unsigned char difficulty = saved_game.difficulty;
    unsigned char player_set_chosen = saved_game.player_set_chosen;
    unsigned char saved_chapter = saved_game.chapter;
    unsigned char chapter_row = saved_game.chapter_row;
    unsigned char play_mode = saved_game.play_mode;
    unsigned short online_map = saved_game.online_map;
    saved_game_reset(&saved_game);
    saved_game.difficulty = difficulty;
    saved_game.player_set_chosen = player_set_chosen;
    saved_game.chapter = saved_chapter;
    saved_game.chapter_row = chapter_row;
    saved_game.play_mode = play_mode;
    saved_game.online_map = online_map;
}
