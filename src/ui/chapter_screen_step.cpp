// the chapter screen's step through its states

#include "file/block.h"
#include "file/load.h"
#include "file/loaded.h"
#include "game/boot.h"
#include "game/mode.h"
#include "game/play.h"
#include "hud/corner_icons.h"
#include "hud/hud.h"
#include "input/pad.h"
#include "map/map.h"
#include "render/xpr.h"
#include "ui/bank_slots.h"
#include "ui/chapter_screen.h"
#include "ui/image_bank.h"
#include "ui/screen.h"

// @hack spelling: screen_steps_left <= 0 tests an unsigned value. == 0 gives
// the same result
void chapter_screen_step(void)
{
    switch (chapter_screen_state) {
    case CHAPTER_SCREEN_LOADING:
    case CHAPTER_SCREEN_CHANGE_LOADING:
        chapter_screen_wait++;
        if (chapter_screen_wait < CHAPTER_SCREEN_WAIT_MOST) {
            int loaded = key_slot_is_loaded(CHAPTER_SCREEN_KEY);
            if (language == LANGUAGE_JAPANESE && !loaded) {
                break;
            }
        }
        if (chapter_screen_state != CHAPTER_SCREEN_CHANGE_LOADING) {
            if (!load_queue_busy()) {
                if (!file_address(
                        game_mode_running_is_mission_play()
                            ? CHAPTER_SCREEN_FILE_MISSION
                            : CHAPTER_SCREEN_FILE,
                        (FileAddress)loaded_files[LOADED_SHARED_FILES].data,
                        (FileAddress)loaded_files[LOADED_COMMON_MOTIONS]
                            .data)) {
                    if (chapter_screen_wait < CHAPTER_SCREEN_WAIT_MOST) {
                        break;
                    }
                    chapter_screen_state_set(CHAPTER_SCREEN_SHOWING);
                }
                // @bug logic: when the wait expires the bank loads even if the
                // file is late. it uses whatever packed resources remain in the
                // buffer or stays unloaded if the buffer has none
                image_bank_load_index(
                    game_mode_running_is_mission_play()
                        ? CHAPTER_SCREEN_BANK_MISSION
                        : CHAPTER_SCREEN_BANK,
                    (XPR_HEADER *)loaded_files[LOADED_SHARED_FILES].data);
                screen_level = 1.0F;
                if (screen_steps_left <= 0) {
                    chapter_screen_state_set(CHAPTER_SCREEN_SHOWING);
                }
            }
        } else if (screen_steps_left <= 0) {
            chapter_screen_state_set(CHAPTER_SCREEN_SHOWING);
        }
        // the step that starts CHAPTER_SCREEN_SHOWING counts as its first
        if (screen_steps_left != 0) {
            screen_steps_left--;
        }
        break;
    case CHAPTER_SCREEN_SHOWING:
        screen_steps++;
        screen_level = 1.0F;
        if (--screen_steps_left == 0) {
            chapter_screen_state_set(CHAPTER_SCREEN_WAITING);
        }
        break;
    case CHAPTER_SCREEN_WAITING:
        screen_steps++;
        if (!chapter_screen_unattended) {
            int pressed = pads[player_pads[0]].pressed;
            if ((pressed & (PAD_A | PAD_X)) || (pressed & PAD_START)) {
                chapter_screen_state_set(CHAPTER_SCREEN_FADING);
            }
        }
        hud_shown = 0;
        corner_icons_reset();
        break;
    case CHAPTER_SCREEN_FADING:
    case CHAPTER_SCREEN_CHANGE_FADING:
        screen_steps++;
        screen_level = screen_steps_left * (1.0F / CHAPTER_SCREEN_FADE_STEPS);
        if (screen_steps_left <= 0) {
            if (!chapter_screen_unattended && menus_out > 0) {
                menus_out--;
            }
            chapter_screen_state_set(CHAPTER_SCREEN_RELOADING);
        }
        screen_steps_left--;
        hud_level_rest(0.0F);
        hud_shown = 0;
        corner_icons_reset();
        break;
    case CHAPTER_SCREEN_RELOADING:
        if (!load_queue_busy()) {
            image_bank_load_index(
                PLAY_IMAGES_BANK,
                (XPR_HEADER *)loaded_files[LOADED_SHARED_FILES].data);
            hud_shown = 1;
            // @hack link: the locals rise_steps and idle hold constants, which
            // keeps hud_level_rise and chapter_screen_state_set as calls.
            // passing HUD_RISE_STEPS and CHAPTER_SCREEN_IDLE directly puts both
            // functions in line
            unsigned short rise_steps = HUD_RISE_STEPS;
            hud_level_rise(rise_steps);
            if (!chapter_screen_unattended) {
                play_hold = PLAY_TASKS_RUNNING;
            }
            unsigned int idle = CHAPTER_SCREEN_IDLE;
            chapter_screen_state_set(idle);
            // @hack redundant: screen_steps cleared again, which
            // chapter_screen_state_set has just done
            screen_steps = 0;
        }
        break;
    }
}
