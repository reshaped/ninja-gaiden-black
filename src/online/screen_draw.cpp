#include <math.h>
#include <stdio.h>
#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "game/boot.h"
#include "game/frame.h"
#include "math/angle.h"
#include "math/float.h"
#include "math/float_quotient.h"
#include "math/vector.h"
#include "menu/message_bar.h"
#include "menu/style.h"
#include "menu/tween.h"
#include "online/live.h"
#include "online/rankings.h"
#include "online/screen.h"
#include "render/color.h"
#include "render/graphics.h"
#include "render/quad.h"
#include "render/vertex.h"
#include "save/system_save.h"
#include "text/font.h"
#include "text/texts.h"
#include "ui/bank_slots.h"
#include "ui/draw_list.h"
#include "ui/label.h"
#include "ui/message_box.h"
#include "ui/notice.h"
#include "ui/sprite.h"
#include "online/screen_draw/text.inc"
#include "online/screen_draw/values.inc"

// horizontal centre of names on the users and passcode pages
#define PAGE_MIDDLE_X 360
#define USERS_NAME_WIDTH 339.0F // compress wider names horizontally
#define USERS_NAME_SCALE 1.2F
#define NAME_PANEL_WIDTH 359
#define NAME_PANEL_HEIGHT 37
// stretch the middle of the name border between two fixed caps
#define NAME_BORDER_LEFT_IMAGE 0x391
#define NAME_BORDER_MIDDLE_IMAGE 0x392
#define NAME_BORDER_MIDDLE_IMAGE_WIDTH 213.0F
#define NAME_BORDER_RIGHT_IMAGE 0x393
#define NAME_BORDER_LEFT_X 169
#define NAME_BORDER_MIDDLE_X 188
#define NAME_BORDER_MIDDLE_WIDTH 347
#define NAME_BORDER_RIGHT_X 534
// the glint on that border, and on each press of the passcode
#define GLINT_IMAGE 0xb8
#define GLINT_SCALE 0.8F
#define RANK_ROW_PITCH 26 // from one row of the ranks page to the next
#define RANKS_CAPTION_TEXT_ID 0x3a // button legend

// drawn above the panels and text in online/screen.h
#define RANKS_FRAME_ORDER 0x1d1
#define SCROLL_TRACK_ORDER 0x1d2
#define SCROLL_BORDER_ORDER 0x1d3
#define SCROLL_END_ORDER 0x1d4
#define RANKS_TOTAL_ORDER 0x1d4
#define SPINNER_DARK_ORDER 0x1d5
#define SPINNER_ORDER 0x1d9
#define NOTICE_DARK_ORDER 0x1df
#define NOTICE_PANEL_ORDER 0x1e0
#define NOTICE_FRONT_ORDER 0x1e1 // its text and its border
#define BAR_TEXT_ORDER 0x1e0

// the values of spinner_state
#define SPINNER_HIDDEN 0
#define SPINNER_ENTERING 1
#define SPINNER_SHOWN 2
#define SPINNER_LEAVING 3

int online_rankings_page_draw(OnlinePage *page);
int online_spinner_draw(void);
int online_users_page_draw(const OnlinePage *page, float alpha);
int online_passcode_page_draw(const OnlinePage *page);
int online_boards_page_draw(OnlinePage *page);
void online_board_score_draw(short x, short y, int score);
int online_ranks_page_draw(const OnlinePage *page);
void online_bar_caption_draw(const OnlineMessage *bar, float alpha);
void online_ranks_border_draw(void);
void online_ranks_scroll_draw(void);
void online_ranks_total_draw(void);
void online_ranks_caption_draw(void);

// button legends always use FONT_OTHER
int online_font = ONLINE_FONT_INITIAL;

float unread_43b6c4 = UNREAD_FLOAT_INITIAL;
int unread_43b6c8 = UNREAD_INT_INITIAL;

// fixed layout of the boards page
float board_row_width = BOARD_ROW_WIDTH_INITIAL; // between the end caps
short board_score_name_x = BOARD_WORD_X_INITIAL; // score label
// offset from the score's right edge. screen_line_set keeps the low
// 16 bits of the sum, so a negative short moves the start to the left
int board_underline_left = BOARD_UNDERLINE_LEFT_INITIAL;
int board_underline_drop = BOARD_UNDERLINE_DROP_INITIAL; // from a row's top

// the top of the ranks page's first row. nothing writes it
int ranks_first_row_y = RANKS_FIRST_ROW_Y_INITIAL;

short online_label_shift; // added to the y of the users page's last label
// 0 while the Japanese texts wait for ONLINE_KEY's bank. the users page, the
// bar's message and the notice then draw no label
int online_labels_shown;
float online_light;
unsigned short spinner_state; // a SPINNER_ value
unsigned int spinner_slide_steps; // the steps of its slide so far
unsigned short unread_8f94cc;
// board names use text_language even when the rest of the page switches
unsigned char online_text_language;
// elapsed steps drive both the pulse and rotation
unsigned int spinner_pulse_steps;
int unread_8f94ec;
int online_bar_drawn; // 1 once online_bar_draw has run
int online_page_busy; // whether the last page had ONLINE_PAGE_BUSY
int online_key_loaded; // whether ONLINE_KEY's bank is loaded
unsigned short unread_8f94fc;
unsigned short unread_8f9500;
// id is in ONLINE_TEXT_GROUP. the bar clears it when steps reaches zero
MessageBar online_bar_message;

int online_page_steps = 0;

void online_screen_reset(void)
{
    unsigned short keys[2];
    online_page_steps = 0;
    unread_8f94fc = 0;
    online_light = 1.0F;
    online_page_busy = 0;
    spinner_state = SPINNER_HIDDEN;
    spinner_pulse_steps = 0;
    spinner_slide_steps = 0;
    online_bar_drawn = 0;
    unread_8f94ec = 0;
    unread_8f94cc = 0xfff;
    unread_8f9500 = 0;
    // @hack type: language tested as a byte
    text_language = (unsigned char)language == LANGUAGE_JAPANESE ? TEXT_JAPANESE
                                                                 : TEXT_OTHER;
    menu_font = FONT_OTHER;
    if (language == LANGUAGE_JAPANESE) {
        menu_font = FONT_FULL_WIDTH;
    }
    online_font = FONT_OTHER;
    if (language == LANGUAGE_JAPANESE) {
        online_font = FONT_FULL_WIDTH;
    }
    // @hack type: language tested as a byte
    online_text_language = (unsigned char)language == LANGUAGE_JAPANESE
                               ? TEXT_JAPANESE
                               : TEXT_OTHER;
    online_bar_message.id = 0;
    online_bar_message.steps = 0;
    keys[0] = ONLINE_KEY;
    keys[1] = OPTIONS_KEY;
    key_slots_take(2, keys, KEY_SLOT_UNNAMED);
    online_labels_shown = 1;
    online_key_loaded = 1;
    online_label_shift = 0;
}

