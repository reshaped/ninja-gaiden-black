// @hack link: keep boot.h first. sorting it with the other headers moves
// unit_remove and units_remove_all
#include "game/boot.h"
#include "camera/rig.h"
#include "camera/view.h"
#include "character/info.h"
#include "file/block.h"
#include "file/load.h"
#include "file/loaded.h"
#include "file/read.h"
#include "game/chapter.h"
#include "game/frame.h"
#include "game/mode.h"
#include "game/mode_files.h"
#include "game/pad_control.h"
#include "game/play.h"
#include "game/score.h"
#include "game/screens.h"
#include "game/world.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "item/info.h"
#include "item/unit.h"
#include "lighting/fog.h"
#include "map/file.h"
#include "map/frame.h"
#include "map/link.h"
#include "map/map.h"
#include "map/room.h"
#include "map/volume.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "menu/banner.h"
#include "menu/request.h"
#include "movie/player.h"
#include "object/info.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "save/save_file.h"
#include "save/system_save.h"
#include "save/watched_totals.h"
#include "scene/scene.h"
#include "screen/screen.h"
#include "sound/bank.h"
#include "sound/play.h"
#include "stage/dispatch.h"
#include "stage/stage.h"
#include "system/task.h"
#include "ui/sprite_script.h"
#include "unit/remove.h"
#include "unit/unit.h"

void world_reset(void);
// @hack spelling: wrap units_remove_all instead of calling it directly
static inline void world_units_remove(void)
{
    units_remove_all();
}

unsigned char unread_bbba34 = 0;

unsigned char startup_screen_loaded = 0;

unsigned char system_save_unread;

unsigned char time_played_loaded;

unsigned char options_from_online_kept;

unsigned char options_from_online;

int restart_hold_steps;

unsigned char unread_db9320;

unsigned char unread_db9321;

unsigned int blow_tally_bonus_count;

unsigned char model_camera_settings_index;

unsigned int reaction_tally_bonus_total;

float frame_step;

unsigned char unread_db9895;

unsigned char unread_db9896;

unsigned short scene_as_in_play;

unsigned char steps_per_second;

unsigned char unread_db9adb;

int unread_db9c64;

void game_boot(void)
{
    clear_color = 0;
    matrix_stack_reset();
    read_queue_reset();
    world_reset();
    loaded_files_lay_out();
    sound_reset();
    system_save_reset(&system_save);
    play_time_and_sound_reset();
    int result =
        save_read(SAVE_FILE_TITLE, 0, &system_save, sizeof(system_save),
                  (SaveCheck)system_save_is_valid, 0, 0);
    if (result != SAVE_OK && result != SAVE_NOT_FOUND) {
        system_save_unread = 1;
    } else {
        system_save_unread = 0;
        if (launch_hand_over_apply() != LAUNCH_REQUEST_NONE) {
            settings_apply(&system_save);
        } else {
            settings_apply_default_sound(&system_save);
        }
    }
    if (result != SAVE_OK) {
        for (int i = 0; i < SAVE_SLOTS; i++) {
            system_save.save_order.slots[i] = i;
        }
        system_save.save_order.count = 0;
        system_save.save_chosen = 0;
    }
    if (!time_played_loaded) {
        play_time_base = system_save.play_time;
        time_played_loaded = 1;
    }
    task_start(SCREENS_TASK, screens_task);
    task_start(DRAW_TASK, draw_task);
    task_start(LOAD_QUEUE_TASK, load_queue_task);
    game_reset_for_start();
    image_bank_files_load();
    startup_run();
    japan_notice_show();
    common_bank_load();
    game_mode_before = MODE_NONE;
    game_mode_running = game_mode;
    if (game_mode == MODE_ATTRACT) {
        map_pending_task_start();
    }
    movie_system_init();
}

void game_reset_for_start(void)
{
    tasks[SCREENS_TASK].flags &= ~TASK_HELD;
    tasks[DRAW_TASK].flags &= ~TASK_HELD;
    tasks[LOAD_QUEUE_TASK].flags &= ~TASK_HELD;
    tasks[RUMBLE_TASK].flags &= ~TASK_HELD;
    frame_rate_request_60();
    clear_color = 0;
    units_remove_all();
    for (int i = 0; i < STAGES; i++) {
        if (stages[i].used) {
            Stage *stage = &stages[i];
            stage_dispatch_end(stage, stage->id);
        }
    }
    world_models_release();
    for (int i = 0; i < PADS; i++) {
        pads[i].repeat.delay = PAD_REPEAT_DELAY;
        pads[i].repeat.period = PAD_REPEAT_PERIOD;
    }
    world_reset();
    restart_hold_steps = 0;
    options_from_online = 0;
    options_from_online_kept = 0;
    screen_effects_clear();
    screens_reset();
    movie_playing = MOVIE_NONE;
    restart_request = 0;
    unread_bbba34 = 0;
    startup_screen_loaded = 0;
    movie_14_played = 0;
    unread_bbba38 = 0;
    play_retried = 0;
    menu_levels_reset();
    sound_stop_all();
    screen_effects_clear();
    rumble_requests_reset();
    fog_set_defaults();
    mode_files_state = MODE_FILES_RELEASE;
    shared_files_release();
    scripted_sprites_reset();
    menu_banner.title.steps = 0;
    menu_banner.title.mode = TITLE_OFF;
    file_blocks_set_kept_in_range(
        (FileAddress)loaded_files[LOADED_PLAY_FILES].data,
        (FileAddress)loaded_files[LOADED_TOP].data, 0);
    load_queue_unload_range((FileAddress)loaded_files[LOADED_PLAY_FILES].data,
                            (FileAddress)loaded_files[LOADED_TOP].data);
    while (load_queue_busy_inline()) {
        task_leave(1);
    }
    loaded_files_split_heap(HEAP_SPLIT_LARGE);
    item_units_reset();
}

