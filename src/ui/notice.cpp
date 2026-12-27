// the notice, and the watch on the player's pad

#include <math.h>
#include <stdio.h>
#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "game/boot.h"
#include "game/mode.h"
#include "input/gamepad.h"
#include "input/pad.h"
#include "math/float.h"
#include "math/vector.h"
#include "menu/request.h"
#include "movie/player.h"
#include "render/color.h"
#include "render/graphics.h"
#include "text/font.h"
#include "text/texts.h"
#include "ui/draw_list.h"
#include "ui/label.h"
#include "ui/message_box.h"
#include "ui/notice.h"
#include "ui/sprite.h"

// the order of the shade over the screen. the box lies over it at
// DRAW_INIT_ORDER, and the text and the border over that
#define SHADE_ORDER 0x1e9
#define FRONT_ORDER 0x1eb

char notice_text[NOTICE_TEXT_SIZE]; // a pad's text with its port

struct Notice pad_notice;

int pad_missing = 0;

void notice_pad_watch(void)
{
    unsigned long inserted = gamepads_inserted;
    int pad_bit = 1 << player_pads[0];
    if (gamepads_removed & pad_bit) {
        pad_missing = 1;
    } else if (inserted & pad_bit) {
        pad_missing = 0;
    }
    if (message_box_text != NOTICE_PAD_OUT) {
        int text = pad_notice.text;
        if (text != NOTICE_PAD_OUT && text != NOTICE_PAD_OUT_MENU &&
            !(gamepads_connected & pad_bit) && pad_missing) {
            notice_start(NOTICE_PAD_OUT);
            return;
        }
    }
    if ((message_box_text == NOTICE_PAD_OUT ||
         pad_notice.text == NOTICE_PAD_OUT ||
         pad_notice.text == NOTICE_PAD_OUT_MENU) &&
        (inserted & pad_bit)) {
        notice_clear();
    }
}

void notice_start(int text)
{
    pad_notice.unk_0 = 0;
    pad_notice.unk_4 = 0;
    pad_notice.text = text;
    pad_notice.unk_c = 1.0F;
    pad_notice.shown = NOTICE_SHOWN;
    pad_notice.font = FONT_OTHER;
    if (language == LANGUAGE_JAPANESE) {
        pad_notice.font = FONT_FULL_WIDTH;
    }
}

