// the message box's draw

#include <stdio.h>
#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "game/boot.h"
#include "input/pad.h"
#include "math/float.h"
#include "math/vector.h"
#include "render/color.h"
#include "render/graphics.h"
#include "text/font.h"
#include "text/texts.h"
#include "ui/draw_list.h"
#include "ui/label.h"
#include "ui/message_box.h"
#include "ui/notice.h"
#include "ui/sprite.h"

#define PANEL_ORDER 0x1cb
#define BORDER_ORDER 0x1cc
#define TEXT_ORDER 0x1cd

// the box's panel, in pixels
#define BOX_X 66
#define BOX_Y 338
#define BOX_WIDTH 594
#define BOX_HEIGHT 106
#define BORDER_LEFT_IMAGE 0x2e
#define BORDER_MIDDLE_IMAGE 0x2f
#define BORDER_RIGHT_IMAGE 0x30
#define BORDER_LEFT_X 56
#define BORDER_MIDDLE_X 72
#define BORDER_RIGHT_X 652
#define BORDER_Y 397
#define BORDER_MIDDLE_WIDTH 32.0F // the image's, before it is stretched
// vertical center of the text with and without the prompt
#define TEXT_PROMPTED_Y 380
#define TEXT_Y 390
#define TEXT_WIDTH 583.0F // a wider text is narrowed to this, in pixels
#define TEXT_LINES 3
#define PRESS_TEXT_ID 0x49
#define PRESS_X 522 // horizontal center of the prompt
#define PRESS_GAP 12 // from the text's bottom to the prompt's middle

