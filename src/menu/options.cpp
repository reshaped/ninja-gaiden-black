// handlers for the options pages. each passes a request to the draws for its
// page and flags its level while those draws move

#include <xbox.h>
#include "game/boot.h"
#include "game/pads.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "menu/band.h"
#include "menu/front_end.h"
#include "menu/level.h"
#include "menu/options.h"
#ifdef NGB_ARM64
#include "flash_step_hooks.h"
#endif
#include "menu/pad_bindings.h"
#include "menu/transition.h"
#include "render/graphics.h"
#include "save/system_save.h"
#include "sound/play.h"
#include "sound/stream.h"
#include "system/main.h"

// the codes of the options' items that open no page
#define OPTIONS_CODE_RESET 0xfc
#define OPTIONS_CODE_LEAVE 0xfd

#define OPTIONS_PAGE_SCREEN 4
#define OPTIONS_PAGE_SCREEN_NARROW 6

#define OPTIONS_MUSICS 50 // the tracks MUSIC_ROW picks from
#define VOLUME_PREVIEW_SOUND 0x69
#define VIBRATION_PREVIEW 0x50
#define OPTIONS_LEAVE_MUSIC_FRAMES 20 // of FRONT_END_MUSIC's fade in

// the level's flag that each draw sets while it moves
#define OPTIONS_FLAG_HEADER 0
#define OPTIONS_FLAG_CAPTION 1
#define OPTIONS_FLAG_TOP 2
#define OPTIONS_FLAG_PAGE 3

#define ACTION_UNBOUND_TEXT_ID 0x23

// choose the draw transition. entering or leaving options takes priority over
// options_transition_ask
#define OPTIONS_TRANSITION_KIND_SET(kind)                                      \
    do {                                                                       \
        kind = 0;                                                              \
        if (menu_levels.phase == MENU_PHASE_ENTER)                             \
            kind = TRANSITION_ENTER;                                           \
        else if (menu_levels.phase == MENU_PHASE_LEAVE)                        \
            kind = TRANSITION_LEAVE;                                           \
        else if (options_transition_ask == OPTIONS_ASK_PAGE_OPEN)              \
            kind = OPTIONS_TRANSITION_PAGE_OPEN;                               \
        else if (options_transition_ask == OPTIONS_ASK_PAGE_CLOSE)             \
            kind = OPTIONS_TRANSITION_PAGE_CLOSE;                              \
        else if (options_transition_ask == OPTIONS_ASK_INNER_OPEN)             \
            kind = OPTIONS_TRANSITION_INNER_OPEN;                              \
        else if (options_transition_ask == OPTIONS_ASK_INNER_CLOSE)            \
            kind = OPTIONS_TRANSITION_INNER_CLOSE;                             \
    } while (0)

void options_screen_step_draw_flagged(MenuLevel *level, short message);
void options_top_draw_flagged(MenuLevel *level, unsigned char row, char picked);
void options_language_draw_flagged(MenuLevel *level, unsigned char row);
void options_sound_draw_flagged(MenuLevel *level, unsigned char row);
void options_controls_draw_flagged(MenuLevel *level, unsigned char row);
void options_screen_page_draw_flagged(MenuLevel *level, unsigned char row,
                                      char wide);
void options_text_draw_flagged(MenuLevel *level, unsigned char row);
void options_controller_draw_flagged(MenuLevel *level, unsigned char row);
void options_gauges_draw_flagged(MenuLevel *level, unsigned char row);

// track numbers for music_play
unsigned char options_musics[OPTIONS_MUSICS] = {
#include "menu/options/options_musics.inc"
};

SystemSave options_edited;

int options_music_pick;

unsigned int options_language;

static inline void options_cursor_set(MenuLevel *level, unsigned char item)
{
    level->item = item;
    level->item_before = 0;
    level->row = 0;
    level->row_before = 0;
}

int options_top_handler(MenuLevel *level)
{
    unsigned char cursor = level->item;
    MenuPage *page = level->page_entry;
    unsigned char shown = level->page;
    int choice = MENU_NEXT_MODE_NONE;
    if (level->flags & MENU_LEVEL_BUSY) {
        menu_level_wait_step(level);
    } else if (level->back) {
        level->next_mode = page->next_mode;
        channels_stop(CHANNELS_ALL);
        stream_sounds_end(0);
        bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
        music_play_fading_in(FRONT_END_MUSIC, 100, OPTIONS_LEAVE_MUSIC_FRAMES);
        menu_levels.phase = MENU_PHASE_LEAVE;
    } else if (level->code != MENU_CODE_NONE) {
        if (level->code != OPTIONS_CODE_LEAVE) {
            bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
            level->page = level->code;
            level->flags |= MENU_LEVEL_OPENING;
            options_cursor_set(level, 0);
            level->wait = 1;
            options_music_pick = 1;
            // only a widescreen has FULL_WIDTH_ROW
            //
            // @hack spelling: 0 sits on the left of the comparison. the short
            // test is !(video_flags & XC_VIDEO_FLAGS_WIDESCREEN)
            if (level->page == OPTIONS_PAGE_SCREEN &&
                0 == (system_state.video_flags & XC_VIDEO_FLAGS_WIDESCREEN)) {
                level->page = OPTIONS_PAGE_SCREEN_NARROW;
            }
            if (OPTIONS_PAGE_LANGUAGE == level->page) {
                level->item = LANGUAGE_ROW;
            }
        } else {
            level->next_mode = page->next_mode;
            level->back_item = page->back_item;
            channels_stop(CHANNELS_ALL);
            stream_sounds_end(0);
            bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
            music_play_fading_in(FRONT_END_MUSIC, 100,
                                 OPTIONS_LEAVE_MUSIC_FRAMES);
            menu_levels.phase = MENU_PHASE_LEAVE;
        }
    }
    options_screen_step_draw_flagged(level, 0);
    options_top_draw_flagged(level, cursor, 0);
    if (level->flags == 0 && level->next_mode != MENU_NEXT_MODE_NONE) {
        choice = level->next_mode;
    }
    options_transition_ask = shown != level->page ? OPTIONS_ASK_PAGE_OPEN : 0;
    return choice;
}

