#include <winbase.h>
#include <xbox.h>
#include "file/pointer_word.h"
#include "file/block.h"
#include "file/load.h"
#include "file/loaded.h"
#include "game/boot.h"
#include "game/mode.h"
#include "game/mode_files.h"
#include "game/play.h"
#include "game/world.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "map/map.h"
#include "menu/choice.h"
#include "menu/level.h"
#include "menu/request.h"
#include "render/xpr.h"
#include "save/save_file.h"
#include "save/save_list.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "system/task.h"
#include "text/font.h"
#include "ui/image_bank.h"
#include "ui/label.h"
#include "ui/message_box.h"
#include "game/menu_modes/text.inc"

// entering from the title applies the system save or creates one if missing or
// unreadable. volume changes, read errors and low disk space prompt the player.
// every entry clears the online selection
void system_save_load(void);
// X keeps saved volumes, B resets them
bool saved_volumes_ask(void);

// localized read error for an existing system save
const char *system_save_failed_texts[LANGUAGES] = {
    SYSTEM_SAVE_FAILED_0_TEXT, SYSTEM_SAVE_FAILED_1_TEXT,
    SYSTEM_SAVE_FAILED_2_TEXT, SYSTEM_SAVE_FAILED_3_TEXT,
    SYSTEM_SAVE_FAILED_4_TEXT, SYSTEM_SAVE_FAILED_5_TEXT,
};

FileAddress viewer_movie_second_texture;

FileAddress viewer_movie_buffer;

int menu_done;

FileAddress viewer_movie_first_texture;

void mode_main_menu_step(void)
{
    if (game_mode_before != game_mode) {
        choice_screen_leave();
        system_save_load();
        saved_game_reset(&saved_game);
        tasks_end(play_tasks);
        rumble_requests_reset_port(player_pads[0]);
        task_end(MAP_TASK);
        menu_task_start(MENU_TASK_MAIN_MENU, TASK_MENUS);
        return;
    }
    if (menu_done) {
        game_mode = next_mode;
        if (game_mode == MODE_ATTRACT) {
            choice_screen_enter();
            map_pending_task_start();
        }
    }
}

#define SYSTEM_SAVE_FAILED_ORDER 490

void system_save_load(void)
{
    if (mode_left == MODE_MENU_FADE) {
        int result =
            save_read(SAVE_FILE_TITLE, 0, &system_save, sizeof(system_save),
                      (SaveCheck)system_save_is_valid, 0, 0);
        if (result == SAVE_OK) {
            if (settings_sound_changed(&system_save) && !saved_volumes_ask()) {
                settings_reset_sound_and_apply(&system_save);
            } else {
                settings_apply(&system_save);
            }
        }
        int count = save_game_count();
        // @hack spelling: limit the disk space variables to a separate block
        // instead of the enclosing scope
        {
            ULARGE_INTEGER free_bytes;
            // @bug uninitialized: a failed GetDiskFreeSpaceExA leaves
            // free_bytes unset. the space check then uses old stack contents
            GetDiskFreeSpaceExA(saves_root, &free_bytes, 0, 0);
            unsigned int free_blocks =
                (unsigned int)(free_bytes.QuadPart / SAVE_BLOCK_SIZE);
            // @bug arithmetic: XGetDiskClusterSizeA returns 0 on failure.
            // neither call checks for division by zero
            unsigned int cluster =
                SHORT_VALUE(unsigned int, XGetDiskClusterSizeA(saves_root));
            unsigned int total = saved_game_blocks(cluster);
            if (result != SAVE_OK) {
                cluster =
                    SHORT_VALUE(unsigned int, XGetDiskClusterSizeA(title_root));
                total += (SYSTEM_SAVE_FILE_SIZE + cluster - 1) / cluster *
                         cluster / SAVE_BLOCK_SIZE;
            }
            // @bug logic: save_game_count returns -1 for no saves. low disk
            // space then triggers STORAGE_NOTICE_SOME_SAVES, making
            // STORAGE_NOTICE_NO_SAVES unreachable
            if (count == 0) {
                if (free_blocks < total) {
                    storage_notice(STORAGE_NOTICE_NO_SAVES, total,
                                   total - free_blocks);
                }
            } else if (count < SAVE_SLOTS) {
                if (free_blocks < total) {
                    storage_notice(STORAGE_NOTICE_SOME_SAVES, total,
                                   total - free_blocks);
                }
            }
        }
        // @hack spelling: jump to done on success instead of guarding the error
        // path with result != SAVE_OK
        if (result != SAVE_NOT_FOUND) {
            if (result == SAVE_OK) {
                goto done;
            }
            do {
                task_leave(1);
                const char *text = system_save_failed_texts[language];
                int font = FONT_OTHER_SMALL;
                int x = 120;
                int y = 360;
                float scale_x = 0.8F;
                float scale_y = 0.8F;
                if (language == LANGUAGE_JAPANESE) {
                    font = FONT_FULL_WIDTH;
                    x = 180;
                    y = 340;
                    scale_x = 1.0F;
                    scale_y = 1.0F;
                }
                Label label;
                label_init(&label, text, x, y, SYSTEM_SAVE_FAILED_ORDER, font);
                label.scale_x = scale_x;
                label.scale_y = scale_y;
                label_draw(&label);
            } while (!(pads[player_pads[0]].pressed & PAD_A));
        }
        system_save_unread = 0;
        system_save_reset(&system_save);
        system_save_write();
    }
done:
    saved_game.online_map = MAP_NONE;
    online_choice = 0;
    online_level = ONLINE_LEVEL_NONE;
}