int online_page_draw(OnlinePage *page, float alpha)
{
#ifdef NGB_ARM64
    const ngb::KeptShape shape(ngb::KeptShape::middle);
#endif
    int result = 0;
    online_key_loaded = key_slot_is_loaded(ONLINE_KEY);
    online_labels_shown = 1;
    online_label_shift = 0;
    if (language == LANGUAGE_JAPANESE) {
        online_label_shift = -3;
        if (!online_key_loaded) {
            online_labels_shown = 0;
        }
    }
    online_page_steps++;
    // @hack redundant: result is 0 already in the first two cases
    switch (page->kind) {
    case ONLINE_PAGE_USERS:
        online_users_page_draw(page, alpha);
        result = 0;
        break;
    case ONLINE_PAGE_PASSCODE:
        online_passcode_page_draw(page);
        result = 0;
        break;
    case ONLINE_PAGE_BOARDS:
        result = online_rankings_page_draw(page);
        break;
    case ONLINE_PAGE_RANKS:
        result = online_rankings_page_draw(page);
        break;
    case ONLINE_PAGE_RANKS_CAPTION:
        // online_rankings_page_draw has no case for this page
        result = online_rankings_page_draw(page);
        break;
    }
    // @bug logic: changing direction mid-slide keeps spinner_slide_steps,
    // so the spinner and page brightness jump
    if (!online_page_busy && (page->flags & ONLINE_PAGE_BUSY)) {
        online_page_busy = 1;
        spinner_state = SPINNER_ENTERING;
    }
    if (online_page_busy && !(page->flags & ONLINE_PAGE_BUSY)) {
        online_page_busy = 0;
        spinner_state = SPINNER_LEAVING;
    }
    online_spinner_draw();
    if (!online_bar_drawn) {
        online_bar_message.id = 0;
        online_bar_message.steps = 0;
        online_bar_message.fade = 0.0F;
    }
    return result;
}

int online_rankings_page_draw(OnlinePage *page)
{
    switch (page->kind) {
    case ONLINE_PAGE_BOARDS:
        online_boards_page_draw(page);
        break;
    case ONLINE_PAGE_RANKS:
        online_ranks_page_draw(page);
        break;
    }
    return 0;
}

#define BAR_MESSAGE_X 90
#define BAR_MESSAGE_Y 420
#define BAR_HEIGHT 64
#define BAR_TAB_WIDTH 150
// the tab's top, from the screen's bottom and from the top of a 480-line one
#define BAR_TAB_TOP 87
#define BAR_TAB_TOP_Y (480 - BAR_TAB_TOP)
#define BAR_TAB_END_IMAGE 0x3b9 // to the right of the tab's top
#define BAR_TAB_MARK_IMAGE 0x3ba // on the tab

int online_bar_draw(const OnlineMessage *bar, float alpha)
{
#ifdef NGB_ARM64
    ngb::KeptShape shape(ngb::KeptShape::left);
#endif
    MessageBar *message = &online_bar_message;
    int counting = 0;
    online_bar_drawn = 1;
    float message_alpha = bar->text_id ? 1.0F : 0.6F;
    // a dark band edged in gold, with a tab over its left end
    Panel panel;
    Vector shade = {0.0F, 0.0F, 0.0F, alpha * 127.5F};
    Vector gold = {191.0F, 166.0F, 64.0F, alpha * 127.5F};
    int height = present_parameters.BackBufferHeight;
    panel_fill_queue(&panel, 0, height, present_parameters.BackBufferWidth,
                     BAR_HEIGHT, color_pack(&shade.x),
                     ANCHOR(ANCHOR_START, ANCHOR_END));
    panel_fill_queue(&panel, 164, height - BAR_HEIGHT, 557, 2,
                     color_pack(&gold.x), ANCHOR(ANCHOR_START, ANCHOR_END));
    panel_fill_queue(&panel, 0, height - BAR_HEIGHT, BAR_TAB_WIDTH, 20,
                     color_pack(&shade.x), ANCHOR(ANCHOR_START, ANCHOR_END));
    panel_fill_queue(&panel, 0, height - BAR_TAB_TOP, BAR_TAB_WIDTH, 2,
                     color_pack(&shade.x), ANCHOR(ANCHOR_START, ANCHOR_END));
    panel_fill_queue(&panel, 0, BAR_TAB_TOP_Y, BAR_TAB_WIDTH, 2,
                     color_pack(&gold.x), ANCHOR(ANCHOR_START, ANCHOR_START));
    Sprite sprite;
    sprite_init(&sprite, BAR_TAB_END_IMAGE, BAR_TAB_WIDTH, BAR_TAB_TOP_Y,
                ONLINE_PANEL_ORDER);
    sprite.color = (int)(alpha * 255.0F) << 24 | D3DCOLOR_ARGB(0, 191, 166, 64);
    sprite_queue(&sprite);
    sprite_init(&sprite, BAR_TAB_MARK_IMAGE, 44, 401, ONLINE_TEXT_ORDER);
    sprite.alpha = alpha * 0.5F;
    sprite_queue(&sprite);
#ifdef NGB_ARM64
    shape.about(ngb::KeptShape::right);
#endif
    online_bar_caption_draw(bar, alpha);
#ifdef NGB_ARM64
    shape.about(ngb::KeptShape::left);
#endif
    if (bar->text_id || message->id) {
        if (message->steps) {
            if (--message->steps < MESSAGE_BAR_FADE_STEPS) {
                message->fade =
                    message->steps * (1.0F / MESSAGE_BAR_FADE_STEPS);
            } else if (message->steps >=
                       MESSAGE_BAR_SHOW_STEPS - MESSAGE_BAR_FADE_STEPS) {
                // @hack type: cast elapsed steps to short before scaling
                message->fade =
                    (short)(MESSAGE_BAR_SHOW_STEPS - message->steps) *
                    (1.0F / MESSAGE_BAR_FADE_STEPS);
            }
            counting = 1;
        } else if (message->id) {
            message->steps = 0;
            message->id = 0;
        }
        if (bar->text_id && message->id != bar->text_id) {
            message->id = bar->text_id;
            message->steps = MESSAGE_BAR_SHOW_STEPS;
            message->fade = 0.0F;
        }
        const char *text = text_for(TEXT_ID(ONLINE_TEXT_GROUP, message->id),
                                    online_text_language);
        if (text) {
            Label label;
            label_init(&label, text, BAR_MESSAGE_X, BAR_MESSAGE_Y,
                       BAR_TEXT_ORDER, online_font);
            // @hack redundant: label_init gives this anchor
            label.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
            // @bug logic: the alpha leaves out message->fade, so the message
            // never fades in or out
            label.alpha = message_alpha * alpha;
            label.line_limit = 1;
            label.more = 0;
            Vector box;
            label_measure(&box, &label);
            if (box.z > MESSAGE_BAR_WIDTH_MOST) {
                float narrow = MESSAGE_BAR_WIDTH_MOST / box.z;
                label.scale_x *= narrow;
            }
            if (online_labels_shown) {
                label_draw(&label);
            }
        }
    }
    return counting;
}