int options_language_handler(MenuLevel *level)
{
    unsigned char cursor = level->item;
    MenuItem *item = level->item_entry;
    if (level->flags & MENU_LEVEL_BUSY) {
        menu_level_wait_step(level);
    } else if (level->back) {
        bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
        level->next_mode = level->code;
        options_cursor_set(level, level->back_item);
        options_transition_ask = OPTIONS_ASK_PAGE_CLOSE;
    } else if (level->code == MENU_CODE_NONE) {
        switch (cursor) {
        case LANGUAGE_ROW: {
            unsigned char before = options_language;
            // @hack type: the language is cast to a byte, though the int from
            // value_move_in_range is enough
            options_language = (unsigned char)value_move_in_range(
                options_language, level->delta, item->input.wrap,
                setting_ranges[SETTING_LANGUAGE].high,
                setting_ranges[SETTING_LANGUAGE].low);
            if (level->delta && before != options_language) {
                bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
            }
            break;
        }
        case VOICE_ROW: {
            unsigned char before = options_edited.voice_language;
            options_edited.voice_language =
                value_move_in_range(before, level->delta, item->input.wrap,
                                    setting_ranges[SETTING_VOICE_LANGUAGE].high,
                                    setting_ranges[SETTING_VOICE_LANGUAGE].low);
            if (level->delta && before != options_edited.voice_language) {
                bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
            }
            break;
        }
        case SUBTITLES_ROW: {
            unsigned char before = options_edited.subtitles;
            options_edited.subtitles =
                value_move_in_range(before, level->delta, item->input.wrap,
                                    setting_ranges[SETTING_SUBTITLES].high,
                                    setting_ranges[SETTING_SUBTITLES].low);
            if (level->delta && before != options_edited.subtitles) {
                bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
            }
            break;
        }
#ifdef NGB_ARM64
        case FLASH_STEP_ROW:
            if (level->delta) {
                ngb::flash_step_edited = !ngb::flash_step_edited;
                bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
            }
            break;
#endif
        case EMBLEM_ROW: {
            unsigned char before = options_edited.emblem;
            int high = setting_ranges[SETTING_EMBLEM].high;
            int low = setting_ranges[SETTING_EMBLEM].low;
            options_edited.emblem = value_move_in_range(
                before, level->delta, item->input.wrap, high, low);
            // high, EMBLEMS, stands for no emblem. a move steps past it either
            // way, so only a reset can give it
            if (level->delta) {
                if (level->delta > 0) {
                    if (high <= options_edited.emblem) {
                        options_edited.emblem = low;
                    }
                } else if (high <= options_edited.emblem) {
                    options_edited.emblem = high - 1;
                }
                if (before != options_edited.emblem) {
                    bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
                }
            }
            break;
        }
        }
    } else {
        MenuPage *page = level->page_entry;
        switch (level->code) {
        case OPTIONS_CODE_RESET:
            settings_reset_language(&options_edited);
#ifdef NGB_ARM64
            ngb::flash_step_edited = false;
#endif
            options_language = language;
            bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
            break;
        case OPTIONS_CODE_LEAVE:
            level->next_mode = page->back_page;
            options_cursor_set(level, page->back_item);
            bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
            options_transition_ask = OPTIONS_ASK_PAGE_CLOSE;
            break;
        }
    }
    options_screen_step_draw_flagged(level, 0);
    options_top_draw_flagged(level, TOP_LANGUAGE_ROW, 1);
    options_language_draw_flagged(level, cursor);
    if (level->flags == 0 && level->next_mode != MENU_NEXT_MODE_NONE) {
        level->page = level->next_mode;
        level->next_mode = MENU_NEXT_MODE_NONE;
    }
    options_transition_ask = 0;
    return MENU_NEXT_MODE_NONE;
}