#define SAVED_VOLUMES_TEXT_ID 0x50003

bool saved_volumes_ask(void)
{
    bool keep;
    message_box_show(SAVED_VOLUMES_TEXT_ID, 0);
    for (;;) {
        task_leave(1);
        if (message_box_state == MESSAGE_BOX_OPENING) {
            continue;
        }
        int pressed = pads[player_pads[0]].pressed;
        if (pressed & PAD_X) {
            keep = true;
            break;
        }
        if (pressed & PAD_B) {
            keep = false;
            break;
        }
    }
    message_box_dismiss();
    return keep;
}

void mode_mission_play_step(void)
{
    if (game_mode_before != game_mode) {
        load_steps_run(0);
        unread_bbba38 = 0;
        play_retried = 0;
    }
    mode_play_step();
}

void mode_mission_select_step(void)
{
    mode_menu_task_step(MENU_TASK_MISSION_SELECT);
}

// @bug memory: MODE_CHAPTER_ROW_RETURN and MODE_20 call null menu tasks.
// MODE_CHAPTER_ROW_RETURN requires the unused PLAY_MODE_CHAPTER_ROW. only menu
// data could select MODE_20
#define MENU_TASK_CHAPTER_ROW_RETURN 15
#define MENU_TASK_MODE_20 18

void mode_chapter_row_return_step(void)
{
    mode_menu_task_step(MENU_TASK_CHAPTER_ROW_RETURN);
}

void mode_finish_step(void)
{
    mode_menu_task_step(MENU_TASK_FINISH);
}

void mode_20_step(void)
{
    mode_menu_task_step(MENU_TASK_MODE_20);
}

void mode_new_game_step(void)
{
    if (game_mode_before != game_mode) {
        load_steps_run(0);
    }
    saved_game.online_map = MAP_NONE;
    online_choice = 0;
    online_level = ONLINE_LEVEL_NONE;
    movie_14_played = 0;
    unread_bbba38 = 0;
    play_retried = 0;
    game_mode = MODE_PLAY;
}

void mode_options_step(void)
{
    if (game_mode_before != game_mode) {
        // @hack spelling: copy options_from_online in separate cases for 0 and
        // 1 instead of testing for 1 and storing the result
        if (options_from_online == 0) {
            menu_task_start(MENU_REQUEST_OPTIONS, TASK_MENUS);
            options_from_online_kept = options_from_online;
        } else if (options_from_online == 1) {
            menu_task_start(MENU_REQUEST_OPTIONS_EMBLEM, TASK_MENUS);
            options_from_online_kept = options_from_online;
        } else {
            menu_task_start(MENU_REQUEST_OPTIONS, TASK_MENUS);
            options_from_online_kept = 0;
        }
        options_from_online = 0;
        return;
    }
    if (menu_done) {
        FileAddress first = (FileAddress)loaded_files[LOADED_IMAGE_BANK_0].data;
        FileAddress end = loaded_files[LOADED_IMAGE_BANK_0].end;
        image_banks[0].in_use = 0;
        image_bank_release(&image_banks[0]);
        file_blocks_set_kept_in_range(first, end, 0);
        load_queue_unload_range(first, end);
        while (load_queue_busy_inline()) {
            task_leave(1);
        }
        load_queue_file(IMAGE_BANK_0_FILE, first, end);
        while (load_queue_busy_inline()) {
            task_leave(1);
        }
        image_bank_load_index(0, (XPR_HEADER *)first);
        image_banks[0].in_use = 1;
        menu_levels.levels[0].restore_item = 1;
        game_mode =
            options_from_online_kept == 1 ? MODE_ONLINE : MODE_MAIN_MENU;
    }
}

// the viewer sizes its buffers for movie 2 and reuses them for all movies
#define VIEWER_PLACES_MOVIE 2

void mode_viewer_step(void)
{
    if (game_mode_before != game_mode) {
        FileAddress buffer, first_texture, second_texture;
        movie_places_reserve(VIEWER_PLACES_MOVIE, &buffer, &first_texture,
                             &second_texture);
        viewer_movie_buffer = buffer;
        viewer_movie_first_texture = first_texture;
        viewer_movie_second_texture = second_texture;
        menu_task_start(MENU_REQUEST_VIEWER, TASK_MENUS);
        return;
    }
    if (menu_done) {
        file_blocks_unkeep_owner(MOVIE_PLACES_OWNER);
        load_queue_unload_owner(MOVIE_PLACES_OWNER);
        menu_levels.levels[0].restore_item = 1;
        game_mode = MODE_MAIN_MENU;
    }
}

void mode_launch_menu_step(void)
{
    if (game_mode_before != game_mode) {
        // launch without a save slot
        menu_request_value = 1;
        menu_task_start(MENU_REQUEST_LAUNCH, TASK_MENUS);
        return;
    }
    if (menu_done) {
        menu_levels.levels[0].restore_item = 1;
        game_mode = MODE_MAIN_MENU;
    }
}
