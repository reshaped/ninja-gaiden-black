// draws the item view, the picture and the detail of the item under the cursor.
// both slide in and out together, except in the shop, and a change of item
// crossfades them

#include <xbox.h>
#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "game/boot.h"
#include "game/frame.h"
#include "item/inventory.h"
#include "item/level.h"
#include "item/table.h"
#include "math/float.h"
#include "math/vector.h"
#include "menu/inventory.h"
#include "menu/inventory_lists.h"
#include "menu/item_view.h"
#include "menu/list_page.h"
#include "menu/pages.h"
#include "menu/shop.h"
#include "menu/style.h"
#include "menu/tabs.h"
#include "menu/transition.h"
#include "menu/tween.h"
#include "render/color.h"
#include "render/quad.h"
#include "system/compiler.h"
#include "system/main.h"
#include "text/texts.h"
#include "ui/bank_slots.h"
#include "ui/digits.h"
#include "ui/draw_list.h"
#include "ui/label.h"
#include "ui/pulse.h"
#include "ui/sprite.h"
#include "unit/kinds.h"

// a new picture's fade in. some moves double the steps, and the picture is out
// of sight for the first half of those
#define PICTURE_FADE_STEPS 9

// the rules over the name and at the foot, each of two lines a pixel apart.
// they fade in from the left on the narrow panel, and keep one color across the
// wide one
#define NAME_RULE_Y 336
#define FOOT_RULE_Y 393
#define NARROW_PANEL_WIDTH 125
#define WIDE_RULE_LENGTH 353
#define ROW_ORDER 0x1bf

// the alphas of the panels and the rules, out of 255, before the detail's own.
// a rule's second line takes its _LOWER_ALPHA
#define PANEL_ALPHA 127.5F
#define RULE_ALPHA 127.5F
#define RULE_LOWER_ALPHA 51.0F
#define FOOT_RULE_ALPHA 76.5F
#define FOOT_RULE_LOWER_ALPHA 102.0F

// draw the detail of item id, slid x pixels to the right, at alpha, 0 to 1
void item_detail_draw(ItemViewRequest *request, Transition *transition,
                      unsigned short id, unsigned short x, float alpha);

static inline float fade_left_share(unsigned short length, unsigned short left)
{
    float step = 1.0F / length;
    return step * left;
}

static inline void fade_rise_set(Fade *fade, unsigned short length)
{
    fade->level = 1.0F - fade_left_share(length, fade->left);
}

unsigned short item_shown_before;

#define VIEW_MOVE_STEPS 15
#define VIEW_SLIDE 460 // how far right the view is when out, in pixels
// the steps before the view takes a new item's key and can show its picture
#define VIEW_PICTURE_WAIT 11