int online_notice_draw(const OnlineMessage *notice)
{
#ifdef NGB_ARM64
    const ngb::KeptShape shape(ngb::KeptShape::middle);
#endif
    bool hidden = message_box_text == NOTICE_PAD_OUT ||
                  pad_notice.text == NOTICE_PAD_OUT ||
                  pad_notice.text == NOTICE_PAD_OUT_MENU ||
                  (!notice->text_id && !online_bar_message.id);
    if (hidden) {
        return 0;
    }
    int middle_x = present_parameters.BackBufferWidth / 2;
    int middle_y = present_parameters.BackBufferHeight / 2;
    int border_x = middle_x + NOTICE_BORDER_OFFSET;
    int border_y = middle_y + NOTICE_BORDER_OFFSET;
    const char *text = text_for(TEXT_ID(ONLINE_TEXT_GROUP, notice->text_id),
                                online_text_language);
    Label label;
    // @hack type: the middle cast to shorts, here and for the panel
    label_init(&label, text, (short)middle_x, (short)middle_y,
               NOTICE_FRONT_ORDER, online_font);
    label.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
    label.line_limit = LABEL_ALL_LINES;
    Vector box;
    label_measure(&box, &label);
    if (box.z > NOTICE_TEXT_WIDTH) {
        float narrow = NOTICE_TEXT_WIDTH / box.z;
        label.scale_x *= narrow;
        // @hack redundant: the measure below gives the width again
        box.z *= label.scale_x;
    }
    label_measure(&box, &label);
    // @hack redundant: half of it is middle_x
    int screen_width = present_parameters.BackBufferWidth;
    label.place.x = screen_width / 2 - float_to_int(box.z * 0.5F);
    if (online_labels_shown) {
        label_draw(&label);
    }
    float outer_width = box.z + NOTICE_MARGIN;
    float outer_height = box.w + NOTICE_MARGIN;
    // @hack spelling: the code computes each edge length before the test and
    // again inside it. one calculation after the test covers both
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
    panel.color = D3DCOLOR_ARGB(204, 13, 29, 0);
    panel.order = NOTICE_PANEL_ORDER;
    panel.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    panel_queue(&panel);
    panel_init(&panel, 0, 0, present_parameters.BackBufferWidth,
               present_parameters.BackBufferHeight);
    panel.color = 0x80000000;
    panel.order = NOTICE_DARK_ORDER;
    panel_queue(&panel);
    float edge_scale_x = ceilf(edges_width * 0.5F);
    float edge_scale_y = ceilf(edges_height * 0.5F);
    Sprite sprite;
    short left_x = border_x - half_width - NOTICE_CORNER_OUT_X;
    sprite_init(&sprite, NOTICE_TOP_LEFT_IMAGE, left_x,
                border_y - half_height - NOTICE_CORNER_OUT_Y,
                NOTICE_FRONT_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    sprite_queue(&sprite);
    sprite_init(&sprite, NOTICE_BOTTOM_LEFT_IMAGE, left_x,
                border_y + half_height + NOTICE_CORNER_OUT_Y,
                NOTICE_FRONT_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_END);
    sprite_queue(&sprite);
    short right_x = border_x + half_width + NOTICE_CORNER_OUT_X;
    sprite_init(&sprite, NOTICE_TOP_RIGHT_IMAGE, right_x,
                border_y - half_height - NOTICE_CORNER_OUT_Y,
                NOTICE_FRONT_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_END, ANCHOR_START);
    sprite_queue(&sprite);
    sprite_init(&sprite, NOTICE_BOTTOM_RIGHT_IMAGE, right_x,
                border_y + half_height + NOTICE_CORNER_OUT_Y,
                NOTICE_FRONT_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_END, ANCHOR_END);
    sprite_queue(&sprite);
    if (edge_scale_x > 0.0F) {
        sprite_init(&sprite, NOTICE_EDGE_ACROSS_IMAGE, border_x,
                    border_y - half_height - NOTICE_EDGE_OUT,
                    NOTICE_FRONT_ORDER);
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_START);
        sprite.scale_x = edge_scale_x;
        sprite_queue(&sprite);
        sprite_init(&sprite, NOTICE_EDGE_ACROSS_IMAGE, border_x,
                    border_y + half_height + NOTICE_BOTTOM_EDGE_OUT,
                    NOTICE_FRONT_ORDER);
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_END);
        sprite.scale_x = edge_scale_x;
        sprite_queue(&sprite);
    }
    if (edge_scale_y > 0.0F) {
        sprite_init(&sprite, NOTICE_EDGE_DOWN_IMAGE,
                    border_x - half_width - NOTICE_EDGE_OUT, border_y,
                    NOTICE_FRONT_ORDER);
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        sprite.scale_y = edge_scale_y;
        sprite_queue(&sprite);
        sprite_init(&sprite, NOTICE_EDGE_DOWN_IMAGE, right_x, border_y,
                    NOTICE_FRONT_ORDER);
        sprite.anchor = ANCHOR(ANCHOR_END, ANCHOR_MIDDLE);
        sprite.scale_y = edge_scale_y;
        sprite_queue(&sprite);
    }
    return 0;
}

// the spinner slides in from the upper right, and out to the lower left
#define SPINNER_SLIDE_STEPS 10
#define SPINNER_SLIDE 304.0F // how far, across and down
#define SPINNER_X 389
#define SPINNER_Y 209
#define SPINNER_IMAGE 0x3cc
#define SPINNER_TURNING_IMAGE 0x3cd // behind it
// two more below it and to its left
#define SPINNER_BELOW_IMAGE 0x3ce
#define SPINNER_PULSING_IMAGE 0x3cb
#define SPINNER_TURN (TURN_RADIANS / 240) // in a step
#define SPINNER_DARK_ALPHA 179.0F // of 255

