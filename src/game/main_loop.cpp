#include <stdio.h>
#include "file/block.h"
#include "file/load.h"
#include "file/loaded.h"
#include "file/partition.h"
#include "game/boot.h"
#include "game/chapter.h"
#include "game/mode.h"
#include "game/mode_files.h"
#include "game/play.h"
#include "game/world.h"
#include "input/pad.h"
#include "map/map.h"
#include "menu/level.h"
#include "menu/request.h"
#include "menu/saves_screen.h"
#include "online/screen.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "sound/play.h"
#include "system/task.h"
#include "ui/notice.h"
#include "game/main_loop/text.inc"

void mode_title_launch_step(void);
void mode_load_game_step(void);
unsigned char load_game_proceed(void);
void mode_player_set_select_step(void);

unsigned char movie_14_played = 0;

unsigned char unread_bbba38 = 0;

unsigned char play_retried = 0;

FileAddress online_unload_start;

int next_mode;

unsigned char mode_files_state;

unsigned char game_mode;

unsigned char game_mode_before;

unsigned char movie_playing;

unsigned char online_choice;

unsigned char game_mode_running;

unsigned int language;

unsigned char mode_left;

unsigned char online_level;

void game_main_loop(void)
{
    game_boot();
#ifdef NGB_ARM64
    game_modes_run();
}

void game_modes_run(void)
{
#endif
    for (;;) {
        task_leave(1);
        restart_on_request();
        mode_files_step();
        if (mode_files_state != MODE_FILES_LOADED) {
            continue;
        }
        histories_shift();
        switch (game_mode) {
        case MODE_ATTRACT:
            mode_attract_step();
            break;
        case MODE_MAIN_MENU:
            mode_main_menu_step();
            break;
        case MODE_NEW_GAME:
            mode_new_game_step();
            break;
        case MODE_LOAD_GAME:
            mode_load_game_step();
            break;
        case MODE_OPTIONS:
            mode_options_step();
            break;
        case MODE_PLAY:
            mode_play_step();
            break;
        case MODE_ONLINE:
            mode_online_step();
            break;
        case MODE_VIEWER:
            mode_viewer_step();
            break;
        case MODE_LAUNCH_MENU:
            mode_launch_menu_step();
            break;
        case MODE_PLAY_END:
            mode_play_end_step();
            break;
        case MODE_MISSION_PLAY:
            mode_mission_play_step();
            break;
        case MODE_MISSION_SELECT:
            mode_mission_select_step();
            break;
        case MODE_PLAYER_SET_SELECT:
            mode_player_set_select_step();
            break;
        case MODE_DIFFICULTY_SELECT:
            mode_difficulty_select_step();
            break;
        case MODE_CHAPTER_ROW_RETURN:
            mode_chapter_row_return_step();
            break;
        case MODE_MENU_FADE:
            mode_menu_fade_step();
            break;
        case MODE_TITLE_LAUNCH:
            mode_title_launch_step();
            break;
        case MODE_FINISH:
            mode_finish_step();
            break;
        case MODE_20:
            mode_20_step();
            break;
        }
        if (game_mode != game_mode_running) {
            mode_files_state = MODE_FILES_RELEASE;
            mode_left = game_mode_running;
        }
        game_mode_before = game_mode_running;
        game_mode_running = game_mode;
        play_hold_update();
    }
}

void mode_title_launch_step(void)
{
    mode_menu_task_step(MENU_TASK_TITLE_LAUNCH);
}

void mode_load_game_step(void)
{
    if (game_mode_before != game_mode) {
        save_entry = &saved_game;
        save_entry_size = sizeof(SavedGame);
        menu_task_start(MENU_TASK_LOAD_GAME, TASK_MENUS);
        saved_game.online_map = MAP_NONE;
        online_choice = 0;
        online_level = ONLINE_LEVEL_NONE;
        movie_14_played = 0;
        unread_bbba38 = 0;
        play_retried = 0;
        return;
    }
    if (!menu_done) {
        return;
    }
    if (next_mode & NEXT_MODE_SAVE_SLOT) {
        if (load_game_proceed() == 1) {
            game_mode = saved_game.chapter == CHAPTER_NONE ? MODE_PLAY
                                                           : MODE_MISSION_PLAY;
            saved_game.save_slot = next_mode;
            if (saved_game.play_time <
                system_save.slot_play_times[saved_game.save_slot]) {
                saved_game.play_time =
                    system_save.slot_play_times[saved_game.save_slot];
            }
            return;
        }
        // force a fresh load of the menu files
        game_mode_running = MODE_NONE;
        game_mode = MODE_LOAD_GAME;
    } else {
        menu_levels.levels[0].restore_item = 1;
        game_mode = next_mode;
    }
}

// return 1 after loading. online saves show a notice until the player backs
// out, then return 0
unsigned char load_game_proceed(void)
{
    char path[0x200];
    unsigned char answer = 1;
    if (saved_game.online_map < MAP_NONE) {
        unsigned char waiting = 1;
        file_blocks_set_kept_in_range(
            (FileAddress)loaded_files[LOADED_PLAY_FILES].data, file_heap_high(),
            0);
        load_queue_unload_range(
            (FileAddress)loaded_files[LOADED_PLAY_FILES].data,
            file_heap_high());
        online_unload_start = (FileAddress)loaded_files[LOADED_PLAY_FILES].data;
        online_load_refused_notice_start();
        do {
            if (pads[player_pads[0]].pressed & (PAD_BACK | PAD_B)) {
                bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
                notice_clear();
                answer = 0;
                waiting = 0;
            }
            task_leave(1);
        } while (waiting);
        // the only exit from the loop clears answer, so both tests below fail
        // @hack spelling: compare answer to 1 instead of testing it directly
        if (answer == 1) {
            online_screen_reset();
            while (load_queue_busy_inline()) {
                task_leave(1);
            }
            task_leave(1);
        }
        online_unload_start = 0;
        if (answer) {
            sprintf(path, ONLINE_ARCHIVE_PATH_TEXT, 0);
            partition_open_wait(ONLINE_ARCHIVE_PARTITION, path);
        }
    } else {
        load_steps_run(0);
    }
    return answer;
}

void mode_player_set_select_step(void)
{
    mode_menu_task_step(MENU_TASK_PLAYER_SET_SELECT);
}