// advance the item transition. return 1 during entry and exit until the last
// step. item_view_step_draw can continue fading the picture after the move ends
int item_view_step(Transition *transition, ItemViewRequest *request)
{
    int result = 0;
    item_view_steps++;
    unsigned short key;
    if (request->kind == SHOP_LIST_BUY || request->kind == SHOP_LIST_UPGRADE ||
        request->kind == SHOP_LIST_REWARDS ||
        request->kind == SHOP_LIST_REMARK ||
        request->kind == SHOP_LIST_NO_PICK) {
        key = request->item;
    } else {
        // outside the shop these choices have no item picture
        switch (request->choice) {
        case INVENTORY_CHOICE_CHAPTER:
        case INVENTORY_CHOICE_TITLE:
        case SHOP_LIST_REWARDS:
        case INVENTORY_CHOICE_LEAVING_TAB:
            key = ITEM_NONE;
            break;
        default:
            key = request->item;
            break;
        }
    }
    switch (request->transition_kind) {
    case TRANSITION_ENTER:
        transition_stop(transition);
        transition->kind = TRANSITION_ENTER;
        transition->remaining = VIEW_MOVE_STEPS;
        item_shown = key;
        item_shown_before = request->item_before;
        if (request->choice != INVENTORY_CHOICE_DESCRIBED && key != ITEM_NONE) {
            item_list_key_take(key);
        } else if (request->kind == SHOP_LIST_REWARDS) {
            remark_key_take();
        }
        break;
    case TRANSITION_LEAVE:
        transition->kind = TRANSITION_LEAVE;
        transition->remaining = VIEW_MOVE_STEPS;
        break;
    case PAGE_ROW_CHANGE:
    case TRANSITION_MAP_OPEN:
    case TRANSITION_MAP_CLOSE:
        item_view_change_from_rest = transition->remaining == 0;
        transition->kind = PAGE_ROW_CHANGE;
        transition->remaining = PAGE_HALF_MOVE_STEPS;
        transition->wait = VIEW_PICTURE_WAIT;
        transition->second_fade_on = 1;
        transition->second_fade_steps = 2 * PICTURE_FADE_STEPS;
        item_shown_before = item_shown;
        item_shown = key;
        break;
    // @hack redundant: list and tab changes get separate cases, as do level-up
    // open and close. each pair could share a case
    case PAGE_LIST_CHANGE:
        item_view_change_from_rest = transition->remaining == 0;
        transition->kind = PAGE_LIST_CHANGE;
        transition->remaining = PAGE_HALF_MOVE_STEPS;
        transition->wait = VIEW_PICTURE_WAIT;
        transition->second_fade_on = 1;
        transition->second_fade_steps = PICTURE_FADE_STEPS;
        item_shown_before = item_shown;
        item_shown = key;
        break;
    case PAGE_TAB_CHANGE:
        item_view_change_from_rest = transition->remaining == 0;
        transition->kind = PAGE_TAB_CHANGE;
        transition->remaining = PAGE_HALF_MOVE_STEPS;
        transition->wait = VIEW_PICTURE_WAIT;
        transition->second_fade_on = 1;
        transition->second_fade_steps = PICTURE_FADE_STEPS;
        item_shown_before = item_shown;
        item_shown = key;
        break;
    case PAGE_LEVEL_UP_OPEN:
        item_view_change_from_rest = transition->remaining == 0;
        transition->kind = PAGE_LEVEL_UP_OPEN;
        transition->remaining = PAGE_HALF_MOVE_STEPS;
        transition->wait = VIEW_PICTURE_WAIT;
        transition->second_fade_on = 1;
        transition->second_fade_steps = 2 * PICTURE_FADE_STEPS;
        item_shown_before = item_shown;
        item_shown = key;
        break;
    case PAGE_LEVEL_UP_CLOSE:
        item_view_change_from_rest = transition->remaining == 0;
        transition->kind = PAGE_LEVEL_UP_CLOSE;
        transition->remaining = PAGE_HALF_MOVE_STEPS;
        transition->wait = VIEW_PICTURE_WAIT;
        transition->second_fade_on = 1;
        transition->second_fade_steps = 2 * PICTURE_FADE_STEPS;
        item_shown_before = item_shown;
        item_shown = key;
        break;
    default:
        // @hack redundant: item_shown tested before assignment
        if (item_shown != key) {
            item_shown = key;
        }
        break;
    }
    switch (transition->kind) {
    case TRANSITION_ENTER:
        if (!(request->kind == SHOP_LIST_BUY ||
              request->kind == SHOP_LIST_UPGRADE ||
              request->kind == SHOP_LIST_REWARDS ||
              request->kind == SHOP_LIST_REMARK ||
              request->kind == SHOP_LIST_NO_PICK)) {
            transition->offset =
                VIEW_SLIDE - (int)((VIEW_MOVE_STEPS - transition->remaining) *
                                   ((float)VIEW_SLIDE / VIEW_MOVE_STEPS));
        } else {
            transition->offset = 0;
        }
        result = 1;
        break;
    case TRANSITION_LEAVE:
        if (!(request->kind == SHOP_LIST_BUY ||
              request->kind == SHOP_LIST_UPGRADE ||
              request->kind == SHOP_LIST_REWARDS ||
              request->kind == SHOP_LIST_REMARK ||
              request->kind == SHOP_LIST_NO_PICK)) {
            transition->offset =
                (int)((VIEW_MOVE_STEPS - transition->remaining) *
                      ((float)VIEW_SLIDE / VIEW_MOVE_STEPS));
        } else {
            transition->offset = 0;
        }
        result = 1;
        break;
    case PAGE_ROW_CHANGE:
    case PAGE_LEVEL_UP_OPEN:
    case PAGE_LEVEL_UP_CLOSE:
        if (transition->wait && --transition->wait == 0) {
            if (request->choice != INVENTORY_CHOICE_DESCRIBED &&
                key != ITEM_NONE) {
                if (request->kind == SHOP_LIST_BUY ||
                    request->kind == SHOP_LIST_UPGRADE ||
                    request->kind == SHOP_LIST_REWARDS ||
                    request->kind == SHOP_LIST_REMARK ||
                    request->kind == SHOP_LIST_NO_PICK ||
                    !equip_techniques_open) {
                    item_list_key_take(item_shown);
                }
                description_key_taken = 0;
            } else if (request->kind == SHOP_LIST_REWARDS) {
                remark_key_take();
            }
        }
        transition->fade =
            transition->remaining * (1.0F / PAGE_HALF_MOVE_STEPS);
        LEVEL_CLAMP_IN_PLACE(transition->fade);
        transition->fade_other = transition->fade;
        // @hack redundant: result set to the 0 it holds, here and for a change
        // of list or tab
        result = 0;
        break;
    case PAGE_LIST_CHANGE:
    case PAGE_TAB_CHANGE:
        if (transition->wait && --transition->wait == 0) {
            if (request->choice != INVENTORY_CHOICE_DESCRIBED &&
                key != ITEM_NONE) {
                if (request->kind == SHOP_LIST_BUY ||
                    request->kind == SHOP_LIST_UPGRADE ||
                    request->kind == SHOP_LIST_REWARDS ||
                    request->kind == SHOP_LIST_REMARK ||
                    request->kind == SHOP_LIST_NO_PICK ||
                    !equip_techniques_open) {
                    item_list_key_take(item_shown);
                }
            } else if (request->kind == SHOP_LIST_REWARDS) {
                remark_key_take();
            }
        }
        transition->fade =
            transition->remaining * (1.0F / PAGE_HALF_MOVE_STEPS);
        LEVEL_CLAMP_IN_PLACE(transition->fade);
        transition->fade_other = transition->fade;
        result = 0;
        break;
    }
    if (!transition->kind) {
        return result;
    }
    if (transition->remaining) {
        transition->remaining--;
    } else if (transition->kind != TRANSITION_LEAVE) {
        short fade_left = transition->second_fade_steps;
        short fading = transition->second_fade_on;
        transition_stop(transition);
        transition->second_fade_on = fading;
        transition->second_fade_steps = fade_left;
        return 0;
    } else {
        // offset stays, and keeps the view out of sight
        transition->kind = 0;
        return 0;
    }
    return result;
}

