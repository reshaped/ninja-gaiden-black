// the shop's screen: its backdrop, tabs, lists, item view and remarks

#include <d3d8types.h>
#include <math.h>
#include <stdio.h>
#include <xbox.h>
#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "game/boot.h"
#include "game/frame.h"
#include "game/world.h"
#include "hud/item_get.h"
#include "input/pad.h"
#include "item/inventory.h"
#include "item/level.h"
#include "item/table.h"
#include "math/angle.h"
#include "math/float.h"
#include "math/float_quotient.h"
#include "math/vector.h"
#include "menu/inventory_lists.h"
#include "menu/item_view.h"
#include "menu/list_page.h"
#include "menu/message_bar.h"
#include "menu/pages.h"
#include "menu/shop.h"
#include "menu/style.h"
#include "menu/transition.h"
#include "menu/tween.h"
#include "render/color.h"
#include "render/graphics.h"
#include "render/quad.h"
#include "save/saved_game.h"
#include "screen/tint.h"
#include "system/main.h"
#include "text/font.h"
#include "text/texts.h"
#include "ui/bank_slots.h"
#include "ui/digits.h"
#include "ui/draw_list.h"
#include "ui/label.h"
#include "ui/message_window.h"
#include "ui/sprite.h"
#include "ui/text_box.h"
#include "unit/kinds.h"
#include "menu/shop_screen/text.inc"
#include "menu/shop_screen/values.inc"

#define ROW_MOVE_STEPS 10
#define TAB_MOVE_STEPS 18
// an offscreen list sits SLIDE_LENGTH pixels left of SLIDE_START. nothing reads
// this offset
#define SLIDE_START 82
#define SLIDE_LENGTH 100.0F

// shop_bars_mode. the bars of a remark grow in height, and shrink
#define BARS_HIDDEN 0
#define BARS_RISING 1
#define BARS_UP 2
#define BARS_FALLING 3
#define BARS_MOVE_STEPS 10

int shop_font = SHOP_FONT_INITIAL;

short shop_list_settled; // nothing reads it

unsigned short shop_bars_mode;

TextBoxRequest shop_remark_request; // opened once the bars are up

unsigned char shop_remark_open; // shop_remark_request has been opened

// the timeline is an animation of four sprites, which shop_timeline_step moves.
// nothing sets shop_timeline_running, so it never plays
Sprite shop_timeline_spinner;

unsigned short shop_item_level_taken; // always 0

char shop_remark_text[1000]; // TOKENS_REMARK with its counts

Transition unread_8f8478;

int shop_timeline_steps;

Sprite shop_timeline_burst;

short shop_list; // the SHOP_LIST_ list last stepped

unsigned short shop_item_shown; // nothing reads it

unsigned short shop_tokens_at_open; // the ITEM_CLLCT held as the shop opened

Transition shop_remark_transition;

Transition shop_list_transition;

Sprite shop_timeline_landing;

int shop_timeline_image; // spinner image on the return trip

int shop_pictures_pending; // the list's pictures are still to be taken

unsigned short shop_timeline_running;

int shop_list_focused; // a tab is open. otherwise the page is dim

short shop_bars_steps; // steps left to rise or fall, down to -1

Sprite shop_timeline_backing;

int shop_timeline_ending; // nothing reads it

int shop_steps = 0; // since the reset. the marks pulse by it

// draw the rewards page, and fill shop_remark_request with request's remark.
// return 1 while item_get_state is set, and otherwise
// shop_remark_transition_step's result
int shop_remark_draw(const ShopListRequest *request);
// step the list's move, and take its pictures when they change. return 1 while
// it moves in or out
int shop_list_transition_step(Transition *transition,
                              const ShopListRequest *request);
// step and draw the remark's bars. return 0
int shop_remark_bars_draw(void);
// step the rewards page's move and its remark, which opens once the bars are
// up. return 1 while the page moves in or out or the remark shows
int shop_remark_transition_step(Transition *transition,
                                const ShopListRequest *request);
// step and draw the timeline. return 1 while it runs
int shop_timeline_draw(Transition *transition, const ShopListRequest *request);

// @hack spelling: computes pulse's phase before its slope, in place of a call
// of pulse(step, high, low, period)
static inline int pulse_phase_first(int step, int high, int low, int period)
{
    int phase = step % (period * 2);
    float rate = (float)(high - low) / period;
    int distance = phase - period;
    if (distance <= 0) {
        distance = period - phase;
    }
    float offset = (float)distance * rate;
    return (int)(((offset + low) * 10.0F + 5.0F) * 0.1F);
}

void shop_screen_reset(void)
{
    shop_steps = 0;
    shop_pictures_pending = 1;
    if (language == LANGUAGE_JAPANESE) {
        unsigned short key = ITEM_NAMES_KEY;
        if (!key_slot_is_loaded(key)) {
            key_slots_take(1, &key, 0);
        }
    }
    shop_font = menu_font;
    transition_stop_inline(&unread_8f8478);
    transition_stop_inline(&shop_list_transition);
    transition_stop_inline(&shop_remark_transition);
    item_view_reset();
    menu_band_message.id = 0;
    menu_band_message.steps = 0;
    menu_band_message.fade = 1.0F;
    shop_list_focused = 1;
    shop_tab_not_rewards = 1;
    item_picture_fade_rest();
    shop_timeline_ending = 0;
    shop_timeline_steps = 0;
    shop_item_shown = ITEM_NONE;
    shop_item_level_taken = 0;
    shop_timeline_image = 0xffff;
    shop_remark_open = 0;
    shop_remark_shown = 0;
    shop_tokens_at_open = inventory_count(ITEM_CLLCT);
    shop_bars_steps = 0;
    shop_bars_mode = BARS_HIDDEN;
    play_texts_close();
    message_windows_reset();
}

#define SHOP_BACKDROP_IMAGE 0x279
#define SHOP_BACKDROP_SIDE_IMAGE 0x27a
#define UPGRADE_BACKDROP_IMAGE 0x27b
#define UPGRADE_BACKDROP_SIDE_IMAGE 0x27c

#define SHOP_TOP_LEFT_IMAGE 0x2a2
#define SHOP_TOP_RIGHT_IMAGE 0x2a3
#define SHOP_SIDE_UPPER_IMAGE 0x2a4
#define SHOP_SIDE_LOWER_IMAGE 0x2a5

#define BACKDROP_ORDER 0x1b8
#define FRAME_ORDER 0x1d6 // over the lists