int options_sound_handler(MenuLevel *level)
{
    unsigned char cursor = level->item;
    MenuItem *item = level->item_entry;
    if (level->flags & MENU_LEVEL_BUSY) {
        menu_level_wait_step(level);
    } else if (level->back) {
        bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
        level->next_mode = level->code;
        options_cursor_set(level, level->back_item);
        options_transition_ask = OPTIONS_ASK_PAGE_CLOSE;
    } else if (level->code == MENU_CODE_NONE) {
        switch (cursor) {
        case MUSIC_LEVEL_ROW: {
            unsigned char before = options_edited.music_level;
            options_edited.music_level =
                value_move_in_range(before, level->delta, item->input.wrap,
                                    setting_ranges[SETTING_MUSIC_LEVEL].high,
                                    setting_ranges[SETTING_MUSIC_LEVEL].low);
            if (level->delta) {
                music_level_set(options_edited.music_level);
                if (before != options_edited.music_level) {
                    bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
                }
            }
            break;
        }
        case EFFECTS_LEVEL_ROW: {
            unsigned char before = options_edited.effects_level;
            options_edited.effects_level =
                value_move_in_range(before, level->delta, item->input.wrap,
                                    setting_ranges[SETTING_EFFECTS_LEVEL].high,
                                    setting_ranges[SETTING_EFFECTS_LEVEL].low);
            if (level->delta) {
                effects_level = options_edited.effects_level;
                common_bank_level = options_edited.effects_level;
                if (before != options_edited.effects_level) {
                    bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
                }
            }
            break;
        }
        case STREAM_LEVEL_ROW: {
            unsigned char before = options_edited.stream_sound_level;
            options_edited.stream_sound_level = value_move_in_range(
                before, level->delta, item->input.wrap,
                setting_ranges[SETTING_STREAM_SOUND_LEVEL].high,
                setting_ranges[SETTING_STREAM_SOUND_LEVEL].low);
            if (level->delta) {
                stream_sound_level = options_edited.stream_sound_level;
                stream_sounds_set_volume(stream_sound_level);
                if (before != options_edited.stream_sound_level) {
                    bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
                }
            }
            // PAD_Y stops the other streams and plays a sound at this level. a
            // press while that sound plays does nothing
            if (menu_button_test_and_hold_back(PAD_Y, MENU_BUTTON_PRESSED)) {
                int in_use[SOUND_STREAMS];
                stream_sounds_in_use(in_use);
                bool playing = false;
                for (int i = 0; i < SOUND_STREAMS; i++) {
                    if (in_use[i] &&
                        stream_uses[i].sound == VOLUME_PREVIEW_SOUND) {
                        playing = true;
                        break;
                    }
                }
                if (!playing) {
                    stream_sounds_end(0);
                    stream_sound_play(VOLUME_PREVIEW_SOUND, 0);
                }
            }
            break;
        }
        case MUSIC_ROW:
            // the pick is locked until a story chapter has been cleared
            if (system_save.story_reached > 0) {
                options_music_pick = value_move_in_range(
                    options_music_pick, level->delta, item->input.wrap,
                    OPTIONS_MUSICS - 1, 0);
            }
            if (pad_bindings_command(menu_bindings[MENU_BINDING_CONFIRM]) ==
                MENU_COMMAND_CONFIRM) {
                music_stop();
                music_play(options_musics[options_music_pick]);
            }
            break;
        }
    } else {
        MenuPage *page = level->page_entry;
        switch (level->code) {
        case OPTIONS_CODE_RESET:
            settings_reset_sound(&options_edited);
            // @hack redundant: settings_reset_sound applies the levels, then
            // this code applies every one again. only the common_bank_level
            // store is needed
            music_level_set(options_edited.music_level);
            effects_level = options_edited.effects_level;
            common_bank_level = options_edited.effects_level;
            stream_sound_level = options_edited.stream_sound_level;
            stream_sounds_set_volume(stream_sound_level);
            bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
            break;
        case OPTIONS_CODE_LEAVE:
            level->next_mode = page->back_page;
            options_cursor_set(level, page->back_item);
            bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
            options_transition_ask = OPTIONS_ASK_PAGE_CLOSE;
            break;
        }
    }
    options_screen_step_draw_flagged(level, 0);
    options_top_draw_flagged(level, TOP_SOUND_ROW, 1);
    options_sound_draw_flagged(level, cursor);
    if (level->flags == 0 && level->next_mode != MENU_NEXT_MODE_NONE) {
        level->page = level->next_mode;
        level->next_mode = MENU_NEXT_MODE_NONE;
    }
    options_transition_ask = 0;
    return MENU_NEXT_MODE_NONE;
}