void item_picture_fade_step(void)
{
    switch (item_picture_fade.mode) {
    case FADE_RISE:
        fade_rise_set(&item_picture_fade, item_picture_fade.length);
        break;
    case FADE_FALL:
        item_picture_fade.level =
            fade_left_share(item_picture_fade.length, item_picture_fade.left);
        break;
    case FADE_DIP: {
        unsigned short half = float_to_int(item_picture_fade.length * 0.5F);
        if (item_picture_fade.left > half) {
            item_picture_fade.level =
                (item_picture_fade.left - half) * (1.0F / half);
        } else {
            fade_rise_set(&item_picture_fade, half);
        }
        break;
    }
    }
    if (item_picture_fade.left > 0) {
        item_picture_fade.left--;
        if (item_picture_fade.left == 0) {
            // @hack redundant: left set to the 0 it holds
            item_picture_fade.left = 0;
            item_picture_fade.length = 0;
            item_picture_fade.mode = FADE_NONE;
        }
    }
}

void item_view_reset(void)
{
    transition_stop(&item_view_transition);
}

#define PICTURE_ORDER 0x1bd

int item_view_step_draw(ItemViewRequest *request)
{
    Sprite sprite;
    int result = item_view_step(&item_view_transition, request);
    item_picture_fade_step();
    if (request->choice == INVENTORY_CHOICE_CHAPTER ||
        request->choice == INVENTORY_CHOICE_TITLE) {
        return result;
    }
    if (shop_list_is(request->kind)) {
        item_detail_shown = 1;
    }
    if (request->mode != ITEM_VIEW_LIT) {
        draw_list_color_scale = PAGE_UNFOCUSED_SCALE;
    }
    float width_scale = (system_state.video_flags & XC_VIDEO_FLAGS_WIDESCREEN)
                            ? ITEM_PICTURE_WIDESCREEN_SQUEEZE
                            : 1.0F;
    // a new picture waits for its bank before it fades in
    float alpha;
    if (item_view_transition.second_fade_on != 0) {
        if (item_view_transition.wait <= 0 &&
            item_slot_is_loaded(item_shown, CATALOG_ITEM_IMAGE)) {
            alpha = 1.0F - item_view_transition.second_fade_steps *
                               (1.0F / PICTURE_FADE_STEPS);
            if (item_view_transition.second_fade_steps-- == 0) {
                item_view_transition.second_fade_on = 0;
                item_view_transition.second_fade_steps = 0;
            }
        } else {
            alpha = 0.0F;
        }
    } else {
        alpha = 1.0F;
    }
    if (alpha > 1.0F) {
        alpha = 1.0F;
    } else if (alpha < 0.0F) {
        alpha = 0.0F;
    }
    if (item_view_transition.kind == PAGE_ROW_CHANGE ||
        item_view_transition.kind == PAGE_LIST_CHANGE ||
        item_view_transition.kind == PAGE_TAB_CHANGE ||
        item_view_transition.kind == PAGE_LEVEL_UP_OPEN ||
        item_view_transition.kind == PAGE_LEVEL_UP_CLOSE) {
        int image = image_catalog_image(item_shown, CATALOG_ITEM_IMAGE, 0);
        if (image >= 0) {
            sprite_init(
                &sprite, image, item_view_transition.offset + ITEM_PICTURE_X,
                item_view_transition.drop + ITEM_PICTURE_Y, PICTURE_ORDER);
            sprite.alpha = (1.0F - item_view_transition.fade_other) *
                           item_picture_fade.level * alpha;
            Vector scale;
            scale.x = width_scale;
            scale.y = 1.0F;
            sprite.scale_x = scale.x;
            sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            sprite.scale_y = scale.y;
            sprite_queue(&sprite);
            item_detail_draw(request, &item_view_transition, item_shown,
                             item_view_transition.offset, sprite.alpha);
        }
        if (menu_tab != MENU_TAB_PAGELESS) {
            image =
                image_catalog_image(item_shown_before, CATALOG_ITEM_IMAGE, 0);
            if (image >= 0) {
                sprite_init(&sprite, image,
                            item_view_transition.offset + ITEM_PICTURE_X,
                            item_view_transition.drop + ITEM_PICTURE_Y,
                            PICTURE_ORDER);
                sprite.alpha = (1.0F - alpha) * item_picture_fade.level *
                               item_view_transition.fade_other;
                Vector scale;
                scale.x = width_scale;
                scale.y = 1.0F;
                sprite.scale_x = scale.x;
                sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
                sprite.scale_y = scale.y;
                sprite_queue(&sprite);
                item_detail_draw(request, &item_view_transition,
                                 item_shown_before, item_view_transition.offset,
                                 sprite.alpha);
            }
        }
    } else {
        int image = image_catalog_image(request->item, CATALOG_ITEM_IMAGE, 0);
        if (image >= 0) {
            sprite_init(
                &sprite, image, item_view_transition.offset + ITEM_PICTURE_X,
                item_view_transition.drop + ITEM_PICTURE_Y, PICTURE_ORDER);
            sprite.alpha = item_picture_fade.level *
                           item_view_transition.fade_other * alpha;
            Vector scale;
            scale.x = width_scale;
            scale.y = 1.0F;
            sprite.scale_x = scale.x;
            sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            sprite.scale_y = scale.y;
            if (request->transition_kind != ITEM_VIEW_PICTURE_HIDDEN) {
                sprite_queue(&sprite);
            }
            if (item_detail_shown) {
                item_detail_draw(request, &item_view_transition, request->item,
                                 item_view_transition.offset, sprite.alpha);
            }
        }
    }
    if (request->mode != ITEM_VIEW_LIT) {
        draw_list_color_scale = 1.0F;
    }
    return result;
}

