// the code menu's steps, and the hand-over of the game it launches

#include <string.h>
#include "game/boot.h"
#include "input/pad.h"
#include "menu/code_menu.h"
#include "menu/front_end.h"
#include "menu/launch.h"
#include "menu/level.h"
#include "menu/pad_bindings.h"
#include "menu/transition.h"
#include "render/graphics.h"
#include "save/system_save.h"
#include "sound/channel.h"
#include "sound/play.h"
#include "menu/code_menu/text.inc"

#define GAME_CODES 7 // a game's codes. the first game has one fewer

void code_page_draw_flagged(const MenuLevel *level);
void game_handover_fill(void);
int code_entered_take(const MenuLevel *level);

// index into code_letters for each button. button numbers start at 1
unsigned short code_button_letters[8] = {
#include "menu/code_menu/code_button_letters.inc"
};

// the value of each code, by game. nothing reads the last row
unsigned char code_values[4][GAME_CODES] = {
#include "menu/code_menu/code_values.inc"
};

const char *code_menu_codes[CODE_MENU_GAMES][GAME_CODES] = {
    {CODE_0_0_TEXT, CODE_0_1_TEXT, CODE_0_2_TEXT, CODE_0_3_TEXT, CODE_0_4_TEXT,
     CODE_0_5_TEXT, CODE_0_6_TEXT},
    {CODE_1_0_TEXT, CODE_1_1_TEXT, CODE_1_2_TEXT, CODE_1_3_TEXT, CODE_1_4_TEXT,
     CODE_1_5_TEXT, CODE_1_6_TEXT},
    {CODE_2_0_TEXT, CODE_2_1_TEXT, CODE_2_2_TEXT, CODE_2_3_TEXT, CODE_2_4_TEXT,
     CODE_2_5_TEXT, CODE_2_6_TEXT},
};

char code_letters[] = CODE_LETTERS_TEXT;

unsigned short code_menu_choice = 0;

CodeMenuValues code_menu_values;

GameHandover game_handover;

unsigned char code_menu_marks[CODE_MENU_GAMES];

unsigned short code_entered[CODE_BUTTONS];

unsigned char code_menu_mode_before; // as the step began