void world_clear(void)
{
    tasks[SCREENS_TASK].flags &= ~TASK_HELD;
    tasks[DRAW_TASK].flags &= ~TASK_HELD;
    tasks[LOAD_QUEUE_TASK].flags &= ~TASK_HELD;
    tasks[RUMBLE_TASK].flags &= ~TASK_HELD;
    clear_color = 0;
    // @hack spelling: repeat the body of units_and_stages_reset instead of
    // calling it
    // @hack redundant: take the helper's address and discard it
    (void)&world_units_remove;
    world_units_remove();
    for (int i = 0; i < STAGES; i++) {
        if (stages[i].used) {
            Stage *stage = &stages[i];
            stage_dispatch_end(stage, stage->id);
        }
    }
    world_models_release();
    for (int i = 0; i < UNITS; i++) {
        unit_reset(&units[i]);
    }
    for (int i = 0; i < CHARACTERS; i++) {
        character_info_reset(&character_infos[i]);
    }
    for (int i = 0; i < OBJECTS; i++) {
        ObjectInfo *info = &object_infos[i];
        info->used = 0;
        info->info_byte = 0;
        info->part_count = 0;
    }
    for (int i = 0; i < ITEM_RECORDS; i++) {
        item_info_clear(&item_infos[i]);
    }
    for (int i = 0; i < STAGES; i++) {
        stage_clear(&stages[i]);
    }
    saved_game_reset(&saved_game);
}

void world_reset(void)
{
    game_mode_running = game_mode;
    map_state = MAP_STATE_NONE;
    play_end = 0;
    world_paused = 0;
    event_entry_selected = EVENT_ENTRY_NONE;
    model_camera_settings_index = 0;
    for (int i = 0; i < MAP_SECTIONS; i++) {
        map_sections[i] = 0;
    }
    unread_db9adb = 0;
    frame_step = 1.0F;
    steps_per_second = 60;
    unread_db9321 = 0;
    unread_db9320 = 0;
    chapter = 0;
    chapter_current = 0;
    map_current = 0;
    map_frame_current = 0;
    for (int i = 0; i < MAP_FRAMES; i++) {
        matrix_push_base_inline();
        matrix_copy_inline(&map_frames[i].place, &matrix_current);
        matrix_copy_inline(&map_frames[i].to_world, &matrix_current);
        matrix_copy_inline(&map_frames[i].from_world, &matrix_current);
        matrix_copy_inline(&map_frames[i].to_world_kept, &matrix_current);
        matrix_copy_inline(&map_frames[i].from_world_kept, &matrix_current);
        matrix_stack_pop();
    }
    scene_current = SCENE_NONE;
    scene_as_in_play = 0;
    scene_clock = 0;
    unread_db9c64 = 0;
    unread_db9328 = 0;
    unread_db9ad8 = 0;
    unread_db9334 = 0;
    unread_db9896 = 0;
    unread_db9895 = 0;
    player_stage_index = 0;
    mark_box_current = 0;
    online_choice = 0;
    online_level = ONLINE_LEVEL_NONE;
    kept_view_matrix.kept = 0;
    camera_rig_mode = CAMERA_MODE_START;
    camera_volume = VOLUME_NONE;
    camera_room_stage = 0;
    camera_room = ROOM_NONE;
    for (int i = 0; i < UNITS; i++) {
        unit_reset(&units[i]);
    }
    for (int i = 0; i < CHARACTERS; i++) {
        character_info_reset(&character_infos[i]);
    }
    for (int i = 0; i < OBJECTS; i++) {
        ObjectInfo *info = &object_infos[i];
        info->used = 0;
        info->info_byte = 0;
        info->part_count = 0;
    }
    for (int i = 0; i < ITEM_RECORDS; i++) {
        item_info_clear(&item_infos[i]);
    }
    for (int i = 0; i < STAGES; i++) {
        stage_clear(&stages[i]);
    }
    player_pads[0] = 0;
    reaction_tally_bonus_total = 0;
    blow_tally_bonus_count = 0;
    pad_control_toggle = 0;
    watched_changed[WATCHED_MAP] = 1;
    watched_changed[WATCHED_CHAPTER] = 1;
    watched_changed[WATCHED_CHAPTER_CURRENT] = 1;
}