// return the count the shop shows for item id, which the player doesn't hold.
// it is 1 if id is the first of a line and the player holds a later one, and
// otherwise count. pass 0 for held and count
//
// @hack spelling: __forceinline and a reference for held instead of inline and
// a local. ITEM_NINPO_00 is tested last instead of beside ITEM_KAEN_2
static __forceinline int line_count_shown(unsigned short id, int &held,
                                          int count)
{
    bool second = false;
    if (id == ITEM_KAEN_1) {
        if (inventory_count(ITEM_KAEN_2)) {
            held = 1;
        } else {
            second = true;
        }
    } else if (id == ITEM_HYOGA_1) {
        if (inventory_count(ITEM_HYOGA_2) || inventory_count(ITEM_HYOGA_3)) {
            held = 1;
        }
    } else if (id == ITEM_SPARK_1) {
        if (inventory_count(ITEM_SPARK_2) || inventory_count(ITEM_SPARK_3)) {
            held = 1;
        }
    } else if (id == ITEM_BOKU) {
        if (inventory_count(ITEM_BOKUX)) {
            held = 1;
        }
    } else {
        return count;
    }
    if (second && inventory_count(ITEM_NINPO_00)) {
        held = 1;
    }
    return held;
}

// queue the narrow panel's foot rule and leave the rule's alphas in black.w
// and white.w
//
// @hack spelling: forced inline and given x + NARROW_PANEL_LEFT, though a call
// with narrow_left is enough. sets fields separately, though screen_line_set
// then color_end, blended and order is enough
static __forceinline void narrow_panel_foot_queue(ScreenLine &line, short left,
                                                  Vector &black, Vector &white,
                                                  float alpha)
{
    black.w = alpha * FOOT_RULE_ALPHA;
    line.x0 = left;
    line.y0 = FOOT_RULE_Y;
    line.x1 = left + NARROW_PANEL_WIDTH;
    line.y1 = FOOT_RULE_Y;
    line.blend = QUAD_BLEND_ALPHA;
    line.width = 1;
    line.color = 0;
    line.color_end = color_pack(&black.x);
    line.blended = 1;
    line.order = ROW_ORDER;
    quad_queue_line(&quad_queue, &line);
    white.w = alpha * FOOT_RULE_LOWER_ALPHA;
    line.x0 = left;
    line.y0 = FOOT_RULE_Y + 1;
    line.x1 = left + NARROW_PANEL_WIDTH;
    line.y1 = FOOT_RULE_Y + 1;
    line.blend = QUAD_BLEND_ALPHA;
    line.width = 1;
    line.color = 0xffffff;
    line.color_end = color_pack(&white.x);
    line.blended = 1;
    line.order = ROW_ORDER;
    quad_queue_line(&quad_queue, &line);
}

// queue the wide panel's name rule. upper is its first line's alpha, of 255
static __forceinline void wide_panel_rule_queue(ScreenLine &line, short left,
                                                float upper, float alpha)
{
    int color = ((int)upper << 24) | 0xffffff;
    screen_line_set_across(&line, left, NAME_RULE_Y, left + WIDE_RULE_LENGTH,
                           color);
    line.order = ROW_ORDER;
    quad_queue_line(&quad_queue, &line);
    color = ((int)(alpha * RULE_LOWER_ALPHA) << 24) | 0xffffff;
    screen_line_set_across(&line, left, NAME_RULE_Y + 1,
                           left + WIDE_RULE_LENGTH, color);
    line.order = ROW_ORDER;
    quad_queue_line(&quad_queue, &line);
}