int shop_screen_step_draw(void)
{
    if (item_get_state) {
        return 1;
    }
    shop_steps++;
    Sprite sprite;
    if (shop_list != SHOP_LIST_UPGRADE) {
        sprite_init(&sprite, SHOP_BACKDROP_IMAGE, 0xd0, 0x60, BACKDROP_ORDER);
        sprite.shade = 0.6F;
        sprite_queue(&sprite);
        sprite_init(&sprite, SHOP_BACKDROP_SIDE_IMAGE, 0x2c, 0x1e0,
                    BACKDROP_ORDER);
        sprite.scale_x = sprite.scale_y = 1.28F;
        sprite.angle = QUARTER_TURN_RADIANS;
        sprite.shade = 0.6F;
        sprite_queue(&sprite);
    } else {
        sprite_init(&sprite, UPGRADE_BACKDROP_IMAGE, 0xd0, 0x60,
                    BACKDROP_ORDER);
        sprite.shade = 0.6F;
        sprite_queue(&sprite);
        sprite_init(&sprite, UPGRADE_BACKDROP_SIDE_IMAGE, 0x2c, 0x1e0,
                    BACKDROP_ORDER);
        sprite.scale_x = sprite.scale_y = 1.28F;
        sprite.angle = QUARTER_TURN_RADIANS;
        sprite.shade = 0.6F;
        sprite_queue(&sprite);
    }
    sprite_init(&sprite, SHOP_TOP_LEFT_IMAGE, 0, 0, FRAME_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, SHOP_TOP_RIGHT_IMAGE, 0x200, 0, FRAME_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, SHOP_SIDE_UPPER_IMAGE, 0, 0xb1, FRAME_ORDER);
    sprite.angle = QUARTER_TURN_RADIANS;
    sprite_queue(&sprite);
    sprite_init(&sprite, SHOP_SIDE_LOWER_IMAGE, 0, 0x1e0, FRAME_ORDER);
    sprite.angle = QUARTER_TURN_RADIANS;
    sprite_queue(&sprite);
    return 0;
}

#define TABS_LEFT_IMAGE 0x27d
#define TABS_RIGHT_IMAGE 0x27e
#define BUY_TAB_IMAGE 0x27f
#define UPGRADE_TAB_IMAGE 0x280
#define REWARDS_TAB_IMAGE 0x281
#define TAB_STRIP_LEFT_IMAGE 0x282
#define TAB_STRIP_MIDDLE_IMAGE 0x283
#define TAB_STRIP_RIGHT_IMAGE 0x284
#define TAB_MARKER_IMAGE 0x285
#define TAB_BACK_IMAGE 0x286
#define TAB_MARK_IMAGE 0x287

#define TABS_SHADE_ORDER 0x1c2
#define TAB_STRIP_ORDER 0x1ca
#define TAB_MARK_ORDER 0x1cb
#define TAB_BACK_ORDER 0x1cc
#define TAB_ORDER 0x1cd
#define TAB_MARKER_ORDER 0x1ce

