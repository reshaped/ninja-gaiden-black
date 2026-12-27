// the two lists of MENU_REQUEST_CHOICES

#include "game/difficulty.h"
#include "game/world.h"
#include "input/pad.h"
#include "menu/choice.h"
#include "menu/level.h"
#include "menu/pad_bindings.h"
#include "menu/transition.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "sound/play.h"
#include "system/task.h"

#define CHOICES_PAGE 0
#define SECOND_LIST_PAGE 1

ChoiceScreenFade choice_screen_fader;

unsigned char choice_second_count;

unsigned char choice_offer_count;

void choice_page_draw(MenuLevel *level);

#define SECOND_LIST_OPENER 0

#define PLAYER_SET_1_SOUND 0x6a
#define PLAYER_SET_2_SOUND 0x6b
#define PLAYER_SET_3_SOUND 0x6c
#define DIFFICULTY_SOUND 0x67

int choice_page_handler(MenuLevel *level)
{
    int result = MENU_NEXT_MODE_NONE;
    choice_second_opening_before = choice_second_opening;
    // keep the last item and row the cursor left
    if (level->item_before != level->item) {
        level->page_value = level->item_before;
    }
    if (level->row_before != level->row) {
        level->page_value_before = level->row_before;
    }
    MenuPage *page = level->page_entry;
    level->row_before = level->row;
    if (level->back) {
        // @hack spelling: both arms play MENU_BACK_SOUND and start the leave.
        // both steps could move above the page test
        if (level->page == CHOICES_PAGE) {
            bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
            menu_levels.phase = MENU_PHASE_LEAVE;
            level->next_mode = page->next_mode;
            level->back = 0;
        } else {
            bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
            menu_levels.phase = MENU_PHASE_LEAVE;
            level->page = CHOICES_PAGE;
            // @hack redundant: opening the second list cleared this already
            choice_second_opening = 0;
        }
    } else if (level->code != MENU_CODE_NONE) {
        if (level->page == CHOICES_PAGE) {
            bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
            if (level->item != SECOND_LIST_OPENER) {
                level->next_mode = choice_offer_modes[level->item];
            } else {
                choice_second_opening = 1;
                if (menu_button_test_and_hold_back(PAD_LEFT_TRIGGER,
                                                   MENU_BUTTON_HELD) &&
                    menu_button_test_and_hold_back(PAD_RIGHT_TRIGGER,
                                                   MENU_BUTTON_HELD)) {
                    saved_game.player_set_chosen = 1;
                    stream_sound_play(PLAYER_SET_1_SOUND, 0);
                } else if (system_save.player_set_2_offered &&
                           menu_button_test_and_hold_back(PAD_LEFT_TRIGGER,
                                                          MENU_BUTTON_HELD)) {
                    saved_game.player_set_chosen = 2;
                    stream_sound_play(PLAYER_SET_2_SOUND, 0);
                } else if (system_save.player_set_3_offered &&
                           menu_button_test_and_hold_back(PAD_RIGHT_TRIGGER,
                                                          MENU_BUTTON_HELD)) {
                    saved_game.player_set_chosen = 3;
                    stream_sound_play(PLAYER_SET_3_SOUND, 0);
                }
            }
        } else {
            stream_sound_play(DIFFICULTY_SOUND, 0);
            level->next_mode = choice_offer_modes[level->item];
            // the test below admits rows 3 and 4, past the table. the list
            // has at most three rows
            unsigned char difficulties[3] = {1, 2, 3};
            if (level->row < DIFFICULTIES) {
                saved_game.difficulty = difficulties[level->row];
            } else {
                saved_game.difficulty = 1;
            }
        }
    } else if (level->page == SECOND_LIST_PAGE && level->flags == 0) {
        int command =
            pad_bindings_command(menu_alternate_bindings[MENU_BINDING_UP_DOWN]);
        if (command == MENU_COMMAND_NEXT) {
            int row = choice_second_count - 1;
            if (level->row + 1 <= row) {
                row = level->row + 1;
            }
            level->row = row;
            // @hack spelling: every arm tests (unsigned char)row. a single test
            // of level->row covers them all
            if (level->row_before != (unsigned char)row) {
                bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
            }
        } else if (command == MENU_COMMAND_PREVIOUS) {
            int row = level->row - 1;
            row = row < 0 ? 0 : row;
            level->row = row;
            if (level->row_before != (unsigned char)row) {
                bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
            }
        }
    }
    choice_page_draw(level);
    if (level->flags == 0) {
        int next = level->next_mode;
        if (next != MENU_NEXT_MODE_NONE) {
            task_leave(1);
            result = next;
        } else if (choice_second_opening) {
            level->row = 0;
            level->row_before = 0;
            level->page = SECOND_LIST_PAGE;
            choice_second_opening = 0;
        }
    }
    return result;
}

#define CHOICE_ROWS_SHOWN 3

// menu_level_flag_bits[MENU_FLAG_TABS], set while the fader runs. the mask
// clears bits 24 to 31 too
#define FADING_FLAG 0x100
#define FADING_FLAG_MASK 0xfffeff

void choice_page_draw(MenuLevel *level)
{
    ChoiceFadeRequest request;
    if (level->page == CHOICES_PAGE) {
        unsigned char row = level->item;
        request.drawn = CHOICE_DRAWN_CHOICES;
        request.row = row;
        request.row_moved_from = level->page_value;
        request.count = choice_offer_count;
        request.choices = unread_da4800;
        request.rows_shown = CHOICE_ROWS_SHOWN;
        unsigned short first = row - 1;
        if (row == 0) {
            first = 0;
        } else if (choice_offer_count - 1 == row && row > 1) {
            first = row - 2;
        }
        request.first = first;
        request.turn = 0;
        if (level->item_before != row) {
            request.turn =
                level->item_before < row ? CHOICE_TURN_DOWN : CHOICE_TURN_UP;
        }
    }
    // @hack spelling: repeat the page test in the remaining case
    if (level->page == SECOND_LIST_PAGE) {
        unsigned char row = level->row;
        request.second_count = choice_second_count;
        request.row = row;
        request.row_moved_from = level->page_value_before;
        request.rows_shown = choice_second_count;
        request.second_rows = choice_second_rows;
        request.drawn = CHOICE_DRAWN_SECOND;
        request.first = 0;
        request.turn = 0;
        if (level->row_before != row) {
            request.turn =
                level->row_before < row ? CHOICE_TURN_DOWN : CHOICE_TURN_UP;
        }
    }
    if (menu_levels.phase == MENU_PHASE_ENTER) {
        request.move = TRANSITION_ENTER;
    } else if (menu_levels.phase == MENU_PHASE_LEAVE) {
        request.move = CHOICE_MOVE_LEAVE;
    } else if (choice_second_opening_before != choice_second_opening &&
               choice_second_opening) {
        request.move = CHOICE_MOVE_SECOND;
    } else if (level->code != MENU_CODE_NONE) {
        request.move = CHOICE_MOVE_TAKEN;
    } else {
        request.move = request.turn ? CHOICE_MOVE_TURN : 0;
    }
    int moving = choice_screen_fader_step(&choice_screen_fader, &request);
    choice_screen_backdrop_draw(1.0F);
    choice_screen_prompt_draw(&request);
    // @hack spelling: compare moving to 1 explicitly
    if (moving == 1) {
        level->flags |= FADING_FLAG;
    } else {
        level->flags &= FADING_FLAG_MASK;
    }
}