// draw the spinner over the page, and darken what lies under it. a slide slows
// as it nears the spinner's place, and quickens as it leaves
int online_spinner_draw(void)
{
    if (spinner_state == SPINNER_HIDDEN) {
        return 0;
    }
    float pulse_level =
        pulse(spinner_pulse_steps, 128, 0, steps_per_second) * (1.0F / 255.0F);
    spinner_pulse_steps++;
    float dark;
    int x;
    int y;
    switch (spinner_state) {
    case SPINNER_SHOWN:
        dark = 1.0F;
        y = 0;
        x = 0;
        break;
    case SPINNER_ENTERING: {
        float left = spinner_slide_steps * (1.0F / SPINNER_SLIDE_STEPS);
        dark = left;
        left = 1.0F - left;
        // @hack redundant: the slide counter already limits this to [0, 1]
        if (left > 1.0F) {
            left = 1.0F;
        } else if (0.0F > left) {
            left = 0.0F;
        }
        left *= left;
        x = float_to_int(ceil(left * SPINNER_SLIDE));
        y = float_to_int(ceil(left * -SPINNER_SLIDE));
        if (spinner_slide_steps >= SPINNER_SLIDE_STEPS) {
            spinner_slide_steps = 0;
            spinner_state = SPINNER_SHOWN;
        } else {
            spinner_slide_steps++;
        }
        break;
    }
    case SPINNER_LEAVING: {
        float gone = spinner_slide_steps * (1.0F / SPINNER_SLIDE_STEPS);
        dark = 1.0F - gone;
        // @hack redundant: the slide counter already limits this to [0, 1]
        if (gone > 1.0F) {
            gone = 1.0F;
        } else if (0.0F > gone) {
            gone = 0.0F;
        }
        gone *= gone;
        x = float_to_int(ceil(gone * -SPINNER_SLIDE));
        y = float_to_int(ceil(gone * SPINNER_SLIDE));
        if (spinner_slide_steps >= SPINNER_SLIDE_STEPS) {
            spinner_pulse_steps = 0;
            spinner_slide_steps = 0;
            spinner_state = SPINNER_HIDDEN;
        } else {
            spinner_slide_steps++;
        }
        break;
    }
    }
    online_light = 1.0F - dark;
    x += SPINNER_X;
    int top = y + SPINNER_Y;
    float turn = spinner_pulse_steps * SPINNER_TURN;

    Sprite sprite;
    sprite.blend = QUAD_BLEND_ALPHA;
    sprite.image = SPINNER_IMAGE;
    sprite.x = x;
    sprite.y = top;
    sprite.order = SPINNER_ORDER;
    sprite.flip_x = SPRITE_UNFLIPPED;
    sprite.flip_y = SPRITE_UNFLIPPED;
    sprite.scale_x = 1.0F;
    sprite.scale_y = 1.0F;
    sprite.shade = 1.0F;
    sprite.angle = 0.0F;
    sprite.color = OPAQUE_WHITE;
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.alpha = 1.0F;
    sprite_queue(&sprite);
    sprite.image = SPINNER_TURNING_IMAGE;
    sprite.x = x;
    sprite.y = top;
    sprite.order = SPINNER_ORDER - 1;
    sprite.flip_x = SPRITE_UNFLIPPED;
    sprite.flip_y = SPRITE_UNFLIPPED;
    sprite.blend = QUAD_BLEND_ALPHA;
    sprite.scale_x = 1.0F;
    sprite.scale_y = 1.0F;
    sprite.shade = 1.0F;
    sprite.color = OPAQUE_WHITE;
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.alpha = 1.0F;
    sprite.angle = turn;
    sprite_queue(&sprite);
    sprite.image = SPINNER_BELOW_IMAGE;
    sprite.x = x - 45;
    sprite.y = top + 43;
    sprite.order = SPINNER_ORDER - 2;
    sprite.flip_x = SPRITE_UNFLIPPED;
    sprite.flip_y = SPRITE_UNFLIPPED;
    sprite.blend = QUAD_BLEND_ALPHA;
    sprite.scale_x = 1.0F;
    sprite.scale_y = 1.0F;
    sprite.shade = 1.0F;
    sprite.angle = 0.0F;
    sprite.color = OPAQUE_WHITE;
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.alpha = 1.0F;
    sprite_queue(&sprite);
    sprite.image = SPINNER_PULSING_IMAGE;
    sprite.x = x - 32;
    sprite.y = top + 31;
    sprite.order = SPINNER_ORDER - 3;
    sprite.flip_x = SPRITE_UNFLIPPED;
    sprite.flip_y = SPRITE_UNFLIPPED;
    sprite.blend = QUAD_BLEND_ALPHA;
    sprite.scale_x = 1.0F;
    sprite.scale_y = 1.0F;
    sprite.shade = 1.0F;
    sprite.angle = 0.0F;
    sprite.color = OPAQUE_WHITE;
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.alpha = pulse_level;
    sprite_queue(&sprite);

    Vector shade = {0.0F, 0.0F, 0.0F, dark * SPINNER_DARK_ALPHA};
    Panel panel;
    panel.color_top_right = panel.color_bottom_left = panel.color_bottom_right =
        OPAQUE_BLACK;
    panel.x = 0;
    panel.y = 0;
    panel.width = present_parameters.BackBufferWidth;
    panel.height = present_parameters.BackBufferHeight;
    panel.blend = QUAD_BLEND_ALPHA;
    panel.blended = 0;
    panel.outline = 0;
    panel.color = color_from_vector(&shade);
    panel.order = SPINNER_DARK_ORDER;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel_queue(&panel);
    return 0;
}

#define USERS_FIRST_ROW_Y 123
#define USERS_ROW_PITCH 43
// the selected row pulses. stretch the middle between two end caps
#define CURSOR_PULSE_LEFT_IMAGE 0x394
#define CURSOR_PULSE_MIDDLE_IMAGE 0x395
#define CURSOR_PULSE_MIDDLE_IMAGE_WIDTH 176.0F
#define CURSOR_PULSE_RIGHT_IMAGE 0x396
#define CURSOR_PULSE_LEFT_X 160
#define CURSOR_PULSE_MIDDLE_X 200
#define CURSOR_PULSE_RIGHT_X 523
// rotate the up arrow half a turn for the down arrow
#define USERS_ARROW_IMAGE 0x397
#define USERS_ARROW_OVERLAY_IMAGE 0x398
#define USERS_ARROW_X 359
#define USERS_ARROW_ABOVE_Y 120
#define USERS_ARROW_BELOW_Y 402
#define NEW_ACCOUNT_TEXT_ID 0x2f