int options_controls_handler(MenuLevel *level)
{
    unsigned char cursor = level->item;
    MenuPage *page = level->page_entry;
    MenuItem *item = level->item_entry;
    unsigned char ask = 0;
    if (level->flags & MENU_LEVEL_BUSY) {
        menu_level_wait_step(level);
    } else if (level->back) {
        bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
        level->next_mode = level->code;
        options_cursor_set(level, level->back_item);
        options_transition_ask = OPTIONS_ASK_PAGE_CLOSE;
    } else if (level->code == MENU_CODE_NONE) {
        switch (cursor) {
        case VIBRATION_ROW: {
            unsigned char before = options_edited.vibration;
            options_edited.vibration =
                value_move_in_range(before, level->delta, item->input.wrap,
                                    setting_ranges[SETTING_VIBRATION].high,
                                    setting_ranges[SETTING_VIBRATION].low);
            if (before != options_edited.vibration) {
                bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
                // the rumble reads system_save, so the setting goes in first
                if (options_edited.vibration) {
                    system_save.vibration = options_edited.vibration;
                    rumble_request_set(player_pads[0], VIBRATION_PREVIEW,
                                       RUMBLE_PRIORITY_HIGHEST, RUMBLE_NO_OWNER,
                                       0);
                }
            }
            break;
        }
        case TILT_ROW:
            options_edited.first_person_tilt_inverted = value_move_in_range(
                options_edited.first_person_tilt_inverted, level->delta,
                item->input.wrap,
                setting_ranges[SETTING_FIRST_PERSON_TILT_INVERTED].high,
                setting_ranges[SETTING_FIRST_PERSON_TILT_INVERTED].low);
            if (level->delta) {
                bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
            }
            break;
        case UNDERWATER_STICK_ROW:
            options_edited.underwater_stick_inverted = value_move_in_range(
                options_edited.underwater_stick_inverted, level->delta,
                item->input.wrap,
                setting_ranges[SETTING_UNDERWATER_STICK_INVERTED].high,
                setting_ranges[SETTING_UNDERWATER_STICK_INVERTED].low);
            if (level->delta) {
                bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
            }
            break;
        }
    } else if (level->code == OPTIONS_CODE_RESET) {
        options_edited.first_person_tilt_inverted =
            setting_ranges[SETTING_FIRST_PERSON_TILT_INVERTED].initial;
        options_edited.vibration = setting_ranges[SETTING_VIBRATION].initial;
        options_edited.underwater_stick_inverted =
            setting_ranges[SETTING_UNDERWATER_STICK_INVERTED].initial;
        bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
    } else if (level->code == OPTIONS_CODE_LEAVE) {
        bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
        level->next_mode = page->back_page;
        options_cursor_set(level, page->back_item);
        options_transition_ask = OPTIONS_ASK_PAGE_CLOSE;
    } else {
        bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
        level->page = level->code;
        options_cursor_set(level, 0);
        level->flags |= MENU_LEVEL_OPENING;
        level->wait = 1;
        ask = OPTIONS_ASK_INNER_OPEN;
    }
    options_screen_step_draw_flagged(level, 0);
    options_top_draw_flagged(level, TOP_CONTROLS_ROW, 1);
    options_controls_draw_flagged(level, cursor);
    if (level->flags == 0 && level->next_mode != MENU_NEXT_MODE_NONE) {
        level->page = level->next_mode;
        level->next_mode = MENU_NEXT_MODE_NONE;
    }
    options_transition_ask = 0;
    if (ask) {
        options_transition_ask = ask;
    }
    return MENU_NEXT_MODE_NONE;
}

