#include <stdio.h>
#include "file/loaded.h"
#include "file/partition.h"
#include "game/boot.h"
#include "game/data_file.h"
#include "game/difficulty.h"
#include "game/mode.h"
#include "game/world.h"
#include "map/map.h"
#include "online/screen.h"
#include "save/saved_game.h"
#include "save/watched_totals.h"
#include "system/task.h"
#include "game/online_mode/text.inc"

unsigned char unread_d52951;

void mode_online_step(void)
{
    char path[512];
    if (game_mode_before != game_mode) {
        unread_d52951 = 0;
        saved_game_reset(&saved_game);
        task_start(ONLINE_SCREEN_TASK, online_screen_task);
        online_choice = 0;
        online_level = ONLINE_LEVEL_NONE;
        saved_game.online_map = MAP_NONE;
        movie_14_played = 0;
        unread_bbba38 = 0;
        play_retried = 0;
        watched_totals_take();
    } else if (online_choice) {
        task_end(ONLINE_SCREEN_TASK);
        if (online_choice == ONLINE_EXIT_OPTIONS) {
            options_from_online = 1;
            game_mode = MODE_OPTIONS;
            online_choice = 0;
        } else if (online_level != ONLINE_LEVEL_NONE && online_level != 0) {
            unsigned char level = online_level - 1;
            online_choice = 0;
            // @bug mismatched-call: sprintf gets a null directory. the
            // resulting path starts with (null) and names neither the disc nor
            // the utility drive
            sprintf(path, ONLINE_ARCHIVE_PATH_TEXT, 0);
            partition_open_wait(ONLINE_ARCHIVE_PARTITION, path);
            load_steps_run(0);
            DataFile *data = DATA_FILE;
            OnlineLevels *levels =
                (OnlineLevels *)((char *)data + data->online_levels);
            if (level < levels->count) {
                saved_game.online_map = online_level_map(level);
                unsigned char difficulty = online_level_difficulty(level);
                if (difficulty < DIFFICULTIES) {
                    saved_game.difficulty = difficulty;
                }
            }
            game_mode = MODE_PLAY;
        } else {
            game_mode = MODE_MAIN_MENU;
            online_choice = 0;
        }
    }
    if (watched_totals_check() != WATCHED_NONE) {
        restart_request = RESTART_FROM_NONE;
    }
}