int shop_tabs_draw(ShopTabsRequest *request)
{
#ifdef NGB_ARM64
    const ngb::KeptShape shape(ngb::KeptShape::middle);
#endif
    if (item_get_state) {
        return 1;
    }
    shop_list_focused = 0;
    if (request->kinds) {
        for (int i = 0; i < request->count; i++) {
            if (request->kinds[i] == SHOP_TAB_OPEN) {
                shop_list_focused = 1;
            }
        }
    }
    shop_tab_not_rewards = 1;
    if (request->mode == SHOP_REWARDS_TAB) {
        shop_tab_not_rewards = 0;
    }
    float pulse = pulse_between(shop_steps, steps_per_second, 0, 179);
    Vector black = {0.0F, 0.0F, 0.0F, 128.0F};
    Panel panel;
    panel.x = 0;
    panel.y = 0x60;
    panel.width = present_parameters.BackBufferWidth;
    panel.height = 0x64;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel.blend = QUAD_BLEND_ALPHA;
    panel.outline = 0;
    panel.color = color_from_vector(&black);
    panel.color_top_right = color_from_vector(&black);
    panel.color_bottom_left = 0;
    panel.color_bottom_right = 0;
    panel.blended = 1;
    panel.order = TABS_SHADE_ORDER;
    panel_queue(&panel);
    Sprite sprite;
    sprite_init(&sprite, TABS_LEFT_IMAGE, 0x34, 0x6b, TAB_MARKER_ORDER);
    // @hack redundant: the anchor sprite_init gives, set again on both
    sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    sprite.alpha = 0.75F;
    sprite_queue(&sprite);
    sprite_init(&sprite, TABS_RIGHT_IMAGE, 0x27c, 0x6b, TAB_MARKER_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    sprite.alpha = 0.75F;
    sprite_queue(&sprite);
    sprite_init(&sprite, TAB_BACK_IMAGE, 0x3e, 0x6c, TAB_BACK_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, TAB_BACK_IMAGE, 0x105, 0x6c, TAB_BACK_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, TAB_BACK_IMAGE, 0x1cc, 0x6c, TAB_BACK_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, BUY_TAB_IMAGE, 0x7b, 0x72, TAB_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, UPGRADE_TAB_IMAGE, 0x125, 0x72, TAB_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, REWARDS_TAB_IMAGE, 0x20a, 0x72, TAB_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, TAB_STRIP_LEFT_IMAGE, 0x41, 0x5e, TAB_STRIP_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, TAB_STRIP_MIDDLE_IMAGE, 0x46, 0x5e, TAB_STRIP_ORDER);
    sprite.scale_x = 11.153846F;
    sprite_queue(&sprite);
    sprite_init(&sprite, TAB_STRIP_RIGHT_IMAGE, 0x28a, 0x5e, TAB_STRIP_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, TAB_MARK_IMAGE, 0x71, 0x64, TAB_MARK_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, TAB_MARK_IMAGE, 0xc7, 0x64, TAB_MARK_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, TAB_MARK_IMAGE, 0x138, 0x64, TAB_MARK_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, TAB_MARK_IMAGE, 0x18e, 0x64, TAB_MARK_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, TAB_MARK_IMAGE, 0x1ff, 0x64, TAB_MARK_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, TAB_MARK_IMAGE, 0x255, 0x64, TAB_MARK_ORDER);
    sprite_queue(&sprite);
    switch (request->mode) {
    case SHOP_BUY_TAB:
        sprite.x = 0xa0;
        break;
    case SHOP_UPGRADE_TAB:
        sprite.x = 0x167;
        break;
    case SHOP_REWARDS_TAB:
        sprite.x = 0x22e;
        break;
    default:
        return 0;
    }
    sprite_init(&sprite, TAB_MARKER_IMAGE, sprite.x, 0x7c, TAB_MARKER_ORDER);
    sprite.scale_x = 1.34375F;
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.blend = QUAD_BLEND_ADD_ALPHA;
    sprite.alpha = pulse;
    sprite_queue(&sprite);
    return 0;
}

#define LIST_TOP_LEFT_IMAGE 0x288
#define LIST_TOP_MIDDLE_IMAGE 0x289
#define LIST_TOP_RIGHT_IMAGE 0x28a
#define BUY_LIST_BOTTOM_IMAGE 0x28b
#define LIST_BOTTOM_IMAGE 0x28c
#define TOTAL_LEFT_IMAGE 0x28d
#define TOTAL_RULE_IMAGE 0x28e
#define TOTAL_LABEL_IMAGE 0x28f
#define ROW_NEW_IMAGE 0x290
#define ROW_SOLD_OUT_IMAGE 0x292
#define AMOUNT_LEFT_IMAGE 0x293
#define AMOUNT_RIGHT_IMAGE 0x294
#define AMOUNT_CHANGE_IMAGE 0x295
#define LIST_BAND_IMAGE 0x296
#define LIST_LAST_BAND_IMAGE 0x297
#define MONEY_MARK_IMAGE 0x298
#define MONEY_PULSE_IMAGE 0x299
#define FOOTER_LEFT_IMAGE 0x29a
#define FOOTER_MIDDLE_IMAGE 0x29b
#define FOOTER_RIGHT_IMAGE 0x29c

#define AMOUNT_GLOW_IMAGE 0xba

#define LIST_ROWS 7 // the places for rows, all of them drawn

// the orders of the list, and of the money under it, from the back
#define LIST_LIT_ORDER 0x1cd
#define LIST_BAND_ORDER 0x1ce
#define ROW_NAME_ORDER 0x1cf
#define LIST_ORDER 0x1d0
#define LIST_MARK_ORDER 0x1d1
#define AMOUNT_CHANGE_ORDER 0x1d2
#define FOOTER_ORDER 0x1d7
#define MONEY_ORDER 0x1d8
#define MONEY_PULSE_ORDER 0x1d9

int shop_page_step_draw(const ShopListRequest *request)
{
    int shift = 0;
    int show = 1;
    if (item_get_state) {
        return 1;
    }
    // in Japanese, the names and prices fade in as ITEM_NAMES_KEY loads
    int ready = key_slot_is_loaded(ITEM_NAMES_KEY);
    float fade;
    if (language == LANGUAGE_JAPANESE) {
        fade = key_fade(ITEM_NAMES_KEY);
    } else {
        fade = 1.0F;
    }
    if (language == LANGUAGE_JAPANESE && !ready) {
        show = 0;
    }
    int result = shop_list_transition_step(&shop_list_transition, request);
    float glow = pulse_phase_first(shop_steps, 179, 0, steps_per_second) *
                 (1.0F / 255.0F);
    float shine = pulse_phase_first(shop_steps, 255, 51, steps_per_second) *
                  (1.0F / 255.0F);
    result |= shop_timeline_draw(&shop_list_transition, request);
    if (!shop_list_focused) {
        draw_list_color_scale = 0.6F;
    }
    // the buy list's total and amount take the place of its last row
    if (shop_list == SHOP_LIST_BUY) {
        shift = -1;
    }
    if (shop_list != SHOP_LIST_REWARDS) {
        Vector color;
        Sprite sprite;
        Panel panel;
        Label label;
        Vector box;
        char text[256];
        color.x = 0.0F;
        color.y = 0.0F;
        color.z = 0.0F;
        color.w = 204.0F;
        int y = 0xa0;
        sprite_init(&sprite, LIST_BAND_IMAGE, 0x46, 0xa0, LIST_BAND_ORDER);
        sprite.scale_x = 1.07421875F;
        for (int i = 0; LIST_ROWS > i; i++) {
            char flip = i % 2 ? SPRITE_UNFLIPPED : SPRITE_FLIPPED;
            sprite.y = y;
            sprite.image = LIST_BAND_IMAGE;
            if (i >= LIST_ROWS - 1) {
                sprite.image = LIST_LAST_BAND_IMAGE;
            }
            sprite.flip_y = flip;
            sprite.color = color_pack(&color.x);
            sprite_queue(&sprite);
            y += 0x20;
        }
        color.x = 0.0F;
        color.y = 25.0F;
        color.z = 50.0F;
        color.w = 153.0F;
        panel_fill_queue(&panel, 0x46, 0xa0, 0x113, 0xd5, color_pack(&color.x),
                         ANCHOR(ANCHOR_START, ANCHOR_START));
        sprite_init(&sprite, LIST_TOP_LEFT_IMAGE, 0x33, 0x9b, LIST_ORDER);
        sprite_queue(&sprite);
        sprite_init(&sprite, LIST_TOP_MIDDLE_IMAGE, 0x48, 0x9b, LIST_ORDER);
        sprite.scale_x = 10.88F;
        sprite_queue(&sprite);
        sprite_init(&sprite, LIST_TOP_RIGHT_IMAGE, 0x158, 0x9b, LIST_ORDER);
        sprite_queue(&sprite);
        if (request->kind == SHOP_LIST_BUY) {
            sprite_init(&sprite, BUY_LIST_BOTTOM_IMAGE, 0xce, 0x16f,
                        LIST_ORDER);
            sprite_queue(&sprite);
            color.x = 255.0F;
            color.y = 255.0F;
            color.z = 255.0F;
            // @hack redundant: an alpha that the 125 below replaces
            color.w = 75.0F;
            if (!shop_list_focused) {
                vector_scale(&color, &color, 0.6F);
            }
            color.w = 125.0F;
            panel.color_top_right = panel.color_bottom_left =
                panel.color_bottom_right = OPAQUE_BLACK;
            panel.x = 0x46;
            panel.y = 0x14a;
            panel.width = 0x113;
            panel.height = 0x25;
            panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
            panel.blend = QUAD_BLEND_ALPHA;
            panel.blended = 0;
            panel.outline = 0;
            panel.color = color_pack(&color.x);
            panel.order = LIST_LIT_ORDER;
            panel_queue(&panel);
            sprite_init(&sprite, TOTAL_LABEL_IMAGE, 0x4a, 0x14d, LIST_ORDER);
            sprite_queue(&sprite);
            if (request->values[request->at] > 0) {
                Vector gold = {255.0F, 192.0F, 0.0F, 255.0F};
                vector_copy(&label_color, &gold);
                sprintf(text, NUMBER_FORMAT_TEXT,
                        request->values[request->at] * request->amount);
                label_init(&label, text, 0x154, 0x159, LIST_ORDER, FONT_OTHER);
                label.anchor = ANCHOR(ANCHOR_END, ANCHOR_MIDDLE);
                label.scale_x = 0.8F;
                if (show) {
                    label_draw(&label);
                }
                label_color_reset();
            }
            sprite_init(&sprite, TOTAL_LEFT_IMAGE, 0x43, 0x147, LIST_ORDER);
            sprite_queue(&sprite);
            sprite_init(&sprite, TOTAL_RULE_IMAGE, 0x48, 0x147, LIST_ORDER);
            sprite.scale_x = 10.5F;
            sprite_queue(&sprite);
#ifdef NGB_ARM64
            const ngb::KeptShape shape(0x126);
#endif
            if (request->left[request->at] > 1) {
                sprite_init(&sprite, AMOUNT_LEFT_IMAGE, 0xff, 0x169,
                            LIST_MARK_ORDER);
                sprite_queue(&sprite);
                sprite_init(&sprite, AMOUNT_RIGHT_IMAGE, 0x144, 0x169,
                            LIST_MARK_ORDER);
                sprite_queue(&sprite);
                if (request->bits & SHOP_AMOUNT_FELL) {
                    sprite_init(&sprite, AMOUNT_CHANGE_IMAGE, 0xf6, 0x162,
                                AMOUNT_CHANGE_ORDER);
                    sprite.color = color_pack(&menu_base_color.x);
                    sprite_queue(&sprite);
                }
                if (request->bits & SHOP_AMOUNT_ROSE) {
                    sprite_init(&sprite, AMOUNT_CHANGE_IMAGE, 0x139, 0x162,
                                AMOUNT_CHANGE_ORDER);
                    sprite.flip_x = SPRITE_FLIPPED;
                    sprite.color = color_pack(&menu_base_color.x);
                    sprite_queue(&sprite);
                }
            }
            label_init(&label, TIMES_SIGN_TEXT, 0x10e, 0x175, LIST_ORDER,
                       FONT_OTHER);
            label.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
            label.scale_x = label.scale_y = 1.1F;
            label_draw(&label);
            sprintf(text, AMOUNT_FORMAT_TEXT, request->amount);
            label_init(&label, text, 0x124, 0x175, LIST_ORDER, FONT_OTHER);
            label.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
            label.scale_x = label.scale_y = 1.1F;
            label_draw(&label);
            if (shop_list_focused) {
                sprite_init(&sprite, AMOUNT_GLOW_IMAGE, 0x126, 0x175,
                            LIST_MARK_ORDER);
                sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
                sprite.scale_x = 0.625F;
                sprite.scale_y = 0.9F;
                sprite.color = color_pack(&menu_base_color.x);
                sprite.alpha = glow;
                sprite.blend = QUAD_BLEND_ADD_ALPHA;
                sprite_queue(&sprite);
            }
        } else {
            sprite_init(&sprite, LIST_BOTTOM_IMAGE, 0xce, 0x16f, LIST_ORDER);
            sprite_queue(&sprite);
        }
        color.x = 255.0F;
        color.y = 255.0F;
        color.z = 255.0F;
        color.w = 128.0F;
        Vector lit;
        vector_copy(&lit, &menu_base_color);
        lit.w = shine * 255.0F;
        y = 0xbc;
        int row = 0;
        int limit = shift + LIST_ROWS;
        panel.color_top_right = panel.color_bottom_left =
            panel.color_bottom_right = OPAQUE_BLACK;
        panel.blend = QUAD_BLEND_ALPHA;
        panel.blended = 0;
        panel.outline = 0;
        for (; row < LIST_ROWS; row++) {
            int top = y - 0xc;
            int in_slot = 0;
            int amber = 0;
            int top_level = 0;
            int held_back = 0;
            float shade = 1.0F;
            panel.x = 0x49;
            panel.y = top + 0xb;
            panel.width = 0x10d;
            panel.height = 1;
            panel.color = 0xcc000000;
            panel.order = LIST_ORDER;
            panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
            panel_queue(&panel);
            panel.x = 0x49;
            panel.y = y;
            panel.width = 0x10d;
            panel.height = 1;
            panel.color = color_pack(&color.x);
            panel.order = LIST_ORDER;
            panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
            panel_queue(&panel);
            if (row >= limit) {
                continue;
            }
            float scale;
            float name_width_most;
            if (shop_list_focused && request->at - request->first == row) {
                scale = 1.0F;
                panel.x = 0x48;
                panel.y = y;
                panel.width = 0x113;
                panel.height = 0x1c;
                panel.color = color_pack(&lit.x);
                panel.order = LIST_LIT_ORDER;
                panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_END);
                panel_queue(&panel);
                name_width_most = 200.0F;
            } else {
                scale = 0.85F;
                name_width_most = 170.0F;
            }
            if (request->flags[request->first + row] & SHOP_ROW_SOLD_OUT) {
                sprite_init(&sprite, ROW_SOLD_OUT_IMAGE, 0xcf, top,
                            LIST_MARK_ORDER);
                sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
                sprite_queue(&sprite);
                shade = 0.6F;
            }
            if (request->flags[request->first + row] & SHOP_ROW_NEW) {
                sprite_init(&sprite, ROW_NEW_IMAGE, 0x118, top,
                            LIST_MARK_ORDER);
                sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
                sprite.blend = QUAD_BLEND_ADD_ALPHA;
                sprite.scale_x = sprite.scale_y = 0.9F;
                sprite.shade = 0.8F;
                sprite_queue(&sprite);
            }
            unsigned char flags = request->flags[request->first + row];
            if (flags & SHOP_ROW_TOO_DEAR) {
                shade = 0.6F;
            }
            if ((flags & SHOP_ROW_TOP_LEVEL) ||
                request->ids[request->first + row] == ITEM_BOKUX) {
                top_level = 1;
            }
            if (request->kind == SHOP_LIST_UPGRADE &&
                item_level_held_back(request->ids[request->first + row])) {
                held_back = 1;
            }
            if (flags & SHOP_ROW_IN_SLOT_0) {
                in_slot = 1;
            }
            if (flags & SHOP_ROW_AMBER) {
                amber = 1;
            }
            if (request->rows <= row) {
                continue;
            }
            if (request->count > row) {
                const char *name =
                    text_for(request->ids[request->first + row] |
                                 ITEM_NAMES_GROUP << TEXT_GROUP_SHIFT,
                             text_language);
                if (name) {
                    // @hack type: cast y to short before subtracting 0xc to
                    // recover top
                    label_init(&label, name, 0x4a, (short)y - 0xc,
                               ROW_NAME_ORDER, shop_font);
                    label.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
                    label.scale_y = scale;
                    label.scale_x = scale;
                    if (in_slot) {
                        Vector yellow = {255.0F, 255.0F, 0.0F, 255.0F};
                        vector_copy(&label_color, &yellow);
                    } else if (amber) {
                        Vector amber_color = {255.0F, 150.0F, 0.0F, 255.0F};
                        vector_copy(&label_color, &amber_color);
                    } else if (top_level || held_back) {
                        Vector sky = {0.0F, 170.0F, 255.0F, 255.0F};
                        vector_copy(&label_color, &sky);
                        shade = 1.0F;
                    }
                    label.shade = shade;
                    label_measure(&box, &label);
                    if (box.z > name_width_most) {
                        label.scale_x = name_width_most / box.z * scale;
                    }
                    if (show) {
                        label.alpha *= fade;
                        label_draw(&label);
                    }
                    label_color_reset();
                }
                if (!held_back && request->values[request->first + row] > 0) {
                    sprintf(text, NUMBER_FORMAT_TEXT,
                            request->values[request->first + row]);
                    if (name) {
                        // @hack type: recover top as (short)y - 0xc for the
                        // label
                        label_init(&label, text, 0x154, (short)y - 0xc,
                                   LIST_ORDER, FONT_OTHER);
                        label.anchor = ANCHOR(ANCHOR_END, ANCHOR_MIDDLE);
                        label.scale_x = scale * 0.8F;
                        label.scale_y = scale;
                        label.shade = shade;
                        if (show) {
                            label.alpha *= fade;
                            label_draw(&label);
                        }
                    }
                }
            }
            y += 0x1c;
        }
        sprite_init(&sprite, FOOTER_LEFT_IMAGE, 0, 0x164, FOOTER_ORDER);
        sprite_queue(&sprite);
        sprite_init(&sprite, FOOTER_MIDDLE_IMAGE, 0x49, 0x164, FOOTER_ORDER);
        sprite.scale_x = 6.2F;
        sprite_queue(&sprite);
        sprite_init(&sprite, FOOTER_RIGHT_IMAGE, 0xc5, 0x164, FOOTER_ORDER);
        sprite_queue(&sprite);
        sprite_init(&sprite, MONEY_MARK_IMAGE, 0x55, 0x173, MONEY_ORDER);
        sprite.blend = QUAD_BLEND_ADD_ALPHA;
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.scale_x = sprite.scale_y = 0.85F;
        sprite_queue(&sprite);
        sprite_init(&sprite, DIGITS_IMAGE, 0x64, 0x16b, MONEY_ORDER);
        sprite.scale_x = sprite.scale_y = 0.6F;
        // @hack link: reads money through a local pointer rather than as
        // saved_game.money. the pointer keeps the inlined color_pack's reads of
        // menu_base_color in order
        const SavedGame *game = &saved_game;
        number_digits_queue(&sprite, game->money, 5,
                            color_pack(&menu_base_color.x), 1);
        sprite_init(&sprite, MONEY_PULSE_IMAGE, 0x55, 0x173, MONEY_PULSE_ORDER);
        sprite.blend = QUAD_BLEND_ADD_ALPHA;
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        // @hack type: cast the step count to unsigned before converting
        // it to float
        float steps = (float)(unsigned int)shop_steps;
        float wave = (sin(steps * 0.1025F) + cos(steps * 0.165F)) * 0.5F;
        sprite.scale_x = sprite.scale_y = 0.85F;
        sprite.alpha = wave * 0.4F + 0.6F;
        sprite_queue(&sprite);
    } else {
        result |= shop_remark_draw(request);
    }
    if (!shop_list_focused) {
        draw_list_color_scale = 1.0F;
    }
    return result;
}