int options_controller_handler(MenuLevel *level)
{
    unsigned char cursor = level->item;
    short message = 0;
    if (level->flags & MENU_LEVEL_BUSY) {
        menu_level_wait_step(level);
    } else if (level->back) {
        bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
        // @hack redundant: an unused array that makes /GS add a stack cookie
        char unread[16];
        int bound[BUTTON_ACTIONS];
        for (int n = 0; n < BUTTON_ACTIONS; n++) {
            bound[n] = 0;
        }
        for (int i = 0; i < BUTTON_SLOTS; i++) {
            bound[options_edited.button_actions[i]] = 1;
        }
        for (int action = PAD_ACTION_NINPO; action <= PAD_ACTION_CAMERA;
             action++) {
            if (!bound[action]) {
                message = ACTION_UNBOUND_TEXT_ID;
                break;
            }
        }
        if (!message) {
            level->next_mode = level->code;
            options_cursor_set(level, level->back_item);
            options_transition_ask = OPTIONS_ASK_INNER_CLOSE;
        }
    } else if (level->code == MENU_CODE_NONE) {
        MenuItem *item = level->item_entry;
        if (level->delta) {
            bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
        }
        // @hack type: an unsigned char cast narrows each action. the int from
        // value_move_in_range could go straight into the assignment
        switch (level->item) {
        case X_ROW:
            options_edited.button_actions[X_SLOT] =
                (unsigned char)value_move_in_range(
                    options_edited.button_actions[X_SLOT], level->delta,
                    item->input.wrap,
                    setting_ranges[SETTING_BUTTON_SLOTS + X_SLOT].high,
                    setting_ranges[SETTING_BUTTON_SLOTS + X_SLOT].low);
            break;
        case Y_ROW:
            options_edited.button_actions[Y_SLOT] =
                (unsigned char)value_move_in_range(
                    options_edited.button_actions[Y_SLOT], level->delta,
                    item->input.wrap,
                    setting_ranges[SETTING_BUTTON_SLOTS + Y_SLOT].high,
                    setting_ranges[SETTING_BUTTON_SLOTS + Y_SLOT].low);
            break;
        case B_ROW:
            options_edited.button_actions[B_SLOT] =
                (unsigned char)value_move_in_range(
                    options_edited.button_actions[B_SLOT], level->delta,
                    item->input.wrap,
                    setting_ranges[SETTING_BUTTON_SLOTS + B_SLOT].high,
                    setting_ranges[SETTING_BUTTON_SLOTS + B_SLOT].low);
            break;
        case A_ROW:
            options_edited.button_actions[A_SLOT] =
                (unsigned char)value_move_in_range(
                    options_edited.button_actions[A_SLOT], level->delta,
                    item->input.wrap,
                    setting_ranges[SETTING_BUTTON_SLOTS + A_SLOT].high,
                    setting_ranges[SETTING_BUTTON_SLOTS + A_SLOT].low);
            break;
        case B_Y_ROW:
            options_edited.button_actions[B_Y_SLOT] =
                (unsigned char)value_move_in_range(
                    options_edited.button_actions[B_Y_SLOT], level->delta,
                    item->input.wrap,
                    setting_ranges[SETTING_BUTTON_SLOTS + B_Y_SLOT].high,
                    setting_ranges[SETTING_BUTTON_SLOTS + B_Y_SLOT].low);
            break;
        case A_X_ROW:
            options_edited.button_actions[A_X_SLOT] =
                (unsigned char)value_move_in_range(
                    options_edited.button_actions[A_X_SLOT], level->delta,
                    item->input.wrap,
                    setting_ranges[SETTING_BUTTON_SLOTS + A_X_SLOT].high,
                    setting_ranges[SETTING_BUTTON_SLOTS + A_X_SLOT].low);
            break;
        case LEFT_TRIGGER_ROW:
            options_edited.button_actions[LEFT_TRIGGER_SLOT] =
                (unsigned char)value_move_in_range(
                    options_edited.button_actions[LEFT_TRIGGER_SLOT],
                    level->delta, item->input.wrap,
                    setting_ranges[SETTING_BUTTON_SLOTS + LEFT_TRIGGER_SLOT]
                        .high,
                    setting_ranges[SETTING_BUTTON_SLOTS + LEFT_TRIGGER_SLOT]
                        .low);
            break;
        case RIGHT_TRIGGER_ROW:
            options_edited.button_actions[RIGHT_TRIGGER_SLOT] =
                (unsigned char)value_move_in_range(
                    options_edited.button_actions[RIGHT_TRIGGER_SLOT],
                    level->delta, item->input.wrap,
                    setting_ranges[SETTING_BUTTON_SLOTS + RIGHT_TRIGGER_SLOT]
                        .high,
                    setting_ranges[SETTING_BUTTON_SLOTS + RIGHT_TRIGGER_SLOT]
                        .low);
            break;
        case BLACK_ROW:
            options_edited.button_actions[BLACK_SLOT] =
                (unsigned char)value_move_in_range(
                    options_edited.button_actions[BLACK_SLOT], level->delta,
                    item->input.wrap,
                    setting_ranges[SETTING_BUTTON_SLOTS + BLACK_SLOT].high,
                    setting_ranges[SETTING_BUTTON_SLOTS + BLACK_SLOT].low);
            break;
        case WHITE_ROW:
            options_edited.button_actions[WHITE_SLOT] =
                (unsigned char)value_move_in_range(
                    options_edited.button_actions[WHITE_SLOT], level->delta,
                    item->input.wrap,
                    setting_ranges[SETTING_BUTTON_SLOTS + WHITE_SLOT].high,
                    setting_ranges[SETTING_BUTTON_SLOTS + WHITE_SLOT].low);
            break;
        }
    } else if (level->code == OPTIONS_CODE_RESET) {
        bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
        settings_reset_buttons(&options_edited);
    }
    options_screen_step_draw_flagged(level, message);
    options_controller_draw_flagged(level, cursor);
    if (level->flags == 0 && level->next_mode != MENU_NEXT_MODE_NONE) {
        level->page = level->next_mode;
        level->next_mode = MENU_NEXT_MODE_NONE;
    }
    options_transition_ask = 0;
    return MENU_NEXT_MODE_NONE;
}

int options_screen_page_handler(MenuLevel *level)
{
    MenuPage *page = level->page_entry;
    MenuItem *item = level->item_entry;
    unsigned char cursor = level->item;
    unsigned char ask = 0;
    char wide = 1;
    if (level->page == OPTIONS_PAGE_SCREEN_NARROW) {
        wide = 0;
    }
    if (level->flags & MENU_LEVEL_BUSY) {
        menu_level_wait_step(level);
    } else if (level->back) {
        bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
        level->next_mode = level->code;
        options_transition_ask = OPTIONS_ASK_PAGE_CLOSE;
    } else if (level->code == MENU_CODE_NONE) {
        if (level->item == FULL_WIDTH_ROW && wide) {
            options_edited.full_width = value_move_in_range(
                options_edited.full_width, level->delta, item->input.wrap,
                setting_ranges[SETTING_FULL_WIDTH].high,
                setting_ranges[SETTING_FULL_WIDTH].low);
            if (level->delta) {
                bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
                if (!options_edited.full_width) {
                    screen_width_scale = 0.75F;
                } else {
                    screen_width_scale = 1.0F;
                }
            }
        }
    } else {
        switch (level->code) {
        case OPTIONS_CODE_RESET:
            if (wide) {
                bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
                // @bug logic: screen_width_scale isn't set for the new
                // full_width. a movie keeps the old width until settings_apply
                // or system_save_reset sets it
                options_edited.full_width =
                    setting_ranges[SETTING_FULL_WIDTH].initial;
            }
            break;
        case OPTIONS_CODE_LEAVE:
            bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
            level->next_mode = page->back_page;
            options_transition_ask = OPTIONS_ASK_PAGE_CLOSE;
            break;
        default:
            if (!level->flags) {
                bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
                level->page = level->code;
                options_cursor_set(level, 0);
                level->flags |= MENU_LEVEL_OPENING;
                level->wait = 1;
                ask = OPTIONS_ASK_INNER_OPEN;
            }
            break;
        }
    }
    options_screen_step_draw_flagged(level, 0);
    options_top_draw_flagged(level, TOP_SCREEN_ROW, 1);
    options_screen_page_draw_flagged(level, cursor, wide);
    if (level->flags == 0 && level->next_mode != MENU_NEXT_MODE_NONE) {
        level->page = level->next_mode;
        level->next_mode = MENU_NEXT_MODE_NONE;
        options_cursor_set(level, page->back_item);
    }
    options_transition_ask = 0;
    if (ask) {
        options_transition_ask = ask;
    }
    return MENU_NEXT_MODE_NONE;
}