// draw the users' gamertags, and the line for a new account after them
int online_users_page_draw(const OnlinePage *page, float alpha)
{
    // @hack type: the rows copied into an unsigned short
    unsigned short rows = page->rows;
    float pulse = pulse_between(online_page_steps, steps_per_second, 0, 255);
    Vector shade = {0.0F, 0.0F, 0.0F, online_light * alpha * 128.0F};
    unsigned short shown = rows > USERS_PAGE_ROWS ? USERS_PAGE_ROWS : rows;
    Sprite sprite;
    short y = USERS_FIRST_ROW_Y;
    for (unsigned int row = 0; row < shown; row++) {
        if (page->cursor - page->first == row) {
            sprite_init(&sprite, GLINT_IMAGE, 179, y + 12,
                        ONLINE_PULSE_ORDER + 1);
            sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            sprite.scale_x = sprite.scale_y = GLINT_SCALE;
            sprite.blend = QUAD_BLEND_ADD_ALPHA;
            sprite.alpha = online_light * alpha;
            sprite_queue(&sprite);
            sprite_init(&sprite, NAME_BORDER_LEFT_IMAGE, NAME_BORDER_LEFT_X,
                        y + 10, ONLINE_BORDER_ORDER);
            sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
            sprite.alpha = online_light * alpha;
            sprite_queue(&sprite);
            sprite_init(&sprite, NAME_BORDER_MIDDLE_IMAGE, NAME_BORDER_MIDDLE_X,
                        y + 10, ONLINE_BORDER_ORDER);
            sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
            sprite.scale_x =
                NAME_BORDER_MIDDLE_WIDTH / NAME_BORDER_MIDDLE_IMAGE_WIDTH;
            sprite.alpha = online_light * alpha;
            sprite_queue(&sprite);
            sprite_init(&sprite, NAME_BORDER_RIGHT_IMAGE, NAME_BORDER_RIGHT_X,
                        y + 10, ONLINE_BORDER_ORDER);
            sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
            sprite.alpha = online_light * alpha;
            sprite_queue(&sprite);
            sprite_init(&sprite, CURSOR_PULSE_LEFT_IMAGE, CURSOR_PULSE_LEFT_X,
                        y, ONLINE_PULSE_ORDER);
            sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
            sprite.alpha = online_light * pulse * alpha;
            sprite_queue(&sprite);
            sprite_init(&sprite, CURSOR_PULSE_MIDDLE_IMAGE,
                        CURSOR_PULSE_MIDDLE_X, y, ONLINE_PULSE_ORDER);
            sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
            sprite.scale_x = (CURSOR_PULSE_RIGHT_X - CURSOR_PULSE_MIDDLE_X) /
                             CURSOR_PULSE_MIDDLE_IMAGE_WIDTH;
            sprite.alpha = online_light * pulse * alpha;
            sprite_queue(&sprite);
            sprite_init(&sprite, CURSOR_PULSE_RIGHT_IMAGE, CURSOR_PULSE_RIGHT_X,
                        y, ONLINE_PULSE_ORDER);
            sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
            sprite.alpha = online_light * pulse * alpha;
            sprite_queue(&sprite);
        }
        short middle = y + 30;
        Panel panel;
        panel_fill_queue(&panel, PAGE_MIDDLE_X, middle, NAME_PANEL_WIDTH,
                         NAME_PANEL_HEIGHT, color_from_vector(&shade),
                         ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE));
        const char *text;
        Label label;
        if (page->rows - 1 != page->first + row) {
            unsigned int user = page->first + row;
            text =
                online_user_count <= user ? 0 : online_users[user].szGamertag;
            label_init(&label, text, PAGE_MIDDLE_X, middle + 4,
                       ONLINE_TEXT_ORDER, FONT_OTHER);
        } else {
            text = text_for(TEXT_ID(ONLINE_TEXT_GROUP, NEW_ACCOUNT_TEXT_ID),
                            online_text_language);
            label_init(&label, text, PAGE_MIDDLE_X, middle + 4,
                       ONLINE_TEXT_ORDER, online_font);
            label.place.y += online_label_shift;
        }
        if (text) {
            label.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            label.scale_x = label.scale_y = USERS_NAME_SCALE;
            Vector box;
            label_measure(&box, &label);
            if (box.z > USERS_NAME_WIDTH) {
                float narrow = USERS_NAME_WIDTH / box.z;
                label.scale_x *= narrow;
            }
            label.alpha = online_light * alpha;
            if (online_labels_shown) {
                label_draw(&label);
            }
        }
        y += USERS_ROW_PITCH;
    }
    if (page->rows > USERS_PAGE_ROWS) {
        if (page->first > 0) {
            sprite_init(&sprite, USERS_ARROW_IMAGE, USERS_ARROW_X,
                        USERS_ARROW_ABOVE_Y, ONLINE_PANEL_ORDER);
            sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            sprite.alpha = online_light * alpha * 0.7F;
            sprite_queue(&sprite);
            if (page->arrow_overlays & ONLINE_PAGE_UP_OVERLAY) {
                sprite_init(&sprite, USERS_ARROW_OVERLAY_IMAGE, USERS_ARROW_X,
                            USERS_ARROW_ABOVE_Y, ONLINE_TEXT_ORDER);
                sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
                sprite.alpha = online_light * alpha * 0.5F;
                sprite_queue(&sprite);
            }
        }
        // @bug logic: first can never exceed this limit. the down arrow
        // stays visible even on the last page
        if (page->first <=
            XONLINE_MAX_STORED_ONLINE_USERS + 1 - USERS_PAGE_ROWS) {
            sprite_init(&sprite, USERS_ARROW_IMAGE, USERS_ARROW_X,
                        USERS_ARROW_BELOW_Y, ONLINE_PANEL_ORDER);
            sprite.angle = HALF_TURN_RADIANS;
            sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            sprite.alpha = online_light * alpha * 0.7F;
            sprite_queue(&sprite);
            if (page->arrow_overlays & ONLINE_PAGE_DOWN_OVERLAY) {
                sprite_init(&sprite, USERS_ARROW_OVERLAY_IMAGE, USERS_ARROW_X,
                            USERS_ARROW_BELOW_Y, ONLINE_TEXT_ORDER);
                sprite.angle = HALF_TURN_RADIANS;
                sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
                sprite.alpha = online_light * alpha * 0.5F;
                sprite_queue(&sprite);
            }
        }
    }
    return 0;
}

// center x of the first passcode slot and spacing between centers
#define PASSCODE_X 263
#define PASSCODE_Y 296
#define PASSCODE_PITCH 65
// additional glint rotation per passcode slot, in radians
#define PASSCODE_GLINT_TURN (TURN_RADIANS / 18)
#define PASSCODE_ROW_IMAGE 0x38f // under the places
#define PASSCODE_END_IMAGE 0xb9 // at both ends of that row
#define PASSCODE_END_SCALE 0.3F
#define PASSCODE_NEXT_IMAGE 0x390 // pulses at the next empty place
#define PASSCODE_FILLED_IMAGE 0x38e