#define SHOPKEEPER_IMAGE 0x2ad

#define SHOPKEEPER_ORDER 0x1d5
#define REMARK_TEXT_ORDER 0x1d6

#define REMARK_GROUP 3 // the texts' group
// the remark that shows shop_tokens_at_open and saved_game.reward_tokens
#define TOKENS_REMARK 3
#define REMARK_LINES 9 // the most shown at once
#define REMARK_WIDTH_MOST 420.0F // in pixels. a wider one is narrowed

int shop_remark_draw(const ShopListRequest *request)
{
    // @hack spelling: read fade before the early return instead of at
    // its first use
    float fade = key_fade(REMARK_KEY);
    if (item_get_state) {
        return 1;
    }
    int result = shop_remark_transition_step(&shop_remark_transition, request);
    shop_remark_bars_draw();
    Sprite sprite;
    sprite_init(&sprite, SHOPKEEPER_IMAGE, 0x2ad, 0x1e0, SHOPKEEPER_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_END, ANCHOR_END);
    if (!(system_state.video_flags & XC_VIDEO_FLAGS_WIDESCREEN)) {
        // @hack redundant: scale_x set to the 1 sprite_init gives it
        sprite.scale_x = 1.0F;
        sprite.scale_y = 0.8F;
    }
    sprite.alpha = shop_remark_transition.fade_other;
    sprite_queue(&sprite);
    if (language == LANGUAGE_JAPANESE) {
        text_box_fades[SHOP_BOX] = shop_remark_transition.fade_other * fade;
    }
    unsigned short id = request->text;
    const char *text =
        text_for(REMARK_GROUP << TEXT_GROUP_SHIFT | id, text_language);
    if (!text) {
        return result;
    }
    if (id == TOKENS_REMARK) {
        // @hack type: casts the reward tokens to unsigned short. sprintf could
        // take saved_game.reward_tokens directly
        sprintf(shop_remark_text, text, shop_tokens_at_open,
                (unsigned short)saved_game.reward_tokens);
        text = shop_remark_text;
    }
    text_box_advance(SHOP_BOX);
    shop_remark_request.text = text;
    shop_remark_request.font = shop_font;
    shop_remark_request.x = 0x3a;
    shop_remark_request.y = 0x9e;
    shop_remark_request.box = SHOP_BOX;
    shop_remark_request.scale_x = 1.0F;
    shop_remark_request.scale_y = 1.0F;
    shop_remark_request.alpha = 1.0F;
    shop_remark_request.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    shop_remark_request.timing = -1;
    shop_remark_request.holds = 0;
    shop_remark_request.mode = TEXT_BOX_TYPED;
    shop_remark_request.line_limit = REMARK_LINES;
    Label label;
    Vector box;
    label_init(&label, text, 0x3a, 0x9e, REMARK_TEXT_ORDER, shop_font);
    label.scale_x = shop_remark_request.scale_x;
    label.scale_y = shop_remark_request.scale_y;
    label_measure(&box, &label);
    if (box.z > REMARK_WIDTH_MOST) {
        shop_remark_request.scale_x = REMARK_WIDTH_MOST / box.z;
    }
    return result;
}