int options_banner_handler(MenuLevel *level)
{
    unsigned char cursor = level->item;
    if (level->flags & MENU_LEVEL_BUSY) {
        menu_level_wait_step(level);
    } else if (level->back) {
        bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
        level->next_mode = level->code;
        options_cursor_set(level, level->back_item);
        // @bug logic: page is tested, where next_mode is meant. on a narrow
        // screen, back would go to the page that has FULL_WIDTH_ROW. no option
        // opens the banner
        //
        // @hack spelling: 0 on the left, as in options_top_handler
        if (level->page == OPTIONS_PAGE_SCREEN &&
            0 == (system_state.video_flags & XC_VIDEO_FLAGS_WIDESCREEN)) {
            level->page = OPTIONS_PAGE_SCREEN_NARROW;
        }
        options_transition_ask = OPTIONS_ASK_INNER_CLOSE;
    } else if (level->code != MENU_CODE_NONE) {
        MenuPage *page = level->page_entry;
        if (level->code == OPTIONS_CODE_LEAVE) {
            level->next_mode = page->back_page;
            options_cursor_set(level, page->back_item);
            options_transition_ask = OPTIONS_ASK_INNER_CLOSE;
            // @hack spelling: 0 on the left, as in options_top_handler
            if (level->next_mode == OPTIONS_PAGE_SCREEN &&
                0 == (system_state.video_flags & XC_VIDEO_FLAGS_WIDESCREEN)) {
                level->next_mode = OPTIONS_PAGE_SCREEN_NARROW;
            }
        }
    }
    PageRequest request;
    char states[1] = {ROW_PLAIN};
    states[cursor] = ROW_PICKED;
    request.mode = PAGE_CURSOR_IN_LIST;
    request.states = states;
    request.items = 1;
    request.index = cursor;
    OPTIONS_TRANSITION_KIND_SET(request.state);
    if (options_banner_draw(&request) == 1) {
        menu_level_set_flag(level, OPTIONS_FLAG_PAGE, 1);
    } else {
        menu_level_set_flag(level, OPTIONS_FLAG_PAGE, 0);
    }
    options_transition_ask = 0;
    if (level->flags == 0 && level->next_mode != MENU_NEXT_MODE_NONE) {
        level->page = level->next_mode;
        level->next_mode = MENU_NEXT_MODE_NONE;
    }
    return MENU_NEXT_MODE_NONE;
}

// a change shows at once, with the gamma that settings_apply would set
int options_gauges_handler(MenuLevel *level)
{
    unsigned char cursor = level->item;
    MenuItem *item = level->item_entry;
    unsigned char gamma_before = options_edited.gamma_setting;
    unsigned char brightness_before = options_edited.brightness_setting;
    unsigned char contrast_before = options_edited.contrast_setting;
    if (level->flags & MENU_LEVEL_BUSY) {
        menu_level_wait_step(level);
    } else {
        if (level->back) {
            bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
            level->next_mode = level->code;
            level->item = level->back_item;
            // @hack spelling: 0 on the left, as in options_top_handler
            if (level->next_mode == OPTIONS_PAGE_SCREEN &&
                0 == (system_state.video_flags & XC_VIDEO_FLAGS_WIDESCREEN)) {
                level->next_mode = OPTIONS_PAGE_SCREEN_NARROW;
            }
            options_transition_ask = OPTIONS_ASK_INNER_CLOSE;
        } else if (level->code == MENU_CODE_NONE) {
            switch (cursor) {
            case GAMMA_ROW:
                options_edited.gamma_setting = value_move_in_range(
                    options_edited.gamma_setting, level->delta,
                    item->input.wrap, setting_ranges[SETTING_GAMMA].high,
                    setting_ranges[SETTING_GAMMA].low);
                if (level->delta &&
                    gamma_before != options_edited.gamma_setting) {
                    bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
                }
                break;
            case BRIGHTNESS_ROW:
                options_edited.brightness_setting = value_move_in_range(
                    options_edited.brightness_setting, level->delta,
                    item->input.wrap, setting_ranges[SETTING_BRIGHTNESS].high,
                    setting_ranges[SETTING_BRIGHTNESS].low);
                if (level->delta &&
                    brightness_before != options_edited.brightness_setting) {
                    bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
                }
                break;
            case CONTRAST_ROW:
                options_edited.contrast_setting = value_move_in_range(
                    options_edited.contrast_setting, level->delta,
                    item->input.wrap, setting_ranges[SETTING_CONTRAST].high,
                    setting_ranges[SETTING_CONTRAST].low);
                if (level->delta &&
                    contrast_before != options_edited.contrast_setting) {
                    bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
                }
                break;
            }
        } else {
            MenuPage *page = level->page_entry;
            switch (level->code) {
            case OPTIONS_CODE_RESET:
                settings_reset_picture(&options_edited);
                // @hack redundant: the gamma is set here, though the test of
                // the three settings below covers it
                gamma_set(options_edited.gamma_setting * 0.1F + 1.0F,
                          options_edited.contrast_setting * 0.5F - 10.0F,
                          options_edited.brightness_setting * 5.0F - 50.0F);
                bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
                break;
            case OPTIONS_CODE_LEAVE:
                bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
                level->next_mode = page->back_page;
                options_cursor_set(level, page->back_item);
                // @hack spelling: 0 on the left, as in options_top_handler
                if (level->next_mode == OPTIONS_PAGE_SCREEN &&
                    0 == (system_state.video_flags &
                          XC_VIDEO_FLAGS_WIDESCREEN)) {
                    level->next_mode = OPTIONS_PAGE_SCREEN_NARROW;
                }
                options_transition_ask = OPTIONS_ASK_INNER_CLOSE;
                break;
            }
        }
        if (gamma_before != options_edited.gamma_setting ||
            brightness_before != options_edited.brightness_setting ||
            contrast_before != options_edited.contrast_setting) {
            gamma_set(options_edited.gamma_setting * 0.1F + 1.0F,
                      options_edited.contrast_setting * 0.5F - 10.0F,
                      options_edited.brightness_setting * 5.0F - 50.0F);
        }
    }
    options_gauges_draw_flagged(level, cursor);
    if (level->flags == 0 && level->next_mode != MENU_NEXT_MODE_NONE) {
        level->page = level->next_mode;
        level->next_mode = MENU_NEXT_MODE_NONE;
    }
    options_transition_ask = 0;
    return MENU_NEXT_MODE_NONE;
}

