// message strip and window, page turns and initial text colour

#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "game/play.h"
#include "map/map.h"
#include "math/float_quotient.h"
#include "math/vector.h"
#include "ui/label.h"
#include "ui/message_window.h"
#include "ui/sprite.h"
#include "ui/text_box.h"

// close the window as in the _and_release functions. finishing an existing
// close immediately leaves play_hold, menus_out and text_box_advance_buttons
// unchanged
void message_strip_close(void);
void message_window_close(void);

int message_strip_state;

float message_strip_level;

int message_window_steps_left;

int message_window_state;

Label *message_window_label;

float message_strip_scale;

int message_strip_steps_left;

int text_box_advance_buttons;

int label_advance(Label *label, int release, unsigned short mode)
{
    TextBoxTween *tween = label->effect.tween;
    if (label->revealing) {
        label_effect_finish(label);
        return 0;
    }
    if (!label->cut) {
        if (mode == TEXT_BOX_TYPED) {
            return 1;
        }
        if (!release) {
            message_strip_close();
            message_window_close();
        } else {
            message_strip_close_and_release();
            message_window_close_and_release();
        }
        return 1;
    }
    label->first_line += label->line_limit;
    label->page_end += label->line_limit;
    if (tween) {
        label->effect.shown = 0;
        label->revealing = 1;
        label->effect.steps = 0;
    }
    return 0;
}

void label_effect_finish(Label *label)
{
    if (label->effect.tween) {
        label->effect.steps = 0;
        label->effect.shown = LABEL_ALL_SHOWN;
        label->revealing = 0;
    }
}

void message_strip_open(int hold, Label *label)
{
    Vector box;
    if (message_strip_state == MESSAGE_CLOSED) {
        message_strip_state = MESSAGE_OPENING;
        message_strip_steps_left = MESSAGE_STRIP_STEPS;
        // only for the label->cut it clears
        label_measure(&box, label);
        message_strip_level = 0.0F;
        message_strip_scale = 1.0F;
        if (hold) {
            play_hold = PLAY_TASKS_HELD;
            menus_out++;
        }
    } else if (message_strip_state == MESSAGE_OPENING) {
        message_strip_state = MESSAGE_OPEN;
        message_strip_steps_left = 0;
        label_measure(&box, label);
        message_strip_level = 1.0F;
        message_strip_scale = 1.0F;
    }
}

void message_strip_close_and_release(void)
{
    if (message_strip_state == MESSAGE_OPEN) {
        message_strip_state = MESSAGE_CLOSING;
        message_strip_steps_left = MESSAGE_STRIP_STEPS;
        message_strip_level = 1.0F;
    } else if (message_strip_state == MESSAGE_CLOSING) {
        message_strip_state = MESSAGE_CLOSED;
        message_strip_steps_left = 0;
        message_strip_level = 0.0F;
        play_hold = PLAY_TASKS_RUNNING;
        if (menus_out > 0) {
            menus_out--;
        }
        text_box_advance_buttons = TEXT_BOX_ADVANCE_BUTTONS;
    }
}

void message_strip_close(void)
{
    if (message_strip_state == MESSAGE_OPEN) {
        message_strip_state = MESSAGE_CLOSING;
        message_strip_steps_left = MESSAGE_STRIP_STEPS;
        message_strip_level = 1.0F;
    } else if (message_strip_state == MESSAGE_CLOSING) {
        message_strip_state = MESSAGE_CLOSED;
        message_strip_steps_left = 0;
        message_strip_level = 0.0F;
    }
}

// the strip's two ends, and its middle, which is stretched between them
#define STRIP_LEFT_IMAGE 0x1f
#define STRIP_MIDDLE_IMAGE 0x20
#define STRIP_RIGHT_IMAGE 0x21
#define STRIP_LEFT_X 0x49
#define STRIP_MIDDLE_X 0x60
#define STRIP_RIGHT_X 0x273
#define STRIP_MIDDLE_SCALE_X 35.466667F
#define STRIP_Y 0x185
#define STRIP_ORDER 0x1cc