int shop_item_view_draw(ItemViewRequest *request)
{
    if (item_get_state) {
        return 1;
    }
    if (shop_list == SHOP_LIST_REWARDS) {
        request->choice = SHOP_LIST_REWARDS;
        request->item = ITEM_NONE;
    }
    request->mode = shop_list_focused ? ITEM_VIEW_LIT : ITEM_VIEW_DIMMED;
    unsigned short item = request->item;
    unsigned char level = item_level(item);
    int top_level = item_chain_top_level(item);
    if (!item_has_levels_inline(item)) {
        level = ITEM_LEVEL_NONE;
    }
    unsigned short ids[6];
    // @bug logic: shop_item_level_taken stays zero. every draw requests the
    // image again for nonzero levels and skips it entirely for level 0
    if (level != ITEM_LEVEL_NONE && top_level >= 0) {
        if (shop_item_level_taken != level) {
            ids[0] = item;
            item_slots_take(ids, CATALOG_ITEM_IMAGE, level, 1);
        }
    } else if (shop_item_level_taken != level) {
        ids[0] = item;
        item_slots_take(ids, CATALOG_ITEM_IMAGE, 0, 1);
    }
    shop_item_shown = request->item;
    if (shop_timeline_running) {
        request->transition_kind = ITEM_VIEW_PICTURE_HIDDEN;
    }
    return item_view_step_draw(request);
}

