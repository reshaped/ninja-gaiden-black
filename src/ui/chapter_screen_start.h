// chapter_screen_state_set (ui/chapter_screen.h) as an inline function, which
// map_change calls
#ifndef UI_CHAPTER_SCREEN_START_H
#define UI_CHAPTER_SCREEN_START_H

#include "file/load.h"
#include "file/loaded.h"
#include "game/boot.h"
#include "game/chapter.h"
#include "game/mode.h"
#include "game/play.h"
#include "hud/corner_icons.h"
#include "hud/hud.h"
#include "input/gamepad.h"
#include "input/pad.h"
#include "map/map.h"
#include "menu/choice.h"
#include "menu/mission_end.h"
#include "render/graphics.h"
#include "screen/tint.h"
#include "text/font.h"
#include "ui/bank_slots.h"
#include "ui/chapter_screen.h"
#include "ui/image_bank.h"
#include "ui/notice.h"
#include "ui/results.h"
#include "ui/screen.h"
#include "ui/text_box.h"

// inline form of chapter_screen_state_set. a loading state sets the results to
// next, which is always RESULTS_IDLE
//
// @hack link: results_state_set receives the parameter next rather than
// RESULTS_IDLE. map_change leaves next at its default, and that constant puts
// results_state_set in line there, as the game has it
inline void chapter_screen_state_set_inline(unsigned int state,
                                            unsigned int next = RESULTS_IDLE)
{
    if (state >= CHAPTER_SCREEN_STATES) {
        return;
    }
    chapter_screen_state = state;
    switch (state) {
    case CHAPTER_SCREEN_IDLE:
        chapter_screen_wait = 0;
        screen_steps = 0;
        screen_steps_left = 0;
        chapter_screen_prompt_step = 0;
        chapter_screen_unattended = 0;
        chapter_screen_scroll_near = 0;
        chapter_screen_scroll_far = 0;
        screen_level = 0.0F;
        chapter_banner_shown = 1;
        break;
    case CHAPTER_SCREEN_LOADING:
    case CHAPTER_SCREEN_CHANGE_LOADING:
        mission_title_steps = 0;
        results_state_set(next);
        chapter_screen_wait = 0;
        // @hack redundant: a store of 1 to screen_level. the store of 0 below
        // replaces the 1 before anything reads it
        screen_level = 1.0F;
        hud_shown = 0;
        corner_icons_reset();
        caption_close();
        prompt_close();
        main_box_close();
        pad_missing = (gamepads_connected & (1 << player_pads[0])) == 0;
        screen_font = FONT_OTHER;
        if (language == LANGUAGE_JAPANESE) {
            unsigned short key = CHAPTER_SCREEN_KEY;
            key_slots_take(1, &key, KEY_SLOT_UNNAMED);
            screen_font = FONT_FULL_WIDTH;
        }
        screen_level = 0.0F;
        screen_steps_left = CHAPTER_SCREEN_LOADING_STEPS;
        if (chapter_shown == CHAPTER_NONE) {
            chapter_shown = chapter_current;
        }
        // @hack spelling: the test reads chapter_screen_state. testing state
        // would differ only for a next of RESULTS_LOADING, which clears the
        // chapter screen. no call passes that next
        if (chapter_screen_state != CHAPTER_SCREEN_CHANGE_LOADING) {
            // @hack type: ids is a one-element array that holds the chapter. a
            // single unsigned short can hold it
            unsigned short ids[1];
            ids[0] = chapter_shown;
            chapter_screen_unattended = 0;
            play_hold = PLAY_TASKS_HELD;
            menus_out++;
            image_bank_release(&image_banks[PLAY_IMAGES_BANK]);
            load_queue_unload_file(PLAY_IMAGES_FILE);
            load_queue_file(
                game_mode_running_is_mission_play()
                    ? CHAPTER_SCREEN_FILE_MISSION
                    : CHAPTER_SCREEN_FILE,
                (FileAddress)loaded_files[LOADED_SHARED_FILES].data,
                (FileAddress)loaded_files[LOADED_COMMON_MOTIONS].data);
            item_slots_take(ids, CATALOG_CHAPTER_IMAGE, 0, 1);
        } else {
            chapter_screen_unattended = 1;
        }
        break;
    case CHAPTER_SCREEN_SHOWING:
        screen_steps_left = CHAPTER_SCREEN_SHOWING_STEPS;
        screen_level = 0.0F;
        screen_tint_stop(0);
        break;
    case CHAPTER_SCREEN_WAITING:
        screen_steps_left = 0;
        screen_level = 1.0F;
        break;
    case CHAPTER_SCREEN_FADING:
        screen_level = 1.0F;
        screen_steps_left = CHAPTER_SCREEN_FADE_STEPS;
        screen_tint_start(0, SCREEN_TINT_BLACK, SCREEN_TINT_HELD, 0, 0, 0);
        screen_tint_fade_to(0, CHAPTER_SCREEN_FADE_STEPS, 0xff);
        screen_tints_blend_mode = BLEND_MODE_ALPHA;
        break;
    case CHAPTER_SCREEN_CHANGE_FADING:
        screen_level = 1.0F;
        screen_steps_left = CHAPTER_SCREEN_FADE_STEPS;
        screen_tint_start(0, SCREEN_TINT_BLACK, SCREEN_TINT_HELD, 0, 0, 0);
        screen_tint_fade_to(0, CHAPTER_SCREEN_FADE_STEPS, 0xff);
        screen_tints_blend_mode = BLEND_MODE_ALPHA;
        break;
    case CHAPTER_SCREEN_RELOADING:
        image_bank_release_index(game_mode_running_is_mission_play()
                                     ? CHAPTER_SCREEN_BANK_MISSION
                                     : CHAPTER_SCREEN_BANK);
        load_queue_unload_file(game_mode_running_is_mission_play()
                                   ? CHAPTER_SCREEN_FILE_MISSION
                                   : CHAPTER_SCREEN_FILE);
        load_queue_file(PLAY_IMAGES_FILE,
                        (FileAddress)loaded_files[LOADED_SHARED_FILES].data,
                        (FileAddress)loaded_files[LOADED_COMMON_MOTIONS].data);
        current_map_key_take();
        chapter_shown = CHAPTER_NONE;
        break;
    }
}

#endif
