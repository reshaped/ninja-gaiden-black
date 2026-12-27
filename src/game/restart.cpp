#include "effect/run.h"
#include "file/block.h"
#include "file/install.h"
#include "file/load.h"
#include "file/loaded.h"
#include "file/read.h"
#include "game/boot.h"
#include "game/mode.h"
#include "game/play.h"
#include "input/gamepad.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "map/map.h"
#include "menu/launch.h"
#include "model/model.h"
#include "movie/movie.h"
#include "online/live.h"
#include "online/screen.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "scene/scene.h"
#include "sound/play.h"
#include "system/disc_error.h"
#include "system/main.h"
#include "system/task.h"
#include "ui/image_bank.h"
#include "ui/notice.h"

// restart on the following step if Start and Back are still held
#define RESTART_HOLD_STEPS 30

void game_restart(unsigned char restart);

unsigned char game_restarting = 0;

bool restart_on_request(void)
{
    bool restarted = false;
    unsigned char restart = 0;
    if (restart_request) {
        restart = restart_request;
        restart_request = 0;
    }
    int held = pads[player_pads[0]].held;
    if ((held & PAD_START) && (held & PAD_BACK)) {
        if (++restart_hold_steps > RESTART_HOLD_STEPS) {
            restart = RESTART_FROM_NONE;
        }
    } else {
        restart_hold_steps = 0;
    }
    if (restart) {
        game_restart(restart);
        restarted = true;
    }
    return restarted;
}

// reload the game in MODE_ATTRACT. ignore unknown restart codes
void game_restart(unsigned char restart)
{
    if (restart != RESTART_FROM_NONE && restart != RESTART_KEEP_BEFORE) {
        return;
    }
    game_restarting = 1;
    play_time_keep();
    system_save_write();
    tasks_end(game_tasks);
    movie_stop();
    scene_close();
    load_queue_abort();
    if (!online_screen_offline) {
        online_shut_down();
    }
    online_unload_start = 0;
    unread_d52951 = 0;
    online_screen_offline = 0;
    unread_d5290c = 0;
    read_queue_cancel();
    sound_stop_all();
    rumble_stop_all();
    game_reset_for_start();
    game_mode = MODE_ATTRACT;
    install_copy_stop();
    models_release_all();
    int i = 0;
    while (i < IMAGE_BANKS) {
        image_bank_release(&image_banks[i]);
        i++;
    }
    effect_systems_end();
    effect_systems_map_start();
    file_blocks_set_kept_in_range((FileAddress)loaded_files[LOADED_BOTTOM].data,
                                  (FileAddress)loaded_files[LOADED_TOP].data,
                                  0);
    load_queue_unload_range((FileAddress)loaded_files[LOADED_BOTTOM].data,
                            (FileAddress)loaded_files[LOADED_TOP].data);
    load_steps_run(0);
    image_bank_files_load();
    common_motions_load();
    while (load_queue_busy_inline()) {
        task_leave(1);
    }
    if (restart == RESTART_KEEP_BEFORE) {
        map_pending_task_start();
    } else {
        game_mode_before = MODE_NONE;
        game_mode_running = game_mode;
        if (game_mode == MODE_ATTRACT) {
            map_pending_task_start();
        }
    }
    game_restarting = 0;
}

bool pad_notice_allowed(void)
{
    if (game_mode_running == MODE_ATTRACT) {
        return false;
    }
    if (game_mode_running == MODE_NONE) {
        return false;
    }
    if (game_mode_running == MODE_PLAY ||
        game_mode_running == MODE_MISSION_PLAY) {
        if (map_state == MAP_STATE_CLEARED) {
            return true;
        }
        if (map_state == MAP_STATE_OVER) {
            return true;
        }
        if (!pad_notice_allowed_in_play) {
            return false;
        }
    }
    return true;
}

unsigned char launch_hand_over_apply(void)
{
    unsigned char answer = LAUNCH_REQUEST_NONE;
    LaunchData *data = launch_data_kept;
    if (launch_type == LDT_TITLE && data &&
        (data->kind == LAUNCH_GAME || data->kind == LAUNCH_SETTINGS)) {
        LaunchPayload *payload = &data->payload;
        // @hack redundant: data is valid so &data->payload cannot be null
        if (payload) {
            // @hack redundant: both launch kinds overwrite flags. the second
            // test could be an else
            // @hack type: signed int instead of unsigned int for the flags
            int flags = 0;
            if (data->kind == LAUNCH_GAME) {
                flags = data->payload.game.flags;
            } else if (data->kind == LAUNCH_SETTINGS) {
                flags = data->payload.settings.flags;
            }
            int slot = flags & LAUNCH_FLAGS_SLOT;
            if (slot >= SAVE_SLOTS) {
                slot = -1;
            }
            language = (unsigned char)(flags >> LAUNCH_FLAGS_LANGUAGE_SHIFT);
            disc_error_language = language;
            // @hack redundant: the upper bound was checked before negative
            // slots were rejected
            if (slot < 0) {
                answer = LAUNCH_REQUEST_NO_SLOT;
            } else if (slot < SAVE_SLOTS) {
                answer = LAUNCH_REQUEST_SLOT + slot;
            }
            player_pads[0] = flags >> LAUNCH_FLAGS_PORT_SHIFT;
            pad_missing = (gamepads_connected & (1 << player_pads[0])) == 0;
        }
    }
    return answer;
}