#define PICTURES_WAIT 10 // the steps before a move takes the pictures

int shop_list_transition_step(Transition *transition,
                              const ShopListRequest *request)
{
    int result = 0;
    shop_list = request->kind;
    switch (request->transition_kind) {
    case TRANSITION_ENTER:
        transition_stop(transition);
        // @hack redundant: steps set to the 0 transition_stop leaves
        transition->steps = 0;
        transition->kind = TRANSITION_ENTER;
        transition->remaining = TRANSITION_STEPS;
        // @hack redundant: the chain stores shop_list again. shop_list_settled
        // = shop_list leaves out that store
        shop_list_settled = shop_list = request->kind;
        if (request->kind != SHOP_LIST_REWARDS) {
            list_pictures_take(request->ids, request->count, request->at);
        }
        break;
    case TRANSITION_LEAVE:
        transition->kind = TRANSITION_LEAVE;
        transition->remaining = TRANSITION_STEPS;
        break;
    case SHOP_TRANSITION_ROW:
        transition->kind = SHOP_TRANSITION_ROW;
        transition->remaining = ROW_MOVE_STEPS;
        transition->wait = PICTURES_WAIT;
        break;
    case PAGE_LIST_CHANGE: // no request of the shop asks for it
        transition->kind = PAGE_LIST_CHANGE;
        transition->remaining = TAB_MOVE_STEPS * 2;
        transition->wait = PICTURES_WAIT;
        break;
    case SHOP_TRANSITION_TAB:
        transition->kind = SHOP_TRANSITION_TAB;
        transition->remaining = TAB_MOVE_STEPS;
        transition->wait = PICTURES_WAIT;
        break;
    default:
        if (shop_pictures_pending && request->ids) {
            if (language == LANGUAGE_JAPANESE) {
                item_list_key_take(*request->ids);
            }
            item_picture_fade_rest();
            list_pictures_take(request->ids, request->count, request->at);
            shop_pictures_pending = 0;
        }
        break;
    }
    transition->steps++;
    // @hack redundant: result is already zero on tab, list and row changes
    switch (transition->kind) {
    case TRANSITION_ENTER:
        transition->fade = 1.0F - TRANSITION_PROGRESS(transition);
        transition->fade_other = 1.0F - transition->fade;
        transition->offset =
            SLIDE_START - float_to_int(transition->fade * SLIDE_LENGTH);
        result = 1;
        break;
    case TRANSITION_LEAVE: {
        unsigned int elapsed = TRANSITION_STEPS - transition->remaining;
        transition->fade = TRANSITION_FRACTION(elapsed);
        transition->fade_other = 1.0F - TRANSITION_FRACTION(elapsed);
        transition->offset =
            SLIDE_START - float_to_int(transition->fade * SLIDE_LENGTH);
        result = 1;
        break;
    }
    case SHOP_TRANSITION_TAB:
        // @bug arithmetic: remaining is unsigned, so its negation wraps and
        // fade reaches about 2.4e8. nothing reads it
        transition->fade =
            (float)-transition->remaining * (1.0F / TAB_MOVE_STEPS);
        if (shop_list != SHOP_LIST_REWARDS) {
            if (transition->wait-- == 0) {
                list_pictures_take(request->ids, request->count, request->at);
            }
        }
        result = 0;
        break;
    case PAGE_LIST_CHANGE: {
        unsigned int elapsed = TAB_MOVE_STEPS * 2 - transition->remaining;
        if (elapsed < TAB_MOVE_STEPS) {
            transition->fade = elapsed * (1.0F / TAB_MOVE_STEPS);
        } else {
            transition->fade =
                (elapsed - TAB_MOVE_STEPS) * (1.0F / TAB_MOVE_STEPS);
        }
        if (shop_list != SHOP_LIST_REWARDS) {
            if (transition->wait-- == 0) {
                list_pictures_take(request->ids, request->count, request->at);
            }
        }
        result = 0;
        break;
    }
    case SHOP_TRANSITION_ROW:
        if (shop_list != SHOP_LIST_REWARDS) {
            if (transition->wait-- == 0) {
                list_pictures_take(request->ids, request->count, request->at);
            }
        }
        result = 0;
        break;
    default:
        shop_list_settled = shop_list;
        break;
    }
    if (transition->kind == 0) {
        return result;
    }
    if (transition->remaining != 0) {
        transition->remaining--;
        return result;
    }
    // nothing here starts a TRANSITION_MAP_OPEN
    if (transition->kind == TRANSITION_LEAVE ||
        transition->kind == TRANSITION_MAP_OPEN) {
        transition->kind = 0;
        transition->steps = 0;
    } else {
        transition_stop(transition);
    }
    return 0;
}

#define REMARK_BAR_END_IMAGE 0x2ae
#define REMARK_BAR_MIDDLE_IMAGE 0x2af
#define REMARK_PULSE_END_IMAGE 0x2b0
#define REMARK_PULSE_MIDDLE_IMAGE 0x2b1

#define REMARK_PULSE_ORDER 0x1d7
#define REMARK_BAR_ORDER 0x1d8