int options_text_handler(MenuLevel *level)
{
    if (level->flags & MENU_LEVEL_BUSY) {
        menu_level_wait_step(level);
    } else if (level->back) {
        bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
        level->next_mode = level->code;
        options_cursor_set(level, level->back_item);
        options_transition_ask = OPTIONS_ASK_PAGE_CLOSE;
    } else if (level->code != MENU_CODE_NONE) {
        MenuPage *page = level->page_entry;
        if (level->code == OPTIONS_CODE_LEAVE) {
            level->next_mode = page->back_page;
            options_cursor_set(level, page->back_item);
            options_transition_ask = OPTIONS_ASK_PAGE_CLOSE;
        }
    }
    options_screen_step_draw_flagged(level, 0);
    options_top_draw_flagged(level, TOP_TEXT_ROW, 1);
    options_text_draw_flagged(level, 0);
    if (level->flags == 0 && level->next_mode != MENU_NEXT_MODE_NONE) {
        level->page = level->next_mode;
        level->next_mode = MENU_NEXT_MODE_NONE;
    }
    options_transition_ask = 0;
    return MENU_NEXT_MODE_NONE;
}

// only the banner and gauge pages omit both header and caption
void options_screen_step_draw_flagged(MenuLevel *level, short message)
{
    PageRequest header;
    OPTIONS_TRANSITION_KIND_SET(header.state);
    if (options_header_step_draw(&header) == 1) {
        menu_level_set_flag(level, OPTIONS_FLAG_HEADER, 1);
    } else {
        menu_level_set_flag(level, OPTIONS_FLAG_HEADER, 0);
    }
    PromptRequest caption;
    caption.message = message;
    OPTIONS_TRANSITION_KIND_SET(caption.transition_kind);
    if (options_caption_step_draw(&caption) == 1) {
        menu_level_set_flag(level, OPTIONS_FLAG_CAPTION, 1);
    } else {
        menu_level_set_flag(level, OPTIONS_FLAG_CAPTION, 0);
    }
}

// with picked set, row's page is open and the cursor is in it
void options_top_draw_flagged(MenuLevel *level, unsigned char row, char picked)
{
    PageRequest request;
    char states[TOP_ROWS] = {ROW_PLAIN, ROW_PLAIN, ROW_PLAIN,
                             ROW_PLAIN, ROW_PLAIN, ROW_PLAIN};
    if (picked) {
        states[row] = ROW_PICKED;
    }
    request.mode = PAGE_CURSOR_IN_LIST;
    request.states = states;
    request.items = TOP_ROWS;
    request.first = 0;
    request.index = row;
    OPTIONS_TRANSITION_KIND_SET(request.state);
    if (options_top_rows_step_draw(&request) == 1) {
        menu_level_set_flag(level, OPTIONS_FLAG_TOP, 1);
    } else {
        menu_level_set_flag(level, OPTIONS_FLAG_TOP, 0);
    }
}

void options_language_draw_flagged(MenuLevel *level, unsigned char row)
{
    PageRequest request;
#ifdef NGB_ARM64
    char states[LANGUAGE_PAGE_ROWS];
    for (char &state : states) {
        state = ROW_PLAIN;
    }
#else
    char states[5] = {ROW_PLAIN, ROW_PLAIN, ROW_PLAIN, ROW_PLAIN, ROW_PLAIN};
    // @bug memory: rows 5 and 6 write past the end of states
#endif
    states[row] = ROW_PICKED;
    request.mode = PAGE_CURSOR_IN_LIST;
    request.states = states;
    // no options draw reads items, so items need not count rows here or below
    request.items = 4;
    request.first = 0;
    request.index = row;
    OPTIONS_TRANSITION_KIND_SET(request.state);
    if (options_language_step_draw(&request) == 1) {
        menu_level_set_flag(level, OPTIONS_FLAG_PAGE, 1);
    } else {
        menu_level_set_flag(level, OPTIONS_FLAG_PAGE, 0);
    }
}