void notice_draw(void)
{
#ifdef NGB_ARM64
    const ngb::KeptShape shape(ngb::KeptShape::middle);
#endif
    Notice *notice = &pad_notice;
    if (!notice->shown || !notice->text) {
        return;
    }
    int id = notice->text;
    const char *text = text_for(id, text_language);
    if (!text) {
        return;
    }
    if (id == NOTICE_PAD_OUT || id == NOTICE_PAD_OUT_MENU) {
        if (!pad_notice_allowed() || movie_running) {
            return;
        }
        if ((menu_task_request == MENU_REQUEST_DESCRIBED_ITEM ||
             menu_task_request == MENU_REQUEST_MAP_ITEM ||
             menu_task_request == MENU_REQUEST_INVENTORY_CARDS ||
             menu_task_request == MENU_REQUEST_INVENTORY) &&
            !menu_done) {
            notice->text = NOTICE_PAD_OUT_MENU;
            text = text_for(notice->text, text_language);
        }
        sprintf(notice_text, text, player_pads[0] + 1);
        text = notice_text;
    }
    int middle_x = present_parameters.BackBufferWidth / 2;
    int middle_y = present_parameters.BackBufferHeight / 2;
    int border_x = middle_x + NOTICE_BORDER_OFFSET;
    int border_y = middle_y + NOTICE_BORDER_OFFSET;
    Vector fill = {13.0F, 29.0F, 0.0F, 204.0F};
    Vector shade = {0.0F, 0.0F, 0.0F, 128.0F};
    Label label;
    // @hack type: the middle is cast to short for the label and the box panel,
    // though int serves
    label_init(&label, text, (short)middle_x, (short)middle_y, FRONT_ORDER,
               notice->font);
    // left-align all lines and center the widest using label.place.x
    label.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
    label.line_limit = LABEL_ALL_LINES;
    Vector box;
    label_measure(&box, &label);
    if (box.z > NOTICE_TEXT_WIDTH) {
        float narrow = NOTICE_TEXT_WIDTH / box.z;
        label.scale_x *= narrow;
        // @hack redundant: label_measure overwrites the scaled width
        box.z *= label.scale_x;
    }
    label_measure(&box, &label);
    label.place.x = middle_x - float_to_int(box.z * 0.5F);
    label_draw(&label);
    // @hack spelling: the code computes the edge width and height before each
    // clamp and again inside it. computing each once after its clamp is enough
    float outer_width = box.z + NOTICE_MARGIN;
    float outer_height = box.w + NOTICE_MARGIN;
    short width = float_to_int(outer_width);
    float edges_width = width - NOTICE_CORNERS_WIDTH;
    if (width < NOTICE_WIDTH_LEAST) {
        width = NOTICE_WIDTH_LEAST;
        edges_width = NOTICE_WIDTH_LEAST - NOTICE_CORNERS_WIDTH;
    }
    short height = float_to_int(outer_height);
    float edges_height = height - NOTICE_CORNERS_HEIGHT;
    if (height < NOTICE_HEIGHT_LEAST) {
        height = NOTICE_HEIGHT_LEAST;
        edges_height = NOTICE_HEIGHT_LEAST - NOTICE_CORNERS_HEIGHT;
    }
    int half_width = float_to_int(ceil(width * 0.5F));
    int half_height = float_to_int(ceil(height * 0.5F));
    Panel panel;
    panel_init(&panel, (short)middle_x, (short)middle_y, width, height);
    panel.colors[0] = color_pack(&fill.x);
    // @hack redundant: the order panel_init gives the panel
    panel.order = DRAW_INIT_ORDER;
    panel.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    panel_queue(&panel);
    panel_init(&panel, 0, 0, present_parameters.BackBufferWidth,
               present_parameters.BackBufferHeight);
    panel.colors[0] = color_pack(&shade.x);
    panel.order = SHADE_ORDER;
    panel_queue(&panel);
    float edge_scale_x = ceilf(edges_width * 0.5F);
    float edge_scale_y = ceilf(edges_height * 0.5F);
    Sprite sprite;
    int left = border_x - half_width;
    int corner_left = left - NOTICE_CORNER_OUT_X;
    int top = border_y - half_height;
    int corner_top = top - NOTICE_CORNER_OUT_Y;
    sprite_init(&sprite, NOTICE_TOP_LEFT_IMAGE, corner_left, corner_top,
                FRONT_ORDER);
    // @hack redundant: the anchor sprite_init gives the sprite
    sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    sprite_queue(&sprite);
    sprite_init(&sprite, NOTICE_BOTTOM_LEFT_IMAGE, corner_left,
                border_y + half_height + NOTICE_CORNER_OUT_Y, FRONT_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_END);
    sprite_queue(&sprite);
    sprite_init(&sprite, NOTICE_TOP_RIGHT_IMAGE,
                border_x + half_width + NOTICE_CORNER_OUT_X, corner_top,
                FRONT_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_END, ANCHOR_START);
    sprite_queue(&sprite);
    sprite_init(&sprite, NOTICE_BOTTOM_RIGHT_IMAGE,
                border_x + half_width + NOTICE_CORNER_OUT_X,
                border_y + half_height + NOTICE_CORNER_OUT_Y, FRONT_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_END, ANCHOR_END);
    sprite_queue(&sprite);
    if (edge_scale_x > 0.0F) {
        sprite_init(&sprite, NOTICE_EDGE_ACROSS_IMAGE, border_x,
                    top - NOTICE_EDGE_OUT, FRONT_ORDER);
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_START);
        sprite.scale_x = edge_scale_x;
        sprite_queue(&sprite);
        sprite_init(&sprite, NOTICE_EDGE_ACROSS_IMAGE, border_x,
                    border_y + half_height + NOTICE_BOTTOM_EDGE_OUT,
                    FRONT_ORDER);
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_END);
        sprite.scale_x = edge_scale_x;
        sprite_queue(&sprite);
    }
    if (edge_scale_y > 0.0F) {
        sprite_init(&sprite, NOTICE_EDGE_DOWN_IMAGE, left - NOTICE_EDGE_OUT,
                    border_y, FRONT_ORDER);
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        sprite.scale_y = edge_scale_y;
        sprite_queue(&sprite);
        sprite_init(&sprite, NOTICE_EDGE_DOWN_IMAGE,
                    border_x + half_width + NOTICE_CORNER_OUT_X, border_y,
                    FRONT_ORDER);
        sprite.anchor = ANCHOR(ANCHOR_END, ANCHOR_MIDDLE);
        sprite.scale_y = edge_scale_y;
        sprite_queue(&sprite);
    }
}

int notice_frame(int frame)
{
    draw_list_states_set(0);
    notice_draw();
    draw_list_draw(0);
    draw_list_clear(0);
    return 1;
}