int shop_remark_bars_draw(void)
{
    float level;
    switch (shop_bars_mode) {
    case BARS_HIDDEN:
        return 0;
    case BARS_RISING:
        if (shop_bars_steps >= 0) {
            level =
                (BARS_MOVE_STEPS - shop_bars_steps) * (1.0F / BARS_MOVE_STEPS);
            if (level > 1.0F) {
                level = 1.0F;
            } else if (level < 0.01F) {
                level = 0.01F;
            }
            shop_bars_steps--;
        } else {
            shop_bars_steps = 0;
            shop_bars_mode = BARS_UP;
            level = 1.0F;
        }
        break;
    case BARS_UP:
        level = 1.0F;
        break;
    case BARS_FALLING:
        if (shop_bars_steps >= 0) {
            level = shop_bars_steps * (1.0F / BARS_MOVE_STEPS);
            if (level > 1.0F) {
                level = 1.0F;
            } else if (level < 0.01F) {
                level = 0.01F;
            }
            shop_bars_steps--;
        } else {
            shop_bars_steps = 0;
            shop_bars_mode = BARS_HIDDEN;
            return 0;
        }
        break;
    }
    // @hack redundant: the colour set to the white sprite_init gives it,
    // packed from a Vector
    Vector white = {255.0F, 255.0F, 255.0F, 255.0F};
    int period = steps_per_second;
    int phase = shop_steps % (period * 2);
    float step = -255.0F / (float)period;
    int distance = phase - period;
    int value = distance > 0 ? distance : period - phase;
    // @hack redundant: a conversion whose result is dropped
    float_to_int(level * 229.0F);
    Sprite sprite;
    sprite_init(&sprite, REMARK_BAR_END_IMAGE, 0x2e, 0x116, REMARK_BAR_ORDER);
    sprite.color = color_from_vector(&white);
    sprite.scale_y = level;
    sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
    sprite_queue(&sprite);
    sprite.image = REMARK_BAR_MIDDLE_IMAGE;
    sprite.x = 0x39;
    sprite.scale_x = 84.8F;
    sprite_queue(&sprite);
    sprite.image = REMARK_BAR_END_IMAGE;
    sprite.x = 0x1e1;
    sprite.flip_x = SPRITE_FLIPPED;
    sprite.scale_x = 1.0F;
    sprite_queue(&sprite);
    sprite_init(&sprite, REMARK_PULSE_END_IMAGE, 0x28, 0x110,
                REMARK_PULSE_ORDER);
    sprite.alpha = FLOAT_QUOTIENT(
        (float)(int)((((float)value * step + 255.0F) * 10.0F + 5.0F) * 0.1F),
        255.0F);
    sprite.color = color_from_vector(&white);
    sprite.scale_y = level;
    sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
    sprite_queue(&sprite);
    sprite.image = REMARK_PULSE_MIDDLE_IMAGE;
    sprite.x = 0x48;
    sprite.scale_x = 20.736841F;
    sprite_queue(&sprite);
    sprite.image = REMARK_PULSE_END_IMAGE;
    sprite.x = 0x1d2;
    sprite.flip_x = SPRITE_FLIPPED;
    sprite.scale_x = 1.0F;
    sprite_queue(&sprite);
    return 0;
}

int shop_remark_transition_step(Transition *transition,
                                const ShopListRequest *request)
{
    int result = 0;
    shop_list = request->kind;
    switch (request->transition_kind) {
    case TRANSITION_ENTER:
        transition_stop(transition);
        // @hack redundant: steps set to the 0 transition_stop leaves
        transition->steps = 0;
        transition->kind = TRANSITION_ENTER;
        transition->remaining = TRANSITION_STEPS;
        // @hack redundant: stores shop_list again. shop_list_settled =
        // shop_list leaves out that store
        shop_list = request->kind;
        shop_list_settled = request->kind;
        break;
    case TRANSITION_LEAVE:
        transition->kind = TRANSITION_LEAVE;
        transition->remaining = TRANSITION_STEPS;
        break;
    case SHOP_TRANSITION_ROW:
        transition->kind = SHOP_TRANSITION_ROW;
        transition->remaining = ROW_MOVE_STEPS;
        break;
    case PAGE_LIST_CHANGE: // no request of the shop asks for it
        transition->kind = PAGE_LIST_CHANGE;
        transition->remaining = TAB_MOVE_STEPS * 2;
        break;
    case SHOP_TRANSITION_TAB:
        transition->kind = SHOP_TRANSITION_TAB;
        transition->remaining = TAB_MOVE_STEPS;
        break;
    case SHOP_TRANSITION_REMARK:
        transition->kind = SHOP_TRANSITION_REMARK;
        transition->remaining = 1;
        shop_bars_steps = BARS_MOVE_STEPS;
        shop_bars_mode = BARS_RISING;
        break;
    default:
        if (shop_pictures_pending) {
            item_picture_fade_rest();
            list_pictures_take(request->ids, request->count, request->at);
            shop_pictures_pending = 0;
        }
        break;
    }
    transition->steps++;
    // @hack redundant: result is already zero on tab, list and row changes
    switch (transition->kind) {
    case TRANSITION_ENTER:
        transition->fade = 1.0F - TRANSITION_PROGRESS(transition);
        transition->fade_other = 1.0F - transition->fade;
        transition->offset =
            SLIDE_START - float_to_int(transition->fade * SLIDE_LENGTH);
        result = 1;
        break;
    case TRANSITION_LEAVE: {
        unsigned int elapsed = TRANSITION_STEPS - transition->remaining;
        transition->fade = TRANSITION_FRACTION(elapsed);
        transition->fade_other = 1.0F - TRANSITION_FRACTION(elapsed);
        transition->offset =
            SLIDE_START - float_to_int(transition->fade * SLIDE_LENGTH);
        result = 1;
        break;
    }
    case SHOP_TRANSITION_TAB:
        transition->fade =
            (TAB_MOVE_STEPS - transition->remaining) * (1.0F / TAB_MOVE_STEPS);
        transition->fade_other = transition->fade;
        result = 0;
        break;
    case PAGE_LIST_CHANGE: {
        unsigned int elapsed = TAB_MOVE_STEPS * 2 - transition->remaining;
        if (elapsed < TAB_MOVE_STEPS) {
            transition->fade = elapsed * (1.0F / TAB_MOVE_STEPS);
        } else {
            transition->fade =
                (elapsed - TAB_MOVE_STEPS) * (1.0F / TAB_MOVE_STEPS);
        }
        result = 0;
        break;
    }
    case SHOP_TRANSITION_ROW:
        result = 0;
        break;
    case SHOP_TRANSITION_REMARK:
        // remaining is held at 1 until a press ends the remark. in Japanese the
        // box also waits for REMARK_KEY
        result = 1;
        if (!shop_remark_open && shop_bars_mode == BARS_UP &&
            (language != LANGUAGE_JAPANESE || key_slot_is_loaded(REMARK_KEY))) {
            text_box_open(&shop_remark_request);
            shop_remark_open = 1;
        }
        transition->remaining = 1;
        shop_remark_shown = 1;
        transition->progress = 1.0F;
        transition->fade_other = 1.0F;
        // a press ends the remark once all its text is shown. before that it
        // shows the rest or the next lines
        if (shop_remark_open &&
            request->transition_kind != SHOP_TRANSITION_REMARK &&
            (pads[player_pads[0]].pressed & TEXT_BOX_ADVANCE_BUTTONS)) {
            if (!text_boxes[SHOP_BOX].label.cut &&
                !text_boxes[SHOP_BOX].label.revealing) {
                transition_stop(transition);
                shop_remark_open = 0;
                shop_remark_shown = 0;
                result = 0;
                shop_bars_steps = BARS_MOVE_STEPS;
                shop_bars_mode = BARS_FALLING;
            }
            text_box_advance(SHOP_BOX);
        }
        break;
    default:
        shop_list_settled = shop_list;
        break;
    }
    if (transition->kind != 0) {
        if (transition->remaining != 0) {
            transition->remaining--;
        } else if (transition->kind == TRANSITION_LEAVE ||
                   transition->kind == TRANSITION_MAP_OPEN) {
            transition->kind = 0;
            transition->steps = result = 0;
        } else {
            transition_stop(transition);
            result = 0;
        }
    }
    return result;
}

