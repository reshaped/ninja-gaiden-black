// the actions that give items, ask for a save, show a chapter, a prompt or a
// caption, move the chapter on, or wait for a button

#include <stdio.h>
#include <string.h>
#include "character/state.h"
#include "event/actions.h"
#include "event/conditions.h"
#include "event/event.h"
#include "game/boot.h"
#include "game/chapter.h"
#include "game/mode.h"
#include "hud/item_get.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "item/inventory.h"
#include "item/table.h"
#include "map/link.h"
#include "map/map.h"
#include "map/play.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "save/saved_game.h"
#include "save/watched_totals.h"
#include "sound/play.h"
#include "text/texts.h"
#include "ui/bank_slots.h"
#include "ui/chapter_screen.h"
#include "ui/results.h"
#include "ui/text_box.h"
#include "unit/lookup.h"
#include "unit/unit.h"
#include "event/action_play/text.inc"

// @hack link: adding __forceinline to the static item_announce keeps
// action_item_announce out of line in event_actions_run
static __forceinline void item_announce(unsigned short item)
{
    int i;
    unsigned short listed;
    for (i = 0; i < ANNOUNCED_ITEMS; i++) {
        listed = saved_game.announced_items[i];
        if (item == listed || listed == ITEM_NONE) {
            break;
        }
    }
    unsigned short stand_in = unit_kind_remap(UNIT_ITEM, item);
    if (i < ANNOUNCED_ITEMS) {
        item_get_start_script(stand_in);
        // @bug logic: the search uses the original item ID but the list stores
        // its stand-in. each announcement can add another copy of the stand-in.
        // once the list fills, only IDs already on it trigger announcements
        if (listed == ITEM_NONE) {
            saved_game.announced_items[i] = stand_in;
        }
    }
}

SaveRequest save_request;

unsigned char map_state;

bool action_item_announce(unsigned char mode, unsigned short item)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (item < ITEM_NONE) {
        item_announce(item);
    }
    return true;
}

bool action_save_request(unsigned char mode, unsigned short install_list,
                         unsigned short start_slot, float x, float y, float z,
                         int angle_x, int angle_y, int angle_z,
                         unsigned short event)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    Vector position;
    __declspec(align(16)) Matrix rotation;
    vector_set(&position, x, y, z, 1.0F);
    matrix_push_base();
    matrix_rotate_y(angle_y);
    matrix_rotate_x(angle_x);
    matrix_rotate_z(angle_z);
    matrix_current_get(&rotation);
    matrix_pop(1);
    save_request.used = SAVE_REQUEST_WITH_SCREEN;
    save_request.install_list = install_list;
    save_request.start_slot = start_slot;
    save_request.position = position;
    save_request.rotation = rotation;
    save_request.event = event;
    return true;
}

bool action_chapter_screen_show(unsigned char mode, unsigned char whole,
                                unsigned char shown)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    chapter_shown = shown;
    // @hack redundant: chapter_screen_key_take repeats this language check
    if (language == LANGUAGE_JAPANESE) {
        chapter_screen_key_take();
    }
    if (whole) {
        chapter_screen_state_set(CHAPTER_SCREEN_LOADING);
    } else {
        // @bug logic: skipping CHAPTER_SCREEN_LOADING skips the images, pause
        // and menus_out increment. closing the screen still decrements
        // menus_out and releases a pause that another system may own
        chapter_screen_state_set(CHAPTER_SCREEN_FADING);
    }
    return true;
}

bool action_results_show(unsigned char mode, unsigned char whole,
                         unsigned char shown)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    chapter_shown = shown;
    if (whole) {
        results_state_set(RESULTS_LOADING);
    } else {
        // @bug logic: this skips RESULTS_LOADING, which takes the counts the
        // fade draws and holds play. the screen's end still lets play go,
        // whoever held it
        results_state_set(RESULTS_TALLY_FADING);
    }
    return true;
}

bool action_prompt_show(unsigned char mode, const char *text)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    char *section = text_section_copy(PROMPT_SHOW_SLOT, text);
    if (section && units[0].family == UNIT_CHARACTER &&
        units[0].record < CHARACTERS &&
        character_states[units[0].record].enabled == true &&
        player_control == 1) {
        prompt_request(section, event_text_font);
    }
    return true;
}