// the panels' places at rest, in pixels
#define NARROW_PANEL_LEFT 242
#define WIDE_PANEL_LEFT 367
#define WIDE_PANEL_WIDTH 522
#define PANEL_TOP 260
#define PANEL_HEIGHT 134
#define PANEL_ORDER 0x1bc
// the images of the inventory's detail, and of the shop's
#define ROW_START_IMAGE 0x1da
#define LEVELS_IMAGE 0x1de
#define UNLIT_IMAGE 0x1dd
#define FULL_IMAGE 0x1f2
#define SHOP_ROW_START_IMAGE 0x2a8
#define SHOP_LEVELS_IMAGE 0x2ac
#define SHOP_LIT_IMAGE 0x2aa
#define SHOP_UNLIT_IMAGE 0x2ab
#define SHOP_FULL_IMAGE 0x2b3
#define COUNT_DIGITS_IMAGE 0x1e0 // number_digits_queue sets each digit's
#define GLOW_IMAGE 0x27
#define DETAIL_NAME_GROUP 0xc
// the name's place and its greatest width, in pixels
#define NAME_X 376
#define NAME_Y 339
#define NAME_SCALE 0.75F
#define NAME_WIDTH_MOST 280.0F
#define NAME_ORDER 0x1c0
#define COUNT_SHOWN_MOST 99
#define COUNT_DIGITS 2
// the row of the count or of the levels, in pixels
#define ROW_TOP_Y 309
#define ROW_MIDDLE_Y 323
#define ROW_RULE_LENGTH 270
// the count's row at rest, in pixels
#define COUNT_RULE_X 580
#define COUNT_ROW_X 548
#define COUNT_DIGITS_X 611 // the digits' right end
#define GLOW_X_TWO_DIGITS 620
#define GLOW_X_ONE_DIGIT 605
#define FULL_X 623
#define DIGITS_SCALE_Y 0.9F
#define GLOW_SCALE_X_TWO_DIGITS 5.0F
#define GLOW_SCALE_X_ONE_DIGIT 4.0F
#define GLOW_SCALE_Y 2.0F
#define FULL_GLOW_SCALE_X 3.0F
#define FULL_GLOW_SCALE_Y 1.5F
#define FULL_ORDER 0x1c1
// glow intensity in 255ths. the pulse crosses the range in one second and spans
// a wider range at the item's limit
#define GLOW_HIGH 179
#define GLOW_LOW 51
#define FULL_GLOW_HIGH 255
#define FULL_GLOW_LOW 0
#define FULL_DIM 0.3F // the digits' alpha at the limit
// the levels' row at rest, in pixels. a row short of
// ITEM_TOP_LEVEL_MOST starts further right (menu/item_view.h)
#define LEVELS_RULE_X 450
#define LEVELS_ROW_X 418
#define LEVELS_MARK_X 454
#define LEVELS_MARK_Y 314