void options_sound_draw_flagged(MenuLevel *level, unsigned char row)
{
    PageRequest request;
    char states[SOUND_PAGE_ROWS] = {ROW_PLAIN, ROW_PLAIN, ROW_PLAIN,
                                    ROW_PLAIN, ROW_PLAIN, ROW_PLAIN};
    // @hack type: narrow the int selection to a byte first
    unsigned short pick = (unsigned char)options_music_pick;
    states[row] = ROW_PICKED;
    request.mode = PAGE_CURSOR_IN_LIST;
    request.states = states;
    request.ids = &pick;
    request.items = SOUND_PAGE_ROWS;
    request.first = 0;
    request.index = row;
    OPTIONS_TRANSITION_KIND_SET(request.state);
    if (options_sound_step_draw(&request) == 1) {
        menu_level_set_flag(level, OPTIONS_FLAG_PAGE, 1);
    } else {
        menu_level_set_flag(level, OPTIONS_FLAG_PAGE, 0);
    }
}

void options_controls_draw_flagged(MenuLevel *level, unsigned char row)
{
    PageRequest request;
    char states[5] = {ROW_PLAIN, ROW_PLAIN, ROW_PLAIN, ROW_PLAIN, ROW_PLAIN};
    // @bug memory: row 5 writes past the end of states
    states[row] = ROW_PICKED;
    request.mode = PAGE_CURSOR_IN_LIST;
    request.states = states;
    request.items = 5;
    request.index = row;
    OPTIONS_TRANSITION_KIND_SET(request.state);
    if (options_controls_step_draw(&request) == 1) {
        menu_level_set_flag(level, OPTIONS_FLAG_PAGE, 1);
    } else {
        menu_level_set_flag(level, OPTIONS_FLAG_PAGE, 0);
    }
}

void options_screen_page_draw_flagged(MenuLevel *level, unsigned char row,
                                      char wide)
{
    PageRequest request;
    char states[5] = {ROW_PLAIN, ROW_PLAIN, ROW_PLAIN, ROW_PLAIN, ROW_PLAIN};
    states[row] = ROW_PICKED;
    request.mode = PAGE_CURSOR_IN_LIST;
    request.states = states;
    // @hack spelling: items is set to 3 before the test, rather than to
    // wide ? 4 : 3
    request.items = 3;
    request.index = row;
    if (wide) {
        request.items = 4;
    }
    request.first = 0;
    OPTIONS_TRANSITION_KIND_SET(request.state);
    if (options_screen_page_step_draw(&request) == 1) {
        menu_level_set_flag(level, OPTIONS_FLAG_PAGE, 1);
    } else {
        menu_level_set_flag(level, OPTIONS_FLAG_PAGE, 0);
    }
}

void options_text_draw_flagged(MenuLevel *level, unsigned char row)
{
    PageRequest request;
    char states[1] = {ROW_PLAIN};
    states[row] = ROW_PICKED;
    request.mode = PAGE_CURSOR_IN_LIST;
    request.states = states;
    request.items = 1;
    request.index = row;
    OPTIONS_TRANSITION_KIND_SET(request.state);
    if (options_text_step_draw(&request) == 1) {
        menu_level_set_flag(level, OPTIONS_FLAG_PAGE, 1);
    } else {
        menu_level_set_flag(level, OPTIONS_FLAG_PAGE, 0);
    }
}

void options_controller_draw_flagged(MenuLevel *level, unsigned char row)
{
    PageRequest request;
    char states[CONTROLLER_ROWS] = {ROW_PLAIN, ROW_PLAIN, ROW_PLAIN, ROW_PLAIN,
                                    ROW_PLAIN, ROW_PLAIN, ROW_PLAIN, ROW_PLAIN,
                                    ROW_PLAIN, ROW_PLAIN, ROW_PLAIN};
    states[row] = ROW_PICKED;
    request.mode = PAGE_CURSOR_IN_LIST;
    request.states = states;
    request.items = CONTROLLER_ROWS;
    request.index = row;
    OPTIONS_TRANSITION_KIND_SET(request.state);
    if (options_controller_step_draw(&request) == 1) {
        menu_level_set_flag(level, OPTIONS_FLAG_PAGE, 1);
    } else {
        menu_level_set_flag(level, OPTIONS_FLAG_PAGE, 0);
    }
}

void options_gauges_draw_flagged(MenuLevel *level, unsigned char row)
{
    PageRequest request;
    char states[GAUGES_ROWS] = {ROW_PLAIN, ROW_PLAIN, ROW_PLAIN, ROW_PLAIN,
                                ROW_PLAIN};
    states[row] = ROW_PICKED;
    request.mode = PAGE_CURSOR_IN_LIST;
    request.states = states;
    request.items = GAUGES_ROWS;
    request.index = row;
    OPTIONS_TRANSITION_KIND_SET(request.state);
    if (options_gauges_step_draw(&request) == 1) {
        menu_level_set_flag(level, OPTIONS_FLAG_PAGE, 1);
    } else {
        menu_level_set_flag(level, OPTIONS_FLAG_PAGE, 0);
    }
}
