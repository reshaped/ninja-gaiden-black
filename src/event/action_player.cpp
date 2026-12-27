// the actions that give the player control or take it, draw a text or a
// sprite, open a text box, or show a unit's life bar

#include "character/actions.h"
#include "character/move.h"
#include "character/state.h"
#include "event/actions.h"
#include "game/pad_control.h"
#include "game/pads.h"
#include "hud/unit_bars.h"
#include "item/unit.h"
#include "map/play.h"
#include "text/texts.h"
#include "ui/label.h"
#include "ui/sprite.h"
#include "ui/text_box.h"
#include "ui/tween.h"
#include "unit/unit.h"

#define DRAW_ORDER 0x1ea // the Sprite.order of what these actions draw
// the middle of the TEXT_BOX_FADED box's text, in pixels
#define FADED_BOX_X 360
#define FADED_BOX_Y 400

// @hack link: adding __forceinline to the static player_control_take keeps both
// control_off actions out of line in event_actions_run
static __forceinline void player_control_take(int finish)
{
    player_control_set(0);
    item_units_finish_all(finish);
    if (units[0].family == UNIT_CHARACTER) {
        bool in_pad_move = false;
        if (pad_control_in_move()) {
            in_pad_move = true;
        }
        Move *move = unit_move(&units[0], units[0].move);
        if ((move && (move->action == ACTION_PAD_MOVE_ZOOM ||
                      move->action == ACTION_PAD_MOVE)) ||
            in_pad_move) {
            units[0].start_move = 0;
        }
    }
}

bool action_player_control_on(unsigned char mode)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    player_control_set(1);
    return true;
}

bool action_player_pad_action_enable(unsigned char mode, int action)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (units[0].family == UNIT_CHARACTER && units[0].record < CHARACTERS) {
        pad_action_enable(character_states[units[0].record].pad, action, 1);
    }
    return true;
}

bool action_player_control_off(unsigned char mode)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    player_control_take(ITEM_FINISH_UNKEPT);
    return true;
}

bool action_player_pad_action_disable(unsigned char mode, int action)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    if (units[0].family == UNIT_CHARACTER && units[0].record < CHARACTERS) {
        pad_action_enable(character_states[units[0].record].pad, action, 0);
    }
    return true;
}

bool action_player_control_off_keeping_items(unsigned char mode)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    player_control_take(ITEM_FINISH_UNKEPT_BUT_PLAYERS);
    return true;
}

bool action_text_draw(unsigned char mode, const char *text, int x, int y)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    char *section = text_section_copy(TEXT_DRAW_SLOT, text);
    if (section) {
        Label label;
        label_init(&label, section, x, y, DRAW_ORDER, event_text_font);
        label_draw(&label);
    }
    return true;
}

bool action_text_draw_anchored(unsigned char mode, const char *text, int x,
                               int y, unsigned char anchor)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    char *section = text_section_copy(TEXT_DRAW_ANCHORED_SLOT, text);
    if (section) {
        Label label;
        label_init(&label, section, x, y, DRAW_ORDER, event_text_font);
        label.anchor = anchor;
        label_draw(&label);
    }
    return true;
}

bool action_text_box_open(unsigned char mode, const char *text)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    char *section = text_section_copy(TEXT_BOX_SLOT, text);
    if (section) {
        // @bug uninitialized: the label uses whatever order was on the stack
        // if it falls between 301 and 511 inclusive. otherwise it uses 480
        TextBoxRequest request;
#ifdef NGB_ARM64
        // the xbox value is unknown. choose the order that most values give
        request.order = 0;
#endif
        request.text = section;
        request.font = event_text_font;
        request.x = WINDOW_BOX_X;
        request.y = WINDOW_BOX_Y;
        request.box = MAIN_BOX;
        request.scale_x = 1.0F;
        request.scale_y = 1.0F;
        request.alpha = 1.0F;
        request.anchor = WINDOW_BOX_ANCHOR;
        request.holds = 1;
        request.line_limit = LABEL_PAGE_LINES;
        request.timing = TEXT_BOX_UNTIMED;
        request.mode = TEXT_BOX_WINDOW;
        text_box_open(&request);
    }
    return true;
}