// draw the chosen user's gamertag, and the passcode's places under it
int online_passcode_page_draw(const OnlinePage *page)
{
    if (!page->rows) {
        return 0;
    }
    float pulse = pulse_between(online_page_steps, steps_per_second, 0, 255);
    Panel panel;
    panel_fill_queue(&panel, PAGE_MIDDLE_X, 207, NAME_PANEL_WIDTH,
                     NAME_PANEL_HEIGHT, (int)(online_light * 128.0F) << 24,
                     ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE));

    const char *name = 0;
    if (online_user_count > page->chosen) {
        name = online_users[page->chosen].szGamertag;
    }
    if (name) {
        Label label;
        label_init(&label, name, PAGE_MIDDLE_X, 211, ONLINE_TEXT_ORDER,
                   FONT_OTHER);
        label.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        label.scale_x = label.scale_y = USERS_NAME_SCALE;
        Vector box;
        label_measure(&box, &label);
        if (box.z > USERS_NAME_WIDTH) {
            float narrow = USERS_NAME_WIDTH / box.z;
            label.scale_x *= narrow;
        }
        label.alpha = online_light;
        label_draw(&label);
    }
    Sprite sprite;
    sprite_init(&sprite, NAME_BORDER_LEFT_IMAGE, NAME_BORDER_LEFT_X, 187,
                ONLINE_BORDER_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    sprite.alpha = online_light;
    sprite_queue(&sprite);
    sprite_init(&sprite, NAME_BORDER_MIDDLE_IMAGE, NAME_BORDER_MIDDLE_X, 187,
                ONLINE_BORDER_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    sprite.scale_x = NAME_BORDER_MIDDLE_WIDTH / NAME_BORDER_MIDDLE_IMAGE_WIDTH;
    sprite.alpha = online_light;
    sprite_queue(&sprite);
    sprite_init(&sprite, NAME_BORDER_RIGHT_IMAGE, NAME_BORDER_RIGHT_X, 187,
                ONLINE_BORDER_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    sprite.alpha = online_light;
    sprite_queue(&sprite);
    sprite_init(&sprite, GLINT_IMAGE, 181, 189, ONLINE_PULSE_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.scale_x = sprite.scale_y = GLINT_SCALE;
    sprite.blend = QUAD_BLEND_ADD_ALPHA;
    sprite.alpha = online_light;
    sprite_queue(&sprite);
    sprite_init(&sprite, PASSCODE_ROW_IMAGE, PAGE_MIDDLE_X, PASSCODE_Y,
                ONLINE_PANEL_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.alpha = online_light;
    sprite_queue(&sprite);
    sprite_init(&sprite, PASSCODE_END_IMAGE, 156, 266, ONLINE_TEXT_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.scale_x = sprite.scale_y = PASSCODE_END_SCALE;
    sprite.blend = QUAD_BLEND_ADD_ALPHA;
    sprite.alpha = online_light;
    sprite_queue(&sprite);
    sprite_init(&sprite, PASSCODE_END_IMAGE, 535, 307, ONLINE_TEXT_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.scale_x = sprite.scale_y = PASSCODE_END_SCALE;
    sprite.blend = QUAD_BLEND_ADD_ALPHA;
    sprite.alpha = online_light;
    sprite_queue(&sprite);

    int x = PASSCODE_X;
    for (unsigned int i = 0; i < page->cursor + 1; x += PASSCODE_PITCH, i++) {
        if (page->cursor == i && page->cursor < XONLINE_PASSCODE_LENGTH) {
            sprite_init(&sprite, PASSCODE_NEXT_IMAGE, x, PASSCODE_Y,
                        ONLINE_PULSE_ORDER);
            sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            sprite.alpha = online_light * pulse;
            sprite_queue(&sprite);
        }
        if (page->cursor > i) {
            sprite_init(&sprite, PASSCODE_FILLED_IMAGE, x, PASSCODE_Y,
                        ONLINE_TEXT_ORDER);
            sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            sprite.alpha = online_light;
            sprite_queue(&sprite);
            sprite_init(&sprite, GLINT_IMAGE, x - 18, 275, ONLINE_BORDER_ORDER);
            sprite.scale_x = sprite.scale_y = GLINT_SCALE;
            sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            sprite.angle = i * PASSCODE_GLINT_TURN;
            sprite.blend = QUAD_BLEND_ADD_ALPHA;
            sprite.alpha = online_light;
            sprite_queue(&sprite);
        }
    }
    return 0;
}

#define BOARDS_FIRST_ROW_Y 108
#define BOARDS_ROW_PITCH 40
#define BOARD_NAME_X 74 // its left
#define BOARD_NAME_WIDTH 300.0F // compress wider names horizontally
#define SCORE_NAME_TEXT_ID 0x62 // what a score is called, in text group 0
#define BOARD_CURSOR_IMAGE 0x3ab // pulses over the cursor's row
#define BOARD_CURSOR_IMAGE_WIDTH 128.0F
// a row's border. its middle is stretched to board_row_width
#define BOARD_BORDER_LEFT_IMAGE 0x399
#define BOARD_BORDER_MIDDLE_IMAGE 0x39a
#define BOARD_BORDER_MIDDLE_IMAGE_WIDTH 112.0F
#define BOARD_BORDER_RIGHT_IMAGE 0x39b
#define BOARD_MARK_IMAGE 0x3b2 // to the left of the border
#define BOARD_SCORE_RIGHT 64 // past board_row_width
// the arrows for the rows above and below those shown
#define BOARDS_ABOVE_IMAGE 0x3c9
#define BOARDS_BELOW_IMAGE 0x3ca

// draw one row per board. closed boards use CLOSED_BOARD_NAME_TEXT. an
// underline replaces the score for closed boards and boards with no score
int online_boards_page_draw(OnlinePage *page)
{
    char closed_name[] = CLOSED_BOARD_NAME_TEXT;
    page->rows = RANKING_BOARDS;
    float pulse = pulse_between(online_page_steps, steps_per_second, 0, 128);
    unsigned int left = page->rows - page->first;
    unsigned short shown = left < BOARDS_PAGE_ROWS ? left : BOARDS_PAGE_ROWS;
    short y = BOARDS_FIRST_ROW_Y;
    Sprite sprite;
    // the first row is always 0, so row doubles as the board index
    for (unsigned int row = 0; row < shown; y += BOARDS_ROW_PITCH, row++) {
        unsigned int score = system_save.board_scores[row];
        unsigned int name_id =
            TEXT_ID(ONLINE_TEXT_GROUP, page->first + row + BOARD_NAME_ID_FIRST);
        if (page->cursor - page->first == row) {
            sprite_init(&sprite, BOARD_CURSOR_IMAGE, 58, y - 8,
                        ONLINE_BORDER_ORDER);
            sprite.alpha = pulse;
            sprite.scale_x =
                (board_row_width + 28.0F) * (1.0F / BOARD_CURSOR_IMAGE_WIDTH);
            sprite_queue(&sprite);
        }
        const char *name;
        if (rankings_board_is_open(row)) {
            name = text_for(name_id, text_language);
        } else {
            name = closed_name;
        }
        if (name) {
            Label label;
            label_init(&label, name, BOARD_NAME_X, y + 10, ONLINE_TEXT_ORDER,
                       FONT_OTHER);
            // @hack redundant: label_init gives this anchor
            label.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
            Vector box;
            label_measure(&box, &label);
            if (box.z > BOARD_NAME_WIDTH) {
                label.scale_x = BOARD_NAME_WIDTH / box.z;
            }
            label_draw(&label);
        }
        sprite_init(&sprite, BOARD_BORDER_LEFT_IMAGE, 66, y,
                    ONLINE_PANEL_ORDER);
        sprite_queue(&sprite);
        sprite_init(&sprite, BOARD_BORDER_MIDDLE_IMAGE, 71, y,
                    ONLINE_PANEL_ORDER);
        sprite.scale_x =
            board_row_width * (1.0F / BOARD_BORDER_MIDDLE_IMAGE_WIDTH);
        sprite_queue(&sprite);
        sprite_init(&sprite, BOARD_BORDER_RIGHT_IMAGE,
                    (int)(board_row_width + 71.0F), y, ONLINE_PANEL_ORDER);
        sprite_queue(&sprite);
        sprite_init(&sprite, BOARD_MARK_IMAGE, 45, y, ONLINE_PANEL_ORDER - 1);
        // @hack redundant: sprite_init gives this anchor
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
        sprite_queue(&sprite);
        Label score_name;
        label_init_alpha_first(
            &score_name, text_for(SCORE_NAME_TEXT_ID, text_language),
            board_score_name_x, y + 10, ONLINE_TEXT_ORDER, FONT_OTHER);
        // @hack redundant: label_init_alpha_first gives this anchor
        score_name.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
        label_draw(&score_name);
        if (score > 0 && rankings_board_is_open(row)) {
            online_board_score_draw((int)board_row_width + BOARD_SCORE_RIGHT, y,
                                    score);
        } else {
            int score_right = (int)board_row_width + BOARD_SCORE_RIGHT;
            ScreenLine underline;
            screen_line_set(&underline, score_right + board_underline_left,
                            y + board_underline_drop, score_right,
                            y + board_underline_drop, OPAQUE_WHITE, 2);
            underline.order = ONLINE_TEXT_ORDER;
            quad_queue_line(&quad_queue, &underline);
        }
    }
    if (page->rows > shown) {
        // @hack redundant: sprite_init gives each arrow this alpha
        if (page->first > 0) {
            sprite_init(&sprite, BOARDS_ABOVE_IMAGE, 207, 84,
                        ONLINE_PANEL_ORDER);
            sprite.alpha = 1.0F;
            sprite_queue(&sprite);
        }
        if (page->rows - shown > page->first) {
            sprite_init(&sprite, BOARDS_BELOW_IMAGE, 207, 389,
                        ONLINE_PANEL_ORDER);
            sprite.alpha = 1.0F;
            sprite_queue(&sprite);
        }
    }
    return 0;
}

// draw score to end at x, in the row whose top is at y
void online_board_score_draw(short x, short y, int score)
{
    Label label;
    char text[256];
    sprintf(text, NUMBER_FORMAT_TEXT, score);
    label_init(&label, text, x, y + 10, ONLINE_TEXT_ORDER, FONT_OTHER);
    label.anchor = ANCHOR(ANCHOR_END, ANCHOR_START);
    label_draw(&label);
}

// the leaderboard's rows, or 0 until they are read
inline unsigned int ranks_total(void)
{
    unsigned int total;
    if (rankings_status == RANKINGS_STATUS_READ) {
        // @hack redundant: rankings_total is never past RANKING_ROWS_MOST
        if (rankings_total > RANKING_ROWS_MOST) {
            total = RANKING_ROWS_MOST;
        } else {
            total = rankings_total;
        }
    } else {
        total = 0;
    }
    return total;
}

// highlight the player's rank in yellow. if unranked, give the player
// the first empty row on the last page
int online_ranks_page_draw(const OnlinePage *page)
{
    unsigned int total = ranks_total();
    // @hack type: the rows copied into an unsigned short
    unsigned short rows = page->rows;
    int y = ranks_first_row_y;
    int ranked;
    // @hack type: reserve a full entry for the player's rank
    RankingEntry own;
    if (!rankings_own_ranked) {
        ranked = 0;
    } else {
        own.rank = rankings_own_rank;
        ranked = 1;
    }
    int own_drawn = 0;
    if (!page->rows) {
        return 0;
    }
    Vector yellow = {255.0F, 255.0F, 0.0F, online_light * 255.0F};
    RankingEntry first;
    rankings_row_get(&first, 0);
    unsigned short shown = rows > RANKING_PAGE_ROWS ? RANKING_PAGE_ROWS : rows;
    for (unsigned int i = 0; i < RANKING_PAGE_ROWS; i++) {
        RankingEntry entry;
        int is_own = 0;
        int got = 0;
        if (shown > page->first + i) {
            got = rankings_row_get(&entry, page->first + i);
        }
        // @bug uninitialized: empty rows have no entry.rank. a false
        // match turns label_color yellow until the reset below, but a
        // ranked player draws no label on an empty row
        if (ranked && own.rank == entry.rank) {
            is_own = 1;
            vector_copy(&label_color, &yellow);
        }
        rank_row_band_queue(y);
        if (got) {
            rank_row_draw(&entry, y);
            if (is_own) {
                rank_row_highlight_queue(y);
                own_drawn = 1;
            }
            // unreachable. rankings_row_get returns only 0 or 1
            if (got == 2) {
                rank_row_mark_queue(y);
            }
        } else if (!ranked && !own_drawn &&
                   (total <= RANKING_PAGE_ROWS ||
                    total - RANKING_PAGE_ROWS < first.rank)) {
            rank_row_highlight_queue(y);
            rank_row_own_draw(y);
            own_drawn = 1;
        }
        label_color_reset();
        y += RANK_ROW_PITCH;
    }
    online_ranks_caption_draw();
    online_ranks_total_draw();
    online_ranks_scroll_draw();
    online_ranks_border_draw();
    online_board_heading_draw(page->cursor);
    return 0;
}

#define BAR_CAPTION_RIGHT 663
#define BAR_CAPTION_BOTTOM 415
// the captions, in ONLINE_TEXT_GROUP
#define USERS_CAPTION_TEXT_ID 0x39
#define OPEN_BOARD_CAPTION_TEXT_ID 0x39
#define CLOSED_BOARD_CAPTION_TEXT_ID 0x38

// choose the button legend for this page
void online_bar_caption_draw(const OnlineMessage *bar, float alpha)
{
    const char *text;
    if (bar->caption_shown != 1) {
        return;
    }
    // @hack spelling: keep passcode and boards before users
    switch (bar->page_kind) {
    case ONLINE_PAGE_PASSCODE:
        text = PASSCODE_CAPTION_TEXT;
        break;
    case ONLINE_PAGE_BOARDS:
        if (rankings_board_is_open(bar->page_cursor - bar->page_first)) {
            text =
                text_for(TEXT_ID(ONLINE_TEXT_GROUP, OPEN_BOARD_CAPTION_TEXT_ID),
                         online_text_language);
        } else {
            text = text_for(
                TEXT_ID(ONLINE_TEXT_GROUP, CLOSED_BOARD_CAPTION_TEXT_ID),
                online_text_language);
        }
        break;
    case ONLINE_PAGE_USERS:
    case ONLINE_PAGE_USERS_CAPTION_20:
    case ONLINE_PAGE_USERS_CAPTION_21:
        text = text_for(TEXT_ID(ONLINE_TEXT_GROUP, USERS_CAPTION_TEXT_ID),
                        online_text_language);
        break;
    case ONLINE_PAGE_RANKS:
    case ONLINE_PAGE_RANKS_CAPTION:
        text = text_for(TEXT_ID(ONLINE_TEXT_GROUP, RANKS_CAPTION_TEXT_ID),
                        online_text_language);
        break;
    default:
        return;
    }
    if (!text) {
        return;
    }
    Label label;
    label_init(&label, text, BAR_CAPTION_RIGHT, BAR_CAPTION_BOTTOM,
               BAR_TEXT_ORDER, FONT_OTHER);
    // @hack redundant: label_init gives these scales
    label.scale_y = 1.0F;
    label.scale_x = 1.0F;
    label.anchor = ANCHOR(ANCHOR_END, ANCHOR_END);
    label.alpha = alpha * 0.9F;
    label_draw(&label);
}

// the pieces of the ranks page's frame, and two strips below it. those with a
// width are stretched
#define RANKS_TOP_LEFT_IMAGE 0x3c5
#define RANKS_TOP_RIGHT_IMAGE 0x3c6
#define RANKS_LEFT_TOP_IMAGE 0x3be
#define RANKS_LEFT_BOTTOM_IMAGE 0x3bf
#define RANKS_RIGHT_TOP_IMAGE 0x3c0
#define RANKS_RIGHT_BOTTOM_IMAGE 0x3c1
#define RANKS_BOTTOM_LEFT_IMAGE 0x3c2
#define RANKS_BOTTOM_MIDDLE_IMAGE 0x3c3
#define RANKS_BOTTOM_MIDDLE_IMAGE_WIDTH 211.0F
#define RANKS_BOTTOM_MIDDLE_X 345
#define RANKS_BOTTOM_RIGHT_IMAGE 0x3c4
#define RANKS_BOTTOM_RIGHT_X 664
#define RANKS_STRIP_IMAGE 0x3c8
#define RANKS_STRIP_IMAGE_WIDTH 126.0F
#define RANKS_STRIP_WIDTH 209
#define RANKS_DARK_STRIP_IMAGE 0x3c7
#define RANKS_DARK_STRIP_IMAGE_WIDTH 127.0F
#define RANKS_DARK_STRIP_WIDTH 133

void online_ranks_border_draw(void)
{
    Sprite sprite;
    sprite_init(&sprite, RANKS_TOP_LEFT_IMAGE, 54, 122, RANKS_FRAME_ORDER + 1);
    sprite_queue(&sprite);
    sprite_init(&sprite, RANKS_TOP_RIGHT_IMAGE, 565, 122,
                RANKS_FRAME_ORDER + 1);
    sprite_queue(&sprite);
    sprite_init(&sprite, RANKS_BOTTOM_LEFT_IMAGE, 53, 414, RANKS_FRAME_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, RANKS_BOTTOM_MIDDLE_IMAGE, RANKS_BOTTOM_MIDDLE_X, 414,
                RANKS_FRAME_ORDER);
    sprite.scale_x = (RANKS_BOTTOM_RIGHT_X - RANKS_BOTTOM_MIDDLE_X) /
                     RANKS_BOTTOM_MIDDLE_IMAGE_WIDTH;
    sprite_queue(&sprite);
    sprite_init(&sprite, RANKS_BOTTOM_RIGHT_IMAGE, RANKS_BOTTOM_RIGHT_X, 414,
                RANKS_FRAME_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, RANKS_LEFT_TOP_IMAGE, 53, 122, RANKS_FRAME_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, RANKS_LEFT_BOTTOM_IMAGE, 53, 378, RANKS_FRAME_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, RANKS_RIGHT_TOP_IMAGE, 649, 122, RANKS_FRAME_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, RANKS_RIGHT_BOTTOM_IMAGE, 649, 378, RANKS_FRAME_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, RANKS_STRIP_IMAGE, 87, 421, SPINNER_DARK_ORDER + 1);
    sprite.scale_x = RANKS_STRIP_WIDTH / RANKS_STRIP_IMAGE_WIDTH;
    sprite_queue(&sprite);
    sprite_init(&sprite, RANKS_DARK_STRIP_IMAGE, 53, 442,
                RANKS_FRAME_ORDER + 1);
    sprite.scale_x = RANKS_DARK_STRIP_WIDTH / RANKS_DARK_STRIP_IMAGE_WIDTH;
    sprite.color = OPAQUE_BLACK;
    sprite_queue(&sprite);
}

#define TRACK_X 63
#define TRACK_Y 151
#define TRACK_WIDTH 5
#define TRACK_HEIGHT 266
#define SCROLL_TOP_IMAGE 0x3c9
#define SCROLL_BOTTOM_IMAGE 0x3ca
// the track's border. its middle is stretched to TRACK_HEIGHT
#define TRACK_BORDER_TOP_IMAGE 0x38a
#define TRACK_BORDER_BOTTOM_IMAGE 0x38c
#define TRACK_BORDER_MIDDLE_IMAGE 0x38b
#define TRACK_BORDER_MIDDLE_IMAGE_HEIGHT 32.0F

// queue the scroll bar. its thumb covers the page's share of the leaderboard
void online_ranks_scroll_draw(void)
{
    unsigned int total = ranks_total();
    Vector black = {0.0F, 0.0F, 0.0F, online_light * 128.0F};
    RankingEntry first;
    rankings_row_get(&first, 0);
    // pixel offset of the first visible row within the full leaderboard
    int first_y;
    if (total - first.rank >= RANKING_PAGE_ROWS) {
        first_y = (first.rank - 1) * RANK_ROW_PITCH;
    } else {
        first_y = (total - RANKING_PAGE_ROWS) * RANK_ROW_PITCH;
    }
    Sprite sprite;
    sprite_init(&sprite, SCROLL_TOP_IMAGE, 54, 127, SCROLL_END_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, SCROLL_BOTTOM_IMAGE, 54, 417, SCROLL_END_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, TRACK_BORDER_TOP_IMAGE, 58, 138, SCROLL_BORDER_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, TRACK_BORDER_BOTTOM_IMAGE, 58, 414,
                SCROLL_BORDER_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, TRACK_BORDER_MIDDLE_IMAGE, 58, 154,
                SCROLL_BORDER_ORDER);
    sprite.scale_y = TRACK_HEIGHT / TRACK_BORDER_MIDDLE_IMAGE_HEIGHT;
    sprite_queue(&sprite);
    Panel panel;
    panel.color_top_right = panel.color_bottom_left = panel.color_bottom_right =
        OPAQUE_BLACK;
    panel.x = TRACK_X;
    panel.y = TRACK_Y;
    panel.width = TRACK_WIDTH;
    panel.height = TRACK_HEIGHT;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel.blend = QUAD_BLEND_ALPHA;
    panel.blended = 0;
    panel.outline = 0;
    panel.color = color_from_vector(&black);
    panel.order = SCROLL_TRACK_ORDER;
    panel_queue(&panel);
    short thumb;
    if (total > RANKING_PAGE_ROWS) {
        thumb =
            float_to_int(ceil((float)RANKING_PAGE_ROWS / total * TRACK_HEIGHT));
    } else {
        thumb = TRACK_HEIGHT;
    }
    // @bug arithmetic: a leaderboard of RANKING_PAGE_ROWS rows divides 0 by 0.
    // float_to_int makes the NaN 0x80000000, whose low 16 bits still put the
    // thumb at the track's top
    float offset = ceil((float)(TRACK_HEIGHT - thumb) /
                        (float)(total - RANKING_PAGE_ROWS) *
                        (FLOAT_QUOTIENT((float)first_y, RANK_ROW_PITCH)));
    Vector red = {255.0F, 0.0F, 0.0F, 255.0F};
    // @hack redundant: the thumb repeats the track settings. only y, height and
    // color need to change
    panel.y = float_to_int(offset) + TRACK_Y;
    panel.height = thumb;
    panel.color_top_right = panel.color_bottom_left = panel.color_bottom_right =
        OPAQUE_BLACK;
    panel.x = TRACK_X;
    panel.width = TRACK_WIDTH;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel.blend = QUAD_BLEND_ALPHA;
    panel.blended = 0;
    panel.outline = 0;
    panel.color = color_from_vector(&red);
    panel.order = SCROLL_TRACK_ORDER;
    panel_queue(&panel);
}

void online_ranks_total_draw(void)
{
    Label label;
    char text[256];
    sprintf(text, NUMBER_FORMAT_TEXT, ranks_total());
    label_init(&label, text, 290, 421, RANKS_TOTAL_ORDER, FONT_OTHER);
    label.anchor = ANCHOR(ANCHOR_END, ANCHOR_START);
    label.scale_y = 0.8F;
    label.scale_x = 0.8F;
    label_draw(&label);
}

#define RANKS_CAPTION_RIGHT 663
#define RANKS_CAPTION_BOTTOM 445
#define RANKS_CAPTION_WIDTH 335.0F // compress wider captions

void online_ranks_caption_draw(void)
{
    const char *text =
        text_for(TEXT_ID(ONLINE_TEXT_GROUP, RANKS_CAPTION_TEXT_ID),
                 online_text_language);
    if (!text) {
        return;
    }
    Label label;
    Vector box;
    label_init(&label, text, RANKS_CAPTION_RIGHT, RANKS_CAPTION_BOTTOM,
               BAR_TEXT_ORDER, FONT_OTHER);
    label.scale_y = 0.8F;
    label.scale_x = 0.8F;
    label.anchor = ANCHOR(ANCHOR_END, ANCHOR_END);
    label.alpha = 0.9F;
    label_measure(&box, &label);
    if (box.z > RANKS_CAPTION_WIDTH) {
        float narrow = RANKS_CAPTION_WIDTH / box.z;
        label.scale_x *= narrow;
    }
    label_draw(&label);
}