int code_page_handler(MenuLevel *level)
{
    code_menu_mode_before = code_menu_mode;
    level->row_before = level->row;
    level->page_value_before = level->page_value;
    if (level->flags & MENU_LEVEL_BUSY) {
        menu_level_wait_step(level);
    } else {
        MenuPage *page = level->page_entry;
        int confirm = pad_bindings_command(menu_bindings[MENU_BINDING_CONFIRM]);
        int move = pad_bindings_command(
            menu_alternate_bindings[MENU_BINDING_LEFT_RIGHT]);
        int back = pad_bindings_command(menu_bindings[MENU_BINDING_BACK]);
        // only PAD_BACK goes back during entry. PAD_B enters a letter
        int back_pressed =
            menu_button_test_and_hold_back(PAD_BACK, MENU_BUTTON_PRESSED);
        unsigned char mode = code_menu_mode;
        if (back == MENU_COMMAND_CONFIRM &&
            (mode == CODE_MENU_PICKING ||
             (mode != CODE_MENU_ENTERING &&
              code_menu_request_value != CODE_REQUEST_PICK_AGAIN))) {
            bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
            menu_levels.phase = MENU_PHASE_LEAVE;
            level->next_mode = page->next_mode;
            level->back_item = page->back_item;
        } else if (back == MENU_COMMAND_CONFIRM &&
                   (mode != CODE_MENU_ENTERING || back_pressed)) {
            bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
            code_menu_mode--;
        } else if (confirm == MENU_COMMAND_CONFIRM &&
                   mode == CODE_MENU_ASKING && level->row == CODE_ANSWER_PLAY) {
            bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
            code_menu_values.game = level->item;
            code_menu_values.code = CODE_VALUE_NONE;
            code_menu_values.unk_8 = 2;
            game_handover_fill();
            menu_levels.phase = MENU_PHASE_LEAVE;
            level->next_mode = level->item;
        } else if (confirm == MENU_COMMAND_CONFIRM &&
                   mode == CODE_MENU_ENTERING &&
                   level->page_value == CODE_BUTTONS) {
            bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
            if (code_entered_take(level)) {
                game_handover_fill();
                menu_levels.phase = MENU_PHASE_LEAVE;
                level->next_mode = level->item;
            } else {
                level->page_value = 0;
                for (int i = 0; i < CODE_BUTTONS; i++) {
                    code_entered[i] = CODE_LETTER_FILL;
                }
            }
        } else if (confirm == MENU_COMMAND_CONFIRM &&
                   mode < CODE_MENU_ENTERING) {
            bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
            code_menu_mode++;
        } else if (mode != CODE_MENU_TITLE) {
            if (mode == CODE_MENU_PICKING || mode == CODE_MENU_ASKING) {
                unsigned char to;
                int last;
                if (mode == CODE_MENU_PICKING) {
                    to = level->item;
                    last = CODE_MENU_GAMES - 1;
                } else {
                    to = level->row;
                    last = CODE_ANSWERS - 1;
                }
                unsigned char from = to;
                if (move == MENU_COMMAND_NEXT) {
                    int next = from + 1;
                    if (next > last) {
                        next = last;
                    }
                    to = next;
                } else if (move == MENU_COMMAND_PREVIOUS) {
                    int previous = from - 1;
                    // @hack spelling: bind the result to the clamped reference
                    // before copying it to the destination
                    const int &clamped = previous < 0 ? 0 : previous;
                    to = clamped;
                }
                if (mode == CODE_MENU_PICKING) {
                    if (from < to) {
                        // @hack spelling: keep the loop bound on the left
                        while (!code_menu_games_offered[to] && last > to) {
                            to++;
                        }
                    } else if (from > to) {
                        while (!code_menu_games_offered[to] && to > 0) {
                            to--;
                        }
                    }
                    if (from != to && code_menu_games_offered[to]) {
                        level->item = to;
                        bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
                    }
                } else {
                    level->row = to;
                    if (from != to) {
                        bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
                    }
                }
            } else if (mode == CODE_MENU_ENTERING &&
                       level->page_value < CODE_BUTTONS) {
                // the button pressed, numbered from 1, or 0 for none
                unsigned char button = 0;
                if (menu_button_test_and_hold_back(PAD_A,
                                                   MENU_BUTTON_PRESSED)) {
                    button = 1;
                } else if (menu_button_test_and_hold_back(
                               PAD_B, MENU_BUTTON_PRESSED)) {
                    button = 2;
                } else if (menu_button_test_and_hold_back(
                               PAD_X, MENU_BUTTON_PRESSED)) {
                    button = 3;
                } else if (menu_button_test_and_hold_back(
                               PAD_Y, MENU_BUTTON_PRESSED)) {
                    button = 4;
                } else if (menu_button_test_and_hold_back(
                               PAD_LEFT_TRIGGER, MENU_BUTTON_PRESSED)) {
                    button = 5;
                } else if (menu_button_test_and_hold_back(
                               PAD_RIGHT_TRIGGER, MENU_BUTTON_PRESSED)) {
                    button = 6;
                }
                if (button) {
                    code_entered[level->page_value] =
                        code_button_letters[button];
                    level->page_value++;
                    bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
                }
            }
        }
    }
    code_page_draw_flagged(level);
    if (level->flags || level->next_mode == MENU_NEXT_MODE_NONE) {
        return MENU_NEXT_MODE_NONE;
    }
    return level->next_mode;
}

#define CODE_STATE_MOVED 4
#define CODE_STATE_FORWARD 5
#define CODE_STATE_BACK 6