int message_strip_draw(void)
{
#ifdef NGB_ARM64
    const ngb::KeptShape shape(ngb::KeptShape::middle);
#endif
    Sprite sprite;
    float level;
    // @hack spelling: y and order copy the strip constants. the calls can name
    // STRIP_Y and STRIP_ORDER directly
    int y = STRIP_Y;
    int order = STRIP_ORDER;
    // @hack spelling: every case repeats the three sprites. one copy after the
    // switch, scaled by the level each case sets, covers them all
    switch (message_strip_state) {
    case MESSAGE_CLOSED:
        return 1;
    case MESSAGE_OPEN:
        message_strip_level = 1.0F;
        sprite_init(&sprite, STRIP_LEFT_IMAGE, STRIP_LEFT_X, y, order);
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        sprite.scale_y = message_strip_scale;
        sprite_queue(&sprite);
        sprite_init(&sprite, STRIP_RIGHT_IMAGE, STRIP_RIGHT_X, y, order);
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        sprite.scale_y = message_strip_scale;
        sprite_queue(&sprite);
        sprite_init(&sprite, STRIP_MIDDLE_IMAGE, STRIP_MIDDLE_X, y, order);
        sprite.scale_x = STRIP_MIDDLE_SCALE_X;
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        sprite.scale_y = message_strip_scale;
        sprite_queue(&sprite);
        return 1;
    case MESSAGE_OPENING:
        level = 1.0F - FLOAT_QUOTIENT((float)message_strip_steps_left,
                                      MESSAGE_STRIP_STEPS);
        message_strip_level = level;
        sprite_init(&sprite, STRIP_LEFT_IMAGE, STRIP_LEFT_X, y, order);
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        sprite.scale_y = message_strip_scale * level;
        sprite_queue(&sprite);
        sprite_init(&sprite, STRIP_RIGHT_IMAGE, STRIP_RIGHT_X, y, order);
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        sprite.scale_y = message_strip_scale * level;
        sprite_queue(&sprite);
        sprite_init(&sprite, STRIP_MIDDLE_IMAGE, STRIP_MIDDLE_X, y, order);
        sprite.scale_x = STRIP_MIDDLE_SCALE_X;
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        sprite.scale_y = message_strip_scale * level;
        sprite_queue(&sprite);
        return 1;
    case MESSAGE_CLOSING:
        level = FLOAT_QUOTIENT((float)message_strip_steps_left,
                               MESSAGE_STRIP_STEPS);
        message_strip_level = level;
        sprite_init(&sprite, STRIP_LEFT_IMAGE, STRIP_LEFT_X, y, order);
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        sprite.scale_y = message_strip_scale * level;
        sprite_queue(&sprite);
        sprite_init(&sprite, STRIP_RIGHT_IMAGE, STRIP_RIGHT_X, y, order);
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        sprite.scale_y = message_strip_scale * level;
        sprite_queue(&sprite);
        sprite_init(&sprite, STRIP_MIDDLE_IMAGE, STRIP_MIDDLE_X, y, order);
        sprite.scale_x = STRIP_MIDDLE_SCALE_X;
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        sprite.scale_y = message_strip_scale * level;
        sprite_queue(&sprite);
        return 1;
    default:
        return 1;
    }
}

void message_window_open(int hold, Label *label)
{
    if (message_window_state == MESSAGE_CLOSED) {
        message_window_state = MESSAGE_OPENING;
        message_window_steps_left = MESSAGE_WINDOW_STEPS;
        message_window_label = label;
        if (hold) {
            play_hold = PLAY_TASKS_HELD;
            menus_out++;
        }
    } else if (message_window_state == MESSAGE_OPENING) {
        message_window_state = MESSAGE_OPEN;
        message_window_steps_left = 0;
        message_window_label = label;
    }
}

void message_window_close_and_release(void)
{
    if (message_window_state == MESSAGE_OPEN) {
        message_window_state = MESSAGE_CLOSING;
        message_window_steps_left = MESSAGE_WINDOW_STEPS;
    } else if (message_window_state == MESSAGE_CLOSING) {
        message_window_state = MESSAGE_CLOSED;
        message_window_steps_left = 0;
        message_window_label = 0;
        play_hold = PLAY_TASKS_RUNNING;
        if (menus_out > 0) {
            menus_out--;
        }
        text_box_advance_buttons = TEXT_BOX_ADVANCE_BUTTONS;
    }
}

void message_window_close(void)
{
    if (message_window_state == MESSAGE_OPEN) {
        message_window_state = MESSAGE_CLOSING;
        message_window_steps_left = MESSAGE_WINDOW_STEPS;
    } else if (message_window_state == MESSAGE_CLOSING) {
        message_window_state = MESSAGE_CLOSED;
        message_window_steps_left = 0;
        message_window_label = 0;
    }
}

int message_window_step(void)
{
    if (message_window_state != MESSAGE_OPEN &&
        message_window_state != MESSAGE_CLOSED) {
        message_window_steps_left--;
    }
    if (message_window_steps_left <= 0) {
        message_window_steps_left = 0;
        switch (message_window_state) {
        case MESSAGE_OPENING:
            message_window_state = MESSAGE_OPEN;
            break;
        case MESSAGE_CLOSING:
            // @bug logic: finishing a close releases play even if opening never
            // held it. this can release another screen's hold. both
            // _and_release functions do the same
            message_window_state = MESSAGE_CLOSED;
            message_window_label = 0;
            play_hold = PLAY_TASKS_RUNNING;
            if (menus_out > 0) {
                menus_out--;
            }
            text_box_advance_buttons = TEXT_BOX_ADVANCE_BUTTONS;
            break;
        }
    }
    return 1;
}

void label_color_reset(void)
{
    Vector white = {255.0F, 255.0F, 255.0F, 255.0F};
    vector_copy(&label_color, &white);
}
