#include <stddef.h>
#include "camera/mode.h"
#include "character/moving.h"
#include "contact/task.h"
#include "file/block.h"
#include "file/load.h"
#include "file/loaded.h"
#include "game/boot.h"
#include "game/mode.h"
#include "game/mode_files.h"
#include "game/play.h"
#include "game/saved_game.h"
#include "game/world.h"
#include "item/inventory.h"
#include "item/unit.h"
#include "map/end.h"
#include "map/map.h"
#include "menu/banner.h"
#include "menu/choice.h"
#include "menu/request.h"
#include "motion/motion.h"
#include "object/state.h"
#include "render/frame_task.h"
#include "render/graphics.h"
#include "save/saved_game.h"
#include "save/watched_totals.h"
#include "scene/scene.h"
#include "screen/tint.h"
#include "stage/dispatch.h"
#include "system/task.h"
#include "unit/unit.h"
#include "game/modes/values.inc"

TaskListEntry game_tasks[13] = {
    {GAME_TASKS_0_TASK, map_task},
    {GAME_TASKS_1_TASK, scene_task},
    {GAME_TASKS_2_TASK, stage_inventory_task},
    {GAME_TASKS_3_TASK, play_task},
    {GAME_TASKS_4_TASK, objects_task},
    {GAME_TASKS_5_TASK, units_step_task},
    {GAME_TASKS_6_TASK, motions_task},
    {GAME_TASKS_7_TASK, item_units_task},
    {GAME_TASKS_8_TASK, contact_task},
    {GAME_TASKS_9_TASK, camera_system_task},
    {GAME_TASKS_10_TASK, stage_dispatch_task},
    {GAME_TASKS_11_TASK, frame_task},
    {GAME_TASKS_12_TASK, NULL},
};

unsigned char play_menu_out;

unsigned char unread_7f1b13;

unsigned char restart_request = 0;

// mode active before MODE_PLAY_END
unsigned char play_end_from;

#define MENU_FADE_TO_ATTRACT 0 // after the tint fades
#define MENU_FADE_TO_MAIN_MENU 1 // after the title screen closes
unsigned char menu_fade_way;

#define MENU_FADE_STEPS 20
unsigned char menu_fade_step;

unsigned char play_hold_before;

char menus_out;

unsigned char play_end;

void mode_menu_fade_step(void)
{
    if (game_mode_before != game_mode) {
        menu_fade_step = 0;
        switch (game_mode_before) {
        case MODE_ATTRACT:
        case MODE_PLAY_END:
            menu_fade_way = MENU_FADE_TO_MAIN_MENU;
            choice_screen_leave();
            attract_title_voice = 0;
            break;
        case MODE_MAIN_MENU:
            map_pending_task_start();
            menu_fade_way = MENU_FADE_TO_ATTRACT;
            choice_screen_enter();
            menu_banner.title.steps = 0;
            menu_banner.title.mode = TITLE_SHOWN;
            menu_banner.title.demo_started = 0;
            screen_tint_start(0, SCREEN_TINT_BLACK, MENU_FADE_STEPS, 0xff, 0,
                              0);
            screen_tint_fade_to(0, MENU_FADE_STEPS, 0);
            screen_tints_blend_mode = BLEND_MODE_ALPHA;
            attract_title_voice = TITLE_VOICE_FROM_MENU_FADE;
            break;
        default:
            attract_title_voice = 0;
            break;
        }
    }
    if (menu_fade_way == MENU_FADE_TO_ATTRACT) {
        if (menu_fade_step >= MENU_FADE_STEPS) {
            game_mode = MODE_ATTRACT;
        } else {
            menu_fade_step++;
        }
    } else if (menu_fade_way == MENU_FADE_TO_MAIN_MENU) {
        if (menu_banner.title.mode != TITLE_LEAVING ||
            menu_banner.title.steps >= title_screen_leave_steps +
                                           title_screen_fall_steps +
                                           title_screen_black_steps) {
            game_mode = MODE_MAIN_MENU;
        }
    }
}

void mode_difficulty_select_step(void)
{
    mode_menu_task_step(MENU_TASK_DIFFICULTY_SELECT);
}