void code_page_draw_flagged(const MenuLevel *level)
{
    PageRequest request;
    request.index = 0;
    request.count = 0;
    request.items = 0;
    request.moved = 0;
    request.first = 0;
    request.ids = code_entered;
    request.kinds = code_menu_marks;
    switch (code_menu_mode) {
    case CODE_MENU_PICKING:
        request.index = level->item;
        request.index_before = level->item_before;
        request.count = CODE_MENU_GAMES;
        request.items = CODE_MENU_GAMES;
        if (level->item_before < level->item) {
            request.moved = PAGE_MOVED_NEXT;
        } else if (level->item_before > level->item) {
            request.moved = PAGE_MOVED_PREVIOUS;
        }
        break;
    case CODE_MENU_ASKING:
        request.index = level->row;
        request.index_before = level->row_before;
        request.count = CODE_ANSWERS;
        request.items = CODE_ANSWERS;
        if (level->row_before < level->row) {
            request.moved = PAGE_MOVED_NEXT;
        } else if (level->row_before > level->row) {
            request.moved = PAGE_MOVED_PREVIOUS;
        }
        break;
    case CODE_MENU_ENTERING:
        request.index = level->page_value;
        request.index_before = level->page_value_before;
        request.count = CODE_BUTTONS;
        request.items = CODE_BUTTONS;
        break;
    }
    if (code_menu_mode == CODE_MENU_TITLE) {
        request.choice = CODE_CHOICE_TITLE;
    } else if (code_menu_mode == CODE_MENU_PICKING) {
        request.choice = CODE_CHOICE_PICKING;
    } else if (code_menu_mode == CODE_MENU_ASKING) {
        request.choice = CODE_CHOICE_ASKING;
    } else if (code_menu_mode == CODE_MENU_ENTERING) {
        request.choice = CODE_CHOICE_ENTERING;
    }
    request.state = 0;
    if (menu_levels.phase == MENU_PHASE_ENTER) {
        request.state = TRANSITION_ENTER;
    } else if (menu_levels.phase == MENU_PHASE_LEAVE) {
        request.state = TRANSITION_LEAVE;
    } else if (code_menu_mode_before != code_menu_mode) {
        request.state = code_menu_mode_before < code_menu_mode
                            ? CODE_STATE_FORWARD
                            : CODE_STATE_BACK;
    } else if (request.moved) {
        request.state = CODE_STATE_MOVED;
    }
    menu_levels_set_flag(code_menu_draw(&request), MENU_FLAG_TABS);
}

void game_handover_fill(void)
{
    game_handover.game = code_menu_values.game;
    game_handover.code = code_menu_values.code;
    // both code entry and a direct launch pass 2 to the other title
    game_handover.unk_108 = code_menu_values.unk_8;
    game_handover.unk_10c = 0;
    game_handover.port = player_pads[0];
    unsigned int flags = game_handover.port << LAUNCH_FLAGS_PORT_SHIFT |
                         language << LAUNCH_FLAGS_LANGUAGE_SHIFT;
    if (code_menu_request_value == 0) {
        // @bug logic: last_saved_slot is 0 until a save list first opens, so
        // slot 0 is passed on without a save. after that it can be
        // SAVE_SLOT_NONE, which also sets every bit of the language and the
        // port
        flags |= last_saved_slot;
    } else {
        flags |= LAUNCH_FLAGS_NO_SLOT;
    }
    game_handover.flags = flags;
    memmove(game_handover.ramp, gamma_ramp.red, sizeof(game_handover.ramp));
    game_handover.effects_attenuation =
        channel_attenuation(system_save.effects_level);
}

// set code_menu_values by the code entered. it returns 0 if no code matches
int code_entered_take(const MenuLevel *level)
{
    int result = 0;
    int count = GAME_CODES;
    if (!level->item) {
        count = GAME_CODES - 1;
    }
    for (int i = 0; count > i; i++) {
        int j;
        for (j = 0; CODE_BUTTONS > j; j++) {
            if (code_menu_codes[level->item][i][j] !=
                code_letters[code_entered[j]]) {
                break;
            }
        }
        if (j == CODE_BUTTONS) {
            result = 1;
            code_menu_values.game = level->item;
            code_menu_values.code = code_values[level->item][i];
            code_menu_values.unk_8 = 2;
            break;
        }
    }
    return result;
}