bool action_pad_button_wait(unsigned char mode, unsigned char unused,
                            unsigned char button, unsigned int steps,
                            Event *event)
{
    bool result = false;
    unsigned char port = player_pads[0];
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    int mask = 0;
    // @hack link: this switch writes out the masks, as player_pad_button_test
    // does. a shared helper changes the code of this function and
    // event_actions_run
    switch (button) {
    case BUTTON_START:
        mask = PAD_START;
        break;
    case BUTTON_BACK:
        mask = PAD_BACK;
        break;
    case BUTTON_LEFT_THUMB:
        mask = PAD_LEFT_THUMB;
        break;
    case BUTTON_RIGHT_THUMB:
        mask = PAD_RIGHT_THUMB;
        break;
    case BUTTON_UP:
        mask = PAD_UP;
        break;
    case BUTTON_DOWN:
        mask = PAD_DOWN;
        break;
    case BUTTON_LEFT:
        mask = PAD_LEFT;
        break;
    case BUTTON_RIGHT:
        mask = PAD_RIGHT;
        break;
    case BUTTON_A:
        mask = PAD_A;
        break;
    case BUTTON_B:
        mask = PAD_B;
        break;
    case BUTTON_X:
        mask = PAD_X;
        break;
    case BUTTON_Y:
        mask = PAD_Y;
        break;
    case BUTTON_BLACK:
        mask = PAD_BLACK;
        break;
    case BUTTON_WHITE:
        mask = PAD_WHITE;
        break;
    case BUTTON_LEFT_TRIGGER:
        mask = PAD_LEFT_TRIGGER;
        break;
    case BUTTON_RIGHT_TRIGGER:
        mask = PAD_RIGHT_TRIGGER;
        break;
    case BUTTON_X_TOO:
        mask = PAD_X;
        break;
    case BUTTON_A_OR_X:
        mask = PAD_A | PAD_X;
        break;
    }
    if (event->action_steps >= steps) {
        result = true;
    } else {
        bool ends = true;
        if (pads[port].pressed_lately & mask) {
            pads[port].press.clear = 1;
        } else if (menu_done != 1) {
            ends = false;
        }
        if (ends) {
            event->action_steps = steps;
            channels_stop(CHANNELS_UNKEPT);
            rumble_request_set(player_pads[0], RUMBLE_NONE,
                               RUMBLE_PRIORITY_HIGHEST, RUMBLE_NO_OWNER, 0);
            result = true;
        }
    }
    return result;
}

bool action_chapter_advance(unsigned char mode)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (++chapter >= CHAPTERS) {
        map_state = MAP_STATE_CLEARED;
        chapter = CHAPTERS - 1;
    }
    watched_changed[WATCHED_CHAPTER] = 1;
    return true;
}

#define CHAPTER_CURRENT_LIMIT 0x10

bool action_chapter_current_set(unsigned char mode, unsigned char current)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    chapter_current = current;
    if (current >= CHAPTER_CURRENT_LIMIT) {
        chapter_current = CHAPTER_CURRENT_LIMIT - 1;
    }
    memset(saved_game.level_counts, 0, sizeof(saved_game.level_counts));
    watched_changed[WATCHED_CHAPTER_CURRENT] = 1;
    return true;
}

bool action_caption_open(const char *text, unsigned short x, unsigned short y,
                         unsigned char mode)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    char *section = text_section_copy(CAPTION_TEXT_SLOT, text);
    if (game_mode_running == MODE_MISSION_PLAY &&
        saved_game.play_mode == PLAY_MODE_CHAPTER_ROW) {
        // @bug memory: strcpy would read a null section before the check below.
        // the row number can also push a long caption into the next slot.
        // nothing sets PLAY_MODE_CHAPTER_ROW, so neither happens
        char copy[TEXT_SECTION_BYTES];
        saved_game.row_position =
            chapter_row_position(saved_game.chapter_row, map_current);
        strcpy(copy, section);
        sprintf(section, CAPTION_ROW_POSITION_TEXT, saved_game.row_position + 1,
                copy);
    }
    if (section) {
        caption_open(section, x, y);
    }
    return true;
}

#define ITEM_GIVE_SOUND 0x6e

bool action_item_give(unsigned char mode, unsigned short item, char count)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (saved_game.difficulty) {
        return true;
    }
    if (item < ITEM_NONE) {
        inventory_add(item, count);
        item_announce(item);
        bank_sound_start(ITEM_GIVE_SOUND, SOUND_NO_UNIT);
    }
    return true;
}