void mode_play_end_step(void)
{
    if (game_mode_before != game_mode) {
        mode_files_state = MODE_FILES_RELEASE;
        play_end_from = game_mode_before;
        unread_bbba38 = 0;
        play_retried = 0;
    }
    if (!mode_files_step()) {
        return;
    }
    switch (play_end) {
    case PLAY_END_CLEARED:
        if (play_end_from == MODE_MISSION_PLAY) {
            game_mode = saved_game.play_mode == PLAY_MODE_CHAPTER_ROW
                            ? MODE_CHAPTER_ROW_RETURN
                            : MODE_MISSION_SELECT;
            world_clear();
        } else if (saved_game.online_map < MAP_NONE) {
            FileAddress first =
                (FileAddress)loaded_files[LOADED_PLAY_FILES].data;
            FileAddress last = file_heap_high();
            file_blocks_set_kept_in_range(first, last, 0);
            load_queue_unload_range(first, last);
            while (load_queue_busy()) {
                task_leave(1);
            }
            load_steps_run(0);
            game_mode = MODE_ONLINE;
            movie_14_played = 0;
        } else {
            saved_game_reset(&saved_game);
            restart_request = RESTART_KEEP_BEFORE;
            movie_14_played = 0;
        }
        break;
    case PLAY_END_QUIT:
        if (play_end_from == MODE_MISSION_PLAY) {
            game_mode = saved_game.play_mode == PLAY_MODE_CHAPTER_ROW
                            ? MODE_CHAPTER_ROW_RETURN
                            : MODE_MISSION_SELECT;
            world_clear();
        } else {
            saved_game_reset(&saved_game);
            restart_request = RESTART_KEEP_BEFORE;
            movie_14_played = 0;
        }
        break;
    case PLAY_END_CONTINUE:
    case PLAY_END_EASIER_PLAY: {
        int continues_before = saved_game.game_counts.continues;
        if (saved_game_load(saved_game.save_slot)) {
            if (mode_left == MODE_MISSION_PLAY) {
                game_mode = MODE_MISSION_PLAY;
            } else {
                game_mode = MODE_PLAY;
                if (play_end != PLAY_END_EASIER_PLAY) {
                    saved_game.game_counts.continues = continues_before + 1;
                    watched_changed[WATCHED_GAME_COUNTS] = 1;
                    if (!saved_game.difficulty &&
                        reward_count_due(saved_game.game_counts.continues)) {
                        inventory_add(reward_item, 1);
                    }
                }
            }
        } else {
            saved_game_reset(&saved_game);
            restart_request = RESTART_KEEP_BEFORE;
        }
        break;
    }
    case PLAY_END_RETRY: {
        unsigned char difficulty = saved_game.difficulty;
        unsigned char player_set_chosen = saved_game.player_set_chosen;
        unsigned char chapter = saved_game.chapter;
        unsigned char chapter_row = saved_game.chapter_row;
        unsigned short online_map = saved_game.online_map;
        unsigned char play_mode = saved_game.play_mode;
        saved_game_reset(&saved_game);
        saved_game.difficulty = difficulty;
        saved_game.player_set_chosen = player_set_chosen;
        // @hack spelling: restore online_map before chapter, reversing read
        // order
        saved_game.online_map = online_map;
        saved_game.chapter = chapter;
        saved_game.chapter_row = chapter_row;
        saved_game.play_mode = play_mode;
        if (play_mode == PLAY_MODE_CHAPTER_ROW ||
            play_mode == PLAY_MODE_MISSION ||
            play_mode == PLAY_MODE_MISSION_ALT) {
            game_mode = MODE_MISSION_PLAY;
        } else {
            game_mode = MODE_PLAY;
        }
        play_retried = 1;
        break;
    }
    }
    play_end = 0;
}

void mode_play_step(void)
{
    if (game_mode_before != game_mode) {
        play_end = 0;
        play_hold = PLAY_TASKS_UNSTARTED;
        tasks_end(game_tasks);
        watched_totals_take();
        load_steps_run(0);
    }
    if (watched_totals_check() != WATCHED_NONE) {
        restart_request = RESTART_FROM_NONE;
    }
    if (play_hold == PLAY_TASKS_UNSTARTED) {
        menus_out = 0;
        play_hold_before = 0;
        play_menu_out = 0;
        unread_7f1b13 = 0;
        task_start(MAP_TASK, map_task);
        play_hold = PLAY_TASKS_RUNNING;
    } else if (play_hold == PLAY_TASKS_RUNNING) {
        if (play_end) {
            tasks_end(game_tasks);
            game_mode = MODE_PLAY_END;
        }
        if (map_state == MAP_STATE_RUNNING || map_state == MAP_STATE_STARTED) {
            play_menu_toggle();
        }
        // @hack link: sharing this loop with attract_demo_run through an inline
        // helper changes both functions
        for (int i = 0; i < UNITS; i++) {
            Unit *unit = &units[i];
            // @hack spelling: test units[i].family instead of unit->family
            if (units[i].family != UNIT_NO_FAMILY) {
                if (unit == &units[0] && !world_paused) {
                    player_alpha_kept = unit->alpha;
                }
                unit->alpha = 1.0F;
            }
        }
    }
}