void item_detail_draw(ItemViewRequest *request, Transition *transition,
                      unsigned short id, unsigned short x, float alpha)
{
    Vector number_color;
    Vector white = {255.0F, 255.0F, 255.0F, 255.0F};
    if (ITEM_NONE <= id) {
        return;
    }
    unsigned char category = item_category(id);
    unsigned char list = item_inventory_list_inline(id);
    int levels_image;
    int row_start_image;
    int unlit_image;
    int lit_image;
    int full_image;
    if (!(request->kind == SHOP_LIST_BUY ||
          request->kind == SHOP_LIST_UPGRADE ||
          request->kind == SHOP_LIST_REWARDS ||
          request->kind == SHOP_LIST_REMARK ||
          request->kind == SHOP_LIST_NO_PICK)) {
        levels_image = LEVELS_IMAGE;
        row_start_image = ROW_START_IMAGE;
        unlit_image = UNLIT_IMAGE;
        lit_image = ITEM_LEVEL_LIT_IMAGE;
        full_image = FULL_IMAGE;
    } else {
        levels_image = SHOP_LEVELS_IMAGE;
        row_start_image = SHOP_ROW_START_IMAGE;
        unlit_image = SHOP_UNLIT_IMAGE;
        lit_image = SHOP_LIT_IMAGE;
        full_image = SHOP_FULL_IMAGE;
    }

    // the wide panel darkens towards its bottom, and the narrow one towards its
    // bottom right corner, where they meet
    Vector black = {0.0F, 0.0F, 0.0F, alpha * PANEL_ALPHA};
    short wide_left = x + WIDE_PANEL_LEFT;
    Panel panel;
    panel.x = wide_left;
    panel.y = PANEL_TOP;
    panel.width = WIDE_PANEL_WIDTH;
    panel.height = PANEL_HEIGHT;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel.blend = QUAD_BLEND_ALPHA;
    panel.outline = 0;
    panel.color = 0;
    panel.color_top_right = 0;
    unsigned int shade = color_pack(&black.x);
    panel.color_bottom_left = shade;
    panel.color_bottom_right = shade;
    panel.blended = 1;
    panel.order = PANEL_ORDER;
    panel_queue(&panel);
    panel.x = x + NARROW_PANEL_LEFT;
    panel.y = PANEL_TOP;
    panel.width = NARROW_PANEL_WIDTH;
    panel.height = PANEL_HEIGHT;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel.blend = QUAD_BLEND_ALPHA;
    panel.outline = 0;
    panel.color = 0;
    panel.color_top_right = 0;
    panel.color_bottom_left = 0;
    panel.color_bottom_right = shade;
    panel.blended = 1;
    panel.order = PANEL_ORDER;
    panel_queue(&panel);

    ScreenLine line;
    int color = (int)(alpha * FOOT_RULE_ALPHA) << 24;
    screen_line_set_across(&line, wide_left, FOOT_RULE_Y,
                           wide_left + WIDE_RULE_LENGTH, color);
    line.order = ROW_ORDER;
    quad_queue_line(&quad_queue, &line);
    color = ((int)(alpha * FOOT_RULE_LOWER_ALPHA) << 24) | 0xffffff;
    screen_line_set_across(&line, wide_left, FOOT_RULE_Y + 1,
                           wide_left + WIDE_RULE_LENGTH, color);
    line.order = ROW_ORDER;
    quad_queue_line(&quad_queue, &line);
    float upper = alpha * RULE_ALPHA;
    // @hack redundant: both arms set a white.w that a later store replaces
    if (wide_left) {
        white.w = upper;
    } else {
        white.w = upper;
    }
    wide_panel_rule_queue(line, x + WIDE_PANEL_LEFT, upper, alpha);
    short narrow_left = x + NARROW_PANEL_LEFT;
    // @hack spelling: assigns the line fields one at a time. a screen_line_set
    // call, then color_end, blended and order, covers the same setup
    line.x0 = narrow_left;
    line.y0 = NAME_RULE_Y;
    line.x1 = narrow_left + NARROW_PANEL_WIDTH;
    line.y1 = NAME_RULE_Y;
    line.blend = QUAD_BLEND_ALPHA;
    line.width = 1;
    line.color = 0xffffff;
    white.w = alpha * RULE_ALPHA;
    line.color_end = color_pack(&white.x);
    line.blended = 1;
    line.order = ROW_ORDER;
    quad_queue_line(&quad_queue, &line);
    white.w = alpha * RULE_LOWER_ALPHA;
    line.x0 = narrow_left;
    line.y0 = NAME_RULE_Y + 1;
    line.x1 = narrow_left + NARROW_PANEL_WIDTH;
    line.y1 = NAME_RULE_Y + 1;
    line.blend = QUAD_BLEND_ALPHA;
    line.width = 1;
    line.color = 0xffffff;
    line.color_end = color_pack(&white.x);
    line.blended = 1;
    line.order = ROW_ORDER;
    quad_queue_line(&quad_queue, &line);
    narrow_panel_foot_queue(line, x + NARROW_PANEL_LEFT, black, white, alpha);

    // in Japanese the name waits for its bank and fades in with it
    float fade = 1.0F;
    int loaded = item_list_key_is_loaded(id);
    if (language == LANGUAGE_JAPANESE) {
        fade = item_list_key_fade(id);
    }
    const char *name =
        text_for((DETAIL_NAME_GROUP << TEXT_GROUP_SHIFT) | id, text_language);
    if (name) {
        Vector &box = number_color;
        Label label;
        // @hack type: casts x + NAME_X to short for the name's x, though the
        // int sum is enough
        label_init(&label, name, (short)(x + NAME_X), NAME_Y, NAME_ORDER,
                   menu_font);
        label.scale_y = NAME_SCALE;
        label.scale_x = NAME_SCALE;
        label.alpha = alpha;
        label.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
        label_measure(&box, &label);
        if (box.z > NAME_WIDTH_MOST) {
            label.scale_x = NAME_WIDTH_MOST / box.z * NAME_SCALE;
        }
        if (language != LANGUAGE_JAPANESE || loaded) {
            label.alpha *= fade;
            label_draw(&label);
        }
    }

    unsigned short kind = request->kind;
    // the list that decides whether the detail shows a count or levels. the buy
    // list shows every item's count
    unsigned char shown_as;
    if (kind != SHOP_LIST_BUY) {
        if (category == ITEM_CATEGORY_BOW) {
            unsigned short listed[2];
            shown_as = INVENTORY_LIST_USABLE;
            // @bug uninitialized: nothing tests the count that
            // item_list_first_two returns. an empty list leaves listed[0]
            // unset, and the detail counts whatever id it holds
            item_list_first_two(id, listed);
            id = listed[0];
        } else if (id != ITEM_EX_SYURI && id != ITEM_SMOKEBOM) {
            shown_as = list;
        } else {
            shown_as = INVENTORY_LIST_USABLE;
        }
    } else {
        shown_as = INVENTORY_LIST_USABLE;
    }
    Sprite sprite;
    switch (shown_as) {
    case INVENTORY_LIST_USABLE: {
        // @hack type: tests the low word of an int count, though an unsigned
        // short is enough
        int count = inventory_count(id);
        int held = count;
        // @hack redundant: other_row, which nothing sets, and its jump
        int other_row = 0;
        // the shop counts a slot 0 or slot 2 item as 1 if the player holds it,
        // and the first of a line as 1 if the player holds a later one. outside
        // the shop only slot 1's list shows a count below 2
        // @hack spelling: jumps to fixed_test, where an if and else if for
        // counts of zero and above one could fall through
        if (kind == SHOP_LIST_BUY || kind == SHOP_LIST_UPGRADE ||
            kind == SHOP_LIST_REWARDS || kind == SHOP_LIST_REMARK ||
            kind == SHOP_LIST_NO_PICK) {
            if (list == INVENTORY_LIST_SLOT_0 ||
                list == INVENTORY_LIST_SLOT_2) {
                if ((unsigned short)count == 0) {
                    count = line_count_shown(id, held, count);
                store:
                    // @hack redundant: another volatile store to held here
                    // and for counts above one. nothing reads either
                    *(volatile int *)&held = count;
                    if (other_row) {
                        goto other_rows;
                    }
                    goto fixed_test;
                } else if ((unsigned short)count > 1) {
                    count = 1;
                    *(volatile int *)&held = count;
                    // @hack redundant: a barrier, here and at the labels
                    // other_rows and fixed_test
                    _ReadWriteBarrier();
                    goto fixed_test;
                } else {
                    goto store;
                }
            }
            goto fixed_test;
        } else {
            if (list_page_choice != INVENTORY_CHOICE_SLOT_1 &&
                (unsigned short)count < 2) {
                return;
            }
            goto other_rows;
        }
    other_rows:
        _ReadWriteBarrier();
    fixed_test:
        _ReadWriteBarrier();
        if ((unsigned short)count == INVENTORY_COUNT_FIXED) {
            return;
        }
        if (list == INVENTORY_LIST_SLOT_1 && !item_uses_stock(id)) {
            return;
        }
        // at the item's limit the digits dim. full_image pulses over them, on a
        // glow in the menu's color
        float dim = 1.0F;
        int full = 0;
        unsigned short shown = (unsigned short)count > COUNT_SHOWN_MOST
                                   ? COUNT_SHOWN_MOST
                                   : (unsigned short)count;
        float glow = (float)pulse(item_view_steps, GLOW_HIGH, GLOW_LOW,
                                  steps_per_second) *
                     (1.0F / 255.0F);
        if (shown == item_count_limit(id)) {
            full = 1;
            dim = FULL_DIM;
            glow = (float)pulse(item_view_steps, FULL_GLOW_HIGH, FULL_GLOW_LOW,
                                steps_per_second) *
                   (1.0F / 255.0F);
        }
        vector_copy(&number_color, &menu_base_color);
        number_color.w = alpha * 255.0F;
        // @hack redundant: both arms replace the initial glow_color
        Vector glow_color = {255.0F, 126.0F, 0.0F, 255.0F};
        short start = x + COUNT_RULE_X;
#ifdef NGB_ARM64
        const ngb::KeptShape shape(ngb::KeptShape::right);
#endif
        // @bug logic: the level rule sets white.w to RULE_ALPHA. the count rule
        // skips that assignment and inherits the alpha from
        // narrow_panel_foot_queue
        screen_line_set(&line, start, ROW_TOP_Y, start + ROW_RULE_LENGTH,
                        ROW_TOP_Y, color_pack(&white.x), 1);
        line.order = ROW_ORDER;
        quad_queue_line(&quad_queue, &line);
        white.w = alpha * RULE_LOWER_ALPHA;
        screen_line_set(&line, start, ROW_TOP_Y + 1, start + ROW_RULE_LENGTH,
                        ROW_TOP_Y + 1, color_pack(&white.x), 1);
        line.order = ROW_ORDER;
        quad_queue_line(&quad_queue, &line);
        sprite_init(&sprite, row_start_image, x + COUNT_ROW_X, ROW_TOP_Y,
                    ROW_ORDER);
        sprite.alpha = alpha;
        sprite_queue(&sprite);
        sprite_init(&sprite, COUNT_DIGITS_IMAGE, x + COUNT_DIGITS_X, ROW_TOP_Y,
                    ROW_ORDER);
        sprite.alpha = dim * alpha;
        sprite.scale_y = DIGITS_SCALE_Y;
        sprite.anchor = ANCHOR(ANCHOR_END, ANCHOR_START);
        number_digits_queue(&sprite, shown, COUNT_DIGITS,
                            color_pack(&number_color.x), 1);
        float glow_scale_x;
        short glow_x;
        if (shown >= 10) {
            glow_scale_x = GLOW_SCALE_X_TWO_DIGITS;
            glow_x = x + GLOW_X_TWO_DIGITS;
        } else {
            glow_scale_x = GLOW_SCALE_X_ONE_DIGIT;
            glow_x = x + GLOW_X_ONE_DIGIT;
        }
        if (!full) {
            glow_color.x = 255.0F;
            glow_color.y = 255.0F;
            glow_color.z = 255.0F;
            glow_color.w = 255.0F;
            sprite_init(&sprite, GLOW_IMAGE, glow_x, ROW_MIDDLE_Y, NAME_ORDER);
            sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            sprite.blend = QUAD_BLEND_ADD_ALPHA;
            sprite.color = color_pack(&glow_color.x);
            sprite.scale_x = glow_scale_x;
            sprite.scale_y = GLOW_SCALE_Y;
            sprite.alpha = glow * alpha;
            sprite_queue(&sprite);
        } else {
            short full_x = x + FULL_X;
            vector_copy(&glow_color, &menu_base_color);
            sprite_init(&sprite, GLOW_IMAGE, full_x, ROW_MIDDLE_Y - 1,
                        NAME_ORDER);
            sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            sprite.color = color_pack(&glow_color.x);
            sprite.scale_x = FULL_GLOW_SCALE_X;
            sprite.scale_y = FULL_GLOW_SCALE_Y;
            float glowing = glow * alpha;
            sprite.alpha = glowing;
            sprite_queue(&sprite);
            sprite_init(&sprite, full_image, full_x, ROW_MIDDLE_Y - 1,
                        FULL_ORDER);
            sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            sprite.alpha = glowing;
            sprite_queue(&sprite);
        }
        break;
    }
    case INVENTORY_LIST_SLOT_0:
    case INVENTORY_LIST_SLOT_2: {
        unsigned char level = item_level(id);
        int top = item_chain_top_level(id);
        if (!item_has_levels(id)) {
            return;
        }
        if (level == ITEM_LEVEL_NONE) {
            return;
        }
        if (top < 0) {
            return;
        }
        int offset = (ITEM_TOP_LEVEL_MOST - top) * ITEM_LEVEL_SPACING;
#ifdef NGB_ARM64
        const ngb::KeptShape shape(ngb::KeptShape::right);
#endif
        short start = x + offset + LEVELS_RULE_X;
        white.w = alpha * RULE_ALPHA;
        screen_line_set(&line, start, ROW_TOP_Y, start + ROW_RULE_LENGTH,
                        ROW_TOP_Y, color_pack(&white.x), 1);
        line.order = ROW_ORDER;
        quad_queue_line(&quad_queue, &line);
        white.w = alpha * RULE_LOWER_ALPHA;
        screen_line_set(&line, start, ROW_TOP_Y + 1, start + ROW_RULE_LENGTH,
                        ROW_TOP_Y + 1, color_pack(&white.x), 1);
        line.order = ROW_ORDER;
        quad_queue_line(&quad_queue, &line);
        sprite_init(&sprite, levels_image, offset + x + LEVELS_MARK_X,
                    LEVELS_MARK_Y, ROW_ORDER);
        sprite.alpha = alpha;
        sprite_queue(&sprite);
        sprite_init(&sprite, row_start_image, offset + x + LEVELS_ROW_X,
                    ROW_TOP_Y, ROW_ORDER);
        sprite.alpha = alpha;
        sprite_queue(&sprite);
        int i = 0;
        // a raised item leaves the view under its old id, so its new level
        // lights here
        //
        // @bug logic: a list left without a raise lights one level too many
        if (transition->kind == PAGE_LEVEL_UP_CLOSE) {
            level++;
        }
        // @hack type: declares at as a short rather than an int
        short at = offset + x + ITEM_LEVEL_FIRST_X;
        int levels = top + 1;
        // @hack redundant: top is nonnegative, so this return never runs
        if (levels <= 0) {
            return;
        }
        // @hack type: lit is volatile, though an int is enough
        int lit_count = level + 1;
        volatile int lit;
        // @hack redundant: both arms store the same lit_count
        if (levels) {
            lit = lit_count;
        } else {
            lit = lit_count;
        }
        // @hack spelling: writes out sprite_init except for image and x. one
        // call before the loop can set up the sprite
        sprite.scale_x = 1.0F;
        sprite.scale_y = 1.0F;
        sprite.shade = 1.0F;
        sprite.angle = 0.0F;
        sprite.y = ITEM_LEVELS_Y;
        sprite.order = ROW_ORDER;
        sprite.flip_x = SPRITE_UNFLIPPED;
        sprite.flip_y = SPRITE_UNFLIPPED;
        sprite.blend = QUAD_BLEND_ALPHA;
        sprite.color = OPAQUE_WHITE;
        sprite.alpha = alpha;
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        do {
            sprite.x = at;
            if (i < lit) {
                sprite.image = lit_image;
            } else {
                sprite.image = unlit_image;
            }
            sprite_queue(&sprite);
            at += ITEM_LEVEL_SPACING;
        } while (++i < levels);
        break;
    }
    }
}