bool action_text_box_open_not_holding(unsigned char mode, const char *text)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    char *section = text_section_copy(TEXT_BOX_NOT_HOLDING_SLOT, text);
    if (section) {
        // @bug uninitialized: order is unset as in action_text_box_open
        //
        // @hack spelling: store holds after timing, matching
        // action_text_box_open. the fields could otherwise follow
        // TextBoxRequest declaration order
        TextBoxRequest request;
#ifdef NGB_ARM64
        // the xbox value is unknown. choose the order that most values give
        request.order = 0;
#endif
        request.text = section;
        request.font = event_text_font;
        request.x = WINDOW_BOX_X;
        request.y = WINDOW_BOX_Y;
        request.box = MAIN_BOX;
        request.scale_x = 1.0F;
        request.scale_y = 1.0F;
        request.alpha = 1.0F;
        request.anchor = WINDOW_BOX_ANCHOR;
        request.line_limit = LABEL_PAGE_LINES;
        request.timing = TEXT_BOX_UNTIMED;
        request.holds = 0;
        request.mode = TEXT_BOX_WINDOW;
        text_box_open(&request);
    }
    return true;
}

bool action_text_box_reveal(unsigned char mode, int duration)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    // @bug uninitialized: waits_while_paused is never set. nothing reads it
    // for a TWEEN_REVEAL
    TweenRequest request;
    request.to = 0.0F;
    request.duration = duration;
    request.index = MAIN_BOX;
    request.target = TWEEN_LABEL_EFFECT;
    request.curve = TWEEN_REVEAL;
    request.holds = 1;
    request.ends_owner = 0;
    text_box_tween_add(&request);
    return true;
}

bool action_text_box_open_faded(unsigned char mode, const char *text)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    char *section = text_section_copy(TEXT_BOX_FADED_SLOT, text);
    if (section) {
        // @bug uninitialized: order is never set, as in action_text_box_open
        TextBoxRequest request;
#ifdef NGB_ARM64
        // the xbox value is unknown. choose the order that most values give
        request.order = 0;
#endif
        request.text = section;
        request.font = event_text_font;
        request.x = FADED_BOX_X;
        request.y = FADED_BOX_Y;
        request.box = MAIN_BOX;
        request.scale_x = 1.0F;
        request.scale_y = 1.0F;
        request.alpha = 1.0F;
        request.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        request.holds = 1;
        request.line_limit = LABEL_PAGE_LINES;
        request.timing = TEXT_BOX_UNTIMED;
        request.mode = TEXT_BOX_FADED;
        text_box_open(&request);
    }
    return true;
}

bool action_unit_bar_set(unsigned short kind, unsigned char mode,
                         unsigned char take, unsigned char number,
                         unsigned char part)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    unsigned int request = take == 1 ? UNIT_BAR_TAKE : UNIT_BAR_CLEAR;
    unsigned char i;
    for (i = 0; i < UNITS; i++) {
        if (units[i].family == UNIT_CHARACTER && kind == units[i].kind &&
            number == units[i].number) {
            break;
        }
    }
    if (i < UNITS) {
        if (part > UNIT_WHOLE) {
            part = UNIT_WHOLE;
        }
        unit_bar_set(&units[i], request, part);
    }
    return true;
}

bool action_sprite_119_draw(unsigned char mode, int x, int y)
{
    if (mode == ACTION_DONE) {
        return true;
    }
    if (mode == ACTION_WAIT) {
        return false;
    }
    Sprite sprite;
    sprite_init(&sprite, 0x119, x, y, DRAW_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_END);
    sprite_queue(&sprite);
    return true;
}