int message_box_draw(void)
{
#ifdef NGB_ARM64
    const ngb::KeptShape shape(ngb::KeptShape::middle);
#endif
    // the panel's black, until label_measure writes the text's size here
    Vector text_box = {0.0F, 0.0F, 0.0F, 255.0F};
    Panel panel;
    Sprite sprite;
    float open;
    // @hack spelling: each case repeats the border code. the opening and
    // closing cases could share one copy after the switch
    switch (message_box_state) {
    case MESSAGE_BOX_CLOSED:
        return 1;
    case MESSAGE_BOX_OPEN: {
        panel_init(&panel, BOX_X, BOX_Y, BOX_WIDTH, BOX_HEIGHT);
        // @hack redundant: panel_init's black stored again, here and as the
        // box opens and closes
        panel.colors[0] = color_pack(&text_box.x);
        panel.order = PANEL_ORDER;
        panel_queue(&panel);
        sprite_init(&sprite, BORDER_LEFT_IMAGE, BORDER_LEFT_X, BORDER_Y,
                    BORDER_ORDER);
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        sprite_queue(&sprite);
        sprite_init(&sprite, BORDER_RIGHT_IMAGE, BORDER_RIGHT_X, BORDER_Y,
                    BORDER_ORDER);
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        sprite_queue(&sprite);
        short middle_x = BORDER_MIDDLE_X;
        sprite_init(&sprite, BORDER_MIDDLE_IMAGE, middle_x, BORDER_Y,
                    BORDER_ORDER);
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        sprite.scale_x = (BORDER_RIGHT_X - middle_x) / BORDER_MIDDLE_WIDTH;
        sprite_queue(&sprite);
        short middle = present_parameters.BackBufferWidth / 2;
        short y = message_box_asks_press ? TEXT_PROMPTED_Y : TEXT_Y;
        unsigned char read_language;
        // @hack type: the tests here and for the press prompt narrow language
        // to its low byte. neither needs the cast
        if ((unsigned char)language != LANGUAGE_JAPANESE) {
            read_language = TEXT_OTHER;
        } else {
            read_language = TEXT_JAPANESE;
        }
        const char *text = text_for(message_box_text, read_language);
        char pad_text[NOTICE_TEXT_SIZE];
        if (message_box_text == NOTICE_PAD_OUT) {
            sprintf(pad_text, text, player_pads[0] + 1);
            text = pad_text;
        }
        if (text) {
            Label label;
            if (language != LANGUAGE_JAPANESE) {
                label_init(&label, text, middle, y, TEXT_ORDER, FONT_OTHER);
            } else {
                label_init(&label, text, middle, y, TEXT_ORDER,
                           FONT_FULL_WIDTH);
            }
            label.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            label.line_limit = TEXT_LINES;
            label_measure(&text_box, &label);
            if (text_box.z > TEXT_WIDTH) {
                float narrow = TEXT_WIDTH / text_box.z;
                label.scale_x *= narrow;
            }
            label_draw(&label);
        }
        if (message_box_asks_press) {
            y += float_to_int(text_box.w * 0.5F) + PRESS_GAP;
            // @hack redundant: the language worked out again for the prompt
            unsigned char read_language;
            if ((unsigned char)language != LANGUAGE_JAPANESE) {
                read_language = TEXT_OTHER;
            } else {
                read_language = TEXT_JAPANESE;
            }
            text = text_for(PRESS_TEXT_ID, read_language);
            if (text) {
                Label label;
                label_init(&label, text, PRESS_X, y, TEXT_ORDER, FONT_OTHER);
                label.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
                label_draw(&label);
            }
        }
        return 1;
    }
    case MESSAGE_BOX_OPENING: {
        open = 1.0F - message_box_steps_left * (1.0F / MESSAGE_BOX_STEPS);
        // @hack type: (short) casts narrow the float_to_int results, here and
        // as the box closes. the panel math can keep the ints
        panel_init(&panel, BOX_X,
                   BOX_Y + BOX_HEIGHT / 2 -
                       (short)float_to_int(open * (BOX_HEIGHT / 2)),
                   BOX_WIDTH, (short)float_to_int(open * BOX_HEIGHT));
        panel.colors[0] = color_pack(&text_box.x);
        panel.order = PANEL_ORDER;
        panel_queue(&panel);
        sprite_init(&sprite, BORDER_LEFT_IMAGE, BORDER_LEFT_X, BORDER_Y,
                    BORDER_ORDER);
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        sprite.scale_y = open;
        sprite_queue(&sprite);
        sprite_init(&sprite, BORDER_RIGHT_IMAGE, BORDER_RIGHT_X, BORDER_Y,
                    BORDER_ORDER);
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        sprite.scale_y = open;
        sprite_queue(&sprite);
        short middle_x = BORDER_MIDDLE_X;
        sprite_init(&sprite, BORDER_MIDDLE_IMAGE, middle_x, BORDER_Y,
                    BORDER_ORDER);
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        sprite.scale_x = (BORDER_RIGHT_X - middle_x) / BORDER_MIDDLE_WIDTH;
        sprite.scale_y = open;
        sprite_queue(&sprite);
        break;
    }
    case MESSAGE_BOX_CLOSING: {
        open = message_box_steps_left * (1.0F / MESSAGE_BOX_STEPS);
        panel_init(&panel, BOX_X,
                   BOX_Y + BOX_HEIGHT / 2 -
                       (short)float_to_int(open * (BOX_HEIGHT / 2)),
                   BOX_WIDTH, (short)float_to_int(open * BOX_HEIGHT));
        panel.colors[0] = color_pack(&text_box.x);
        panel.order = PANEL_ORDER;
        panel_queue(&panel);
        sprite_init(&sprite, BORDER_LEFT_IMAGE, BORDER_LEFT_X, BORDER_Y,
                    BORDER_ORDER);
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        sprite.scale_y = open;
        sprite_queue(&sprite);
        sprite_init(&sprite, BORDER_RIGHT_IMAGE, BORDER_RIGHT_X, BORDER_Y,
                    BORDER_ORDER);
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        sprite.scale_y = open;
        sprite_queue(&sprite);
        short middle_x = BORDER_MIDDLE_X;
        sprite_init(&sprite, BORDER_MIDDLE_IMAGE, middle_x, BORDER_Y,
                    BORDER_ORDER);
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        sprite.scale_x = (BORDER_RIGHT_X - middle_x) / BORDER_MIDDLE_WIDTH;
        sprite.scale_y = open;
        sprite_queue(&sprite);
        break;
    }
    }
    return 1;
}