// the timeline's steps. the spinner goes off to the right, and comes back with
// shop_timeline_image. the burst grows and fades, and then fades with the
// landing and the backing
#define SPIN_OUT_STEP 20
#define SPIN_BACK_STEP 280
#define SPIN_STEPS 20
#define BURST_STEP 300
#define BURST_STEPS 40
#define LANDING_STEP 340
#define LANDING_STEPS 60
#define TIMELINE_END (LANDING_STEP + LANDING_STEPS)

// advance the timeline one step and return 0
//
// @hack link: the unused parameters keep shop_page_step_draw in place. a (void)
// signature omits them
int shop_timeline_step(Transition *transition, const ShopListRequest *request)
{
    unsigned int step = shop_timeline_steps++;
    if (shop_timeline_running == 1) {
        if (step == 1) {
            screen_tint_start(1, SCREEN_TINT_WHITE, 20, 0xa0, 0, 0);
            screen_tint_fade_to(1, 20, 0);
            screen_tints_blend_mode = BLEND_MODE_ADD_ALPHA;
        } else if (step == BURST_STEP) {
            // @hack spelling: passes the tint mode through a reference. the
            // call can name SCREEN_TINT_WHITE directly
            int mode;
            int &slot_mode = mode;
            slot_mode = SCREEN_TINT_WHITE;
            screen_tint_start(1, mode, BURST_STEPS, 0xa0, 0, 0);
            screen_tint_fade_to(1, BURST_STEPS, 0);
            screen_tints_blend_mode = BLEND_MODE_ADD_ALPHA;
        }
        if (step > SPIN_OUT_STEP && step <= SPIN_OUT_STEP + SPIN_STEPS) {
            float t = (step - SPIN_OUT_STEP) * (1.0F / SPIN_STEPS);
            float slide = ceil(t * 465.0F);
            shop_timeline_spinner.x = float_to_int(slide) + 0x1ff;
            shop_timeline_spinner.alpha = 1.0F - t;
            shop_timeline_spinner.angle = t * -TURN_RADIANS;
        } else if (step == SPIN_BACK_STEP) {
            shop_timeline_spinner.image = shop_timeline_image;
        } else if (step > SPIN_BACK_STEP &&
                   step <= SPIN_BACK_STEP + SPIN_STEPS) {
            float t = (step - SPIN_BACK_STEP) * (1.0F / SPIN_STEPS);
            float slide = ceil(t * 465.0F);
            shop_timeline_spinner.x = 0x3d0 - float_to_int(slide);
            shop_timeline_spinner.alpha = t;
            shop_timeline_spinner.angle = t * TURN_RADIANS;
        }
        if (step > BURST_STEP && step <= BURST_STEP + BURST_STEPS) {
            float t = (step - BURST_STEP) * (1.0F / BURST_STEPS);
            shop_timeline_burst.alpha = 1.0F - t;
            shop_timeline_burst.scale_y = t * 4.0F + 1.0F;
            shop_timeline_burst.scale_x = t * 4.0F + 1.0F;
        } else if (step > LANDING_STEP && step <= TIMELINE_END) {
            float t = (step - LANDING_STEP) * (1.0F / LANDING_STEPS);
            shop_timeline_burst.alpha = 1.0F - t;
            shop_timeline_burst.scale_y = 2.0F;
            shop_timeline_burst.scale_x = 2.0F;
            shop_timeline_burst.x = shop_timeline_landing.x;
            shop_timeline_burst.y = shop_timeline_landing.y;
        } else {
            shop_timeline_burst.alpha = 0.0F;
        }
        if (step > LANDING_STEP && step <= TIMELINE_END) {
            shop_timeline_landing.alpha =
                1.0F - (step - LANDING_STEP) * (1.0F / LANDING_STEPS);
        } else {
            shop_timeline_landing.alpha = 0.0F;
        }
        if (step > LANDING_STEP && step < TIMELINE_END) {
            shop_timeline_backing.alpha =
                1.0F - (step - LANDING_STEP) * (1.0F / LANDING_STEPS);
        } else if (step <= LANDING_STEP) {
            shop_timeline_backing.alpha = 1.0F;
        } else {
            shop_timeline_backing.alpha = 0.0F;
        }
        if (step >= LANDING_STEP) {
            shop_timeline_ending = 1;
        }
        if (step >= TIMELINE_END - 1) {
            shop_timeline_steps = 0;
            shop_timeline_running = 0;
            shop_timeline_ending = 0;
        }
    }
    return 0;
}

// @hack link: takes transition and request only to pass them on, though (void)
// is an option. shop_page_step_draw pushes both
int shop_timeline_draw(Transition *transition, const ShopListRequest *request)
{
    int running = 0;
    if (shop_timeline_running == 0) {
        return 0;
    }
    shop_timeline_step(transition, request);
    sprite_queue(&shop_timeline_spinner);
    sprite_queue(&shop_timeline_burst);
    sprite_queue(&shop_timeline_landing);
    sprite_queue(&shop_timeline_backing);
    if (shop_timeline_running == 1) {
        running = 1;
    }
    return running;
}
