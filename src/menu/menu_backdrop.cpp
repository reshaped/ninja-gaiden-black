// draws the backdrop behind the inventory's pages. it also holds what the
// inventory's parts share, and resets them all as the inventory opens

#include <stdlib.h>
#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "game/frame.h"
#include "hud/life_meter.h"
#include "item/inventory.h"
#include "map/map.h"
#include "math/angle.h"
#include "math/float.h"
#include "math/float_quotient.h"
#include "math/vector.h"
#include "menu/item_view.h"
#include "menu/message_bar.h"
#include "menu/pages.h"
#include "menu/status.h"
#include "menu/tabs.h"
#include "menu/transition.h"
#include "menu/tween.h"
#include "render/color.h"
#include "render/graphics.h"
#include "render/quad.h"
#include "screen/dissolve.h"
#include "screen/screen.h"
#include "screen/tint.h"
#include "system/main.h"
#include "ui/bank_slots.h"
#include "ui/draw_list.h"
#include "ui/message_window.h"
#include "ui/sprite.h"
#include "ui/text_box.h"
#include "unit/kinds.h"
#include "menu/menu_backdrop/values.inc"

// the layers' places and moves, in pixels
#define FIGURE_X 182 // figure x at rest
#define FIGURE_Y 65
#define FIGURE_TRAVEL 300.0F // how far down or up they are when out
#define FIGURE_MAP_TRAVEL 600.0F // the same while a map is shown
// where a _HIDDEN move keeps them, out of sight
#define FIGURE_ENTER_HIDDEN_X (-818)
#define FIGURE_LEAVE_HIDDEN_X (-118)
#define LEFT_X 82 // left sprite x at rest
#define LEFT_SWING 100 // how far left they are when out
#define LEFT_UPPER_Y 69
#define LEFT_MIDDLE_Y 88
#define LEFT_LOWER_Y 381
#define ROW_SPACING 0x400 // from one of the row's two sprites to the next
#define ROW_Y 301
#define STRIP_OVERLAP 4 // of each of the strip's sprites over the next
// the two crossing sprites start at the screen's left edge. each time they have
// crossed they start again left of it, at another height, at least
// CROSSING_FOOT above the screen's foot
#define CROSSING_SPACING 132
#define CROSSING_START_Y 350
#define CROSSING_FOOT 119
// the column's three sprites, and the y at which it is above the screen
#define COLUMN_X 408
#define COLUMN_MIDDLE_X 537
#define COLUMN_MIDDLE_DROP 259
#define COLUMN_BOTTOM_DROP 550
#define COLUMN_OUT_Y (-780)

// the figures and the three sprites on the left move with the pages. the strip,
// the row, the column and the crossing sprites scroll on their own, over a
// background that pulses. each place is in pixels
struct PageBackdrop {
    // fade tracks how far the figures and left sprites have moved offscreen,
    // from 0 to 1. fade_other sets the backdrop opacity
    Transition transition;
    int steps; // the steps the pulses and the scrolls run by
    float figure_angle; // in radians
    short figure_x;
    short figure_y;
    short crossing_y;
    short strip_x;
    short crossing_x;
    short row_x;
    short column_y;
    short left_x;
};

void page_backdrop_reset(PageBackdrop *backdrop);

// the steps taken of backdrop's move
static inline unsigned int page_backdrop_elapsed(PageBackdrop *backdrop)
{
    return MENU_TABS_MOVE_STEPS - backdrop->transition.remaining;
}

short page_record_pending = PAGE_RECORD_PENDING_INITIAL;

int text_key_taken = KEY_TAKEN_ONCE_INITIAL;

int unread_439ff4 = UNREAD_INT_INITIAL;

short tabs_change_from_rest = TABS_CHANGE_FROM_REST_INITIAL;

short page_change_from_rest = PAGE_CHANGE_FROM_REST_INITIAL;

short item_view_change_from_rest = ITEM_VIEW_CHANGE_FROM_REST_INITIAL;

short unread_43a004 = UNREAD_SHORT_INITIAL;

Vector unread_43a010 = {
#include "menu/menu_backdrop/unread_43a010.inc"
};

Vector unread_43a020 = {
#include "menu/menu_backdrop/unread_43a020.inc"
};

unsigned int unread_43a030 = UNREAD_UNSIGNED_INITIAL;

int unread_8db7a0;

int equip_techniques_open;

Transition item_view_transition;

unsigned short status_nin_up_count;

Transition equip_page_transition;

Transition usable_page_transition;

int item_view_steps;

Fade item_picture_fade;

short menu_tabs_request_settled;

float menu_alpha;

int menu_steps;

int menu_page_focused;

MessageBar menu_band_message;

Transition cards_page_transition;

Transition ninpo_page_transition;

unsigned short status_cllct_count;

int menu_page_focused_before;

int list_has_rows;

PageBackdrop page_backdrop;

int tabs_sides_lit;

int item_detail_shown;

int row_marked_not_used;

int unread_8db940;

short menu_tabs_request_asked;

MenuTabs menu_tabs;

Transition maps_page_transition;

int unread_8db9b8;

int unread_8db9bc;

Transition menu_band_transition;

Transition unread_8db9ec; // menu_pages_reset stops it. nothing starts it

int description_key_taken = 0;

unsigned short gauge_raise_active;

unsigned int gauge_raise_steps;

int level_up_lit;

int level_up_steps;

unsigned short item_level_up_mode;

unsigned short level_up_raised_item;

void menu_pages_reset(void)
{
    page_backdrop_reset(&page_backdrop);
    menu_tabs_reset(&menu_tabs);
    transition_stop(&equip_page_transition);
    transition_stop(&ninpo_page_transition);
    transition_stop(&usable_page_transition);
    transition_stop(&cards_page_transition);
    transition_stop(&maps_page_transition);
    transition_stop(&menu_band_transition);
    transition_stop(&item_view_transition);
    transition_stop(&unread_8db9ec);
    menu_steps = 0;
    item_view_steps = 0;
    menu_tabs_request_asked = 0;
    menu_tabs_request_settled = 0;
    page_record_pending = 1;
    text_key_taken = 1;
    description_key_taken = 0;
    unread_439ff4 = 1;
    menu_page_focused = 1;
    menu_page_focused_before = 1;
    list_has_rows = 1;
    item_detail_shown = 1;
    row_marked_not_used = 1;
    tabs_sides_lit = 1;
    equip_techniques_open = 0;
    tabs_change_from_rest = 1;
    page_change_from_rest = 1;
    item_view_change_from_rest = 1;
    unread_43a004 = 1;
    item_picture_fade_rest();
    collection_raise_ending = 0;
    collection_raise_active = 0;
    collection_ring_follows = 0;
    collection_raise_mode = 0;
    collection_raise_mode_before = 0;
    collection_raise_steps = 0;
    gauge_raise_ending = 0;
    gauge_raise_steps = 0;
    gauge_raise_active = 0;
    level_up_steps = 0;
    item_level_up_mode = ITEM_LEVEL_UP_NONE;
    // level_up_raised_item gets 0xfff here, though ITEM_NONE is 0xffff. nothing
    // reads this value
    level_up_raised_item = 0xfff;
    level_up_lit = 0;
    menu_status_counts_copy();
    play_texts_close();
    message_windows_reset();
    menu_band_message.id = 0;
    menu_band_message.steps = 0;
    menu_band_message.fade = 1.0F;
    life_meter_reset();
    unread_8db940 = 0;
    unread_8db9b8 = 0;
    unread_8db9bc = 0;
    unread_8db7a0 = 0;
}

void menu_tab_page_reset(unsigned short tab)
{
    switch (tab) {
    case MENU_TAB_EQUIP:
        transition_stop(&equip_page_transition);
        item_names_key_take();
        break;
    case MENU_TAB_NINPO:
        transition_stop(&ninpo_page_transition);
        item_names_key_take();
        break;
    case MENU_TAB_USABLE:
        transition_stop(&usable_page_transition);
        item_names_key_take();
        break;
    case MENU_TAB_CARDS:
        transition_stop(&cards_page_transition);
        break;
    case MENU_TAB_MAPS:
        transition_stop(&maps_page_transition);
        item_names_key_take();
        break;
    }
}

// advance the backdrop transition selected by *command. return 1 until the last
// step, then 0
int page_backdrop_step(const unsigned short *command, PageBackdrop *backdrop)
{
    int moved = 0;
    menu_steps++;
    page_record_pending = 1;
    item_detail_shown = 1;
    switch (*command) {
    case TRANSITION_ENTER:
    case MENU_TABS_ENTER_HIDDEN:
        menu_pages_reset();
        backdrop->transition.kind = *command;
        backdrop->transition.remaining = MENU_TABS_MOVE_STEPS;
        backdrop->transition.fade_other = 0.0F;
        menu_alpha = 0.0F;
        play_hold = PLAY_TASKS_HELD;
        life_meter_layout = LIFE_METER_MENU;
        screen_effects_clear_parts(SCREEN_OVERLAID | SCREEN_TINTED |
                                   SCREEN_CAPTURING_SMALL);
        break;
    case TRANSITION_LEAVE:
    case MENU_TABS_LEAVE_HIDDEN:
        backdrop->transition.kind = *command;
        backdrop->transition.remaining = MENU_TABS_MOVE_STEPS;
        backdrop->transition.fade_other = 1.0F;
        menu_alpha = 1.0F;
        break;
    case TRANSITION_MAP_OPEN:
        backdrop->transition.kind = TRANSITION_MAP_OPEN;
        backdrop->transition.remaining = MENU_TABS_MOVE_STEPS;
        break;
    case TRANSITION_MAP_CLOSE:
        backdrop->transition.kind = TRANSITION_MAP_CLOSE;
        backdrop->transition.remaining = MENU_TABS_MOVE_STEPS;
        break;
    }
    // hidden transitions keep the figures and left sprites offscreen. only the
    // backdrop and menu opacity change
    switch (backdrop->transition.kind) {
    case TRANSITION_ENTER: {
        float away = 1.0F - FLOAT_QUOTIENT(page_backdrop_elapsed(backdrop),
                                           (float)MENU_TABS_MOVE_STEPS);
        backdrop->figure_x = FIGURE_X;
        backdrop->transition.fade = away;
        backdrop->transition.fade_other = 1.0F - away;
        menu_alpha = 1.0F - away;
        backdrop->figure_angle = away * QUARTER_TURN_RADIANS;
        backdrop->figure_y = float_to_int(away * FIGURE_TRAVEL) + FIGURE_Y;
        backdrop->left_x =
            LEFT_X - float_to_int(backdrop->transition.fade * LEFT_SWING);
        moved = 1;
        break;
    }
    case MENU_TABS_ENTER_HIDDEN: {
        float away = 1.0F - FLOAT_QUOTIENT(page_backdrop_elapsed(backdrop),
                                           (float)MENU_TABS_MOVE_STEPS);
        backdrop->figure_angle = HALF_TURN_RADIANS;
        backdrop->figure_x = FIGURE_ENTER_HIDDEN_X;
        backdrop->left_x = LEFT_X - LEFT_SWING;
        backdrop->transition.fade = away;
        backdrop->transition.fade_other = 1.0F - away;
        menu_alpha = 1.0F - away;
        moved = 1;
        break;
    }
    case TRANSITION_LEAVE: {
        unsigned int elapsed = page_backdrop_elapsed(backdrop);
        float away = FLOAT_QUOTIENT(elapsed, (float)MENU_TABS_MOVE_STEPS);
        backdrop->transition.fade = away;
        // @hack redundant: stores fade_other before and between the clamps,
        // though one store of level_clamp's result is enough
        float alpha =
            1.0F - FLOAT_QUOTIENT((elapsed + 1), (float)MENU_TABS_MOVE_STEPS);
        backdrop->transition.fade_other = alpha;
        backdrop->transition.fade_other = alpha > 1.0F ? 1.0F : alpha;
        backdrop->transition.fade_other = 0.0F > backdrop->transition.fade_other
                                              ? 0.0F
                                              : backdrop->transition.fade_other;
        menu_alpha = backdrop->transition.fade_other;
        backdrop->figure_angle = -(away * QUARTER_TURN_RADIANS);
        backdrop->figure_x = FIGURE_X;
        backdrop->figure_y = FIGURE_Y - float_to_int(away * FIGURE_TRAVEL);
        backdrop->left_x =
            LEFT_X - float_to_int(backdrop->transition.fade * LEFT_SWING);
        moved = 1;
        if (!backdrop->transition.remaining) {
            life_meter_layout = LIFE_METER_PLAY;
            screen_fill_begin();
            screen_dissolve.from = 1.0F;
            screen_dissolve.target = 1.0F;
            screen_dissolve.order = SCREEN_DISSOLVE_ORDER;
            screen_tints[0].skip_next = 1;
        }
        break;
    }
    case MENU_TABS_LEAVE_HIDDEN: {
        unsigned int elapsed = page_backdrop_elapsed(backdrop);
        float away = FLOAT_QUOTIENT(elapsed, (float)MENU_TABS_MOVE_STEPS);
        backdrop->transition.fade = away;
        // @hack redundant: fade_other stored before and between the clamps, as
        // for TRANSITION_LEAVE
        float alpha =
            1.0F - FLOAT_QUOTIENT((elapsed + 1), (float)MENU_TABS_MOVE_STEPS);
        backdrop->transition.fade_other = alpha;
        backdrop->transition.fade_other = alpha > 1.0F ? 1.0F : alpha;
        backdrop->transition.fade_other = 0.0F > backdrop->transition.fade_other
                                              ? 0.0F
                                              : backdrop->transition.fade_other;
        menu_alpha = backdrop->transition.fade_other;
        backdrop->figure_angle = HALF_TURN_RADIANS;
        backdrop->figure_x = FIGURE_LEAVE_HIDDEN_X;
        backdrop->left_x = LEFT_X - LEFT_SWING;
        moved = 1;
        if (!backdrop->transition.remaining) {
            life_meter_layout = LIFE_METER_PLAY;
            screen_fill_begin();
            screen_dissolve.from = 1.0F;
            screen_dissolve.target = 1.0F;
            screen_dissolve.order = SCREEN_DISSOLVE_ORDER;
            screen_tints[0].skip_next = 1;
        }
        break;
    }
    case TRANSITION_MAP_CLOSE: {
        float away = 1.0F - FLOAT_QUOTIENT(page_backdrop_elapsed(backdrop),
                                           (float)MENU_TABS_MOVE_STEPS);
        backdrop->figure_x = FIGURE_X;
        backdrop->transition.fade = away;
        backdrop->figure_angle = away * QUARTER_TURN_RADIANS;
        backdrop->figure_y = float_to_int(away * FIGURE_MAP_TRAVEL) + FIGURE_Y;
        backdrop->left_x =
            LEFT_X - float_to_int(backdrop->transition.fade * LEFT_SWING);
        moved = 1;
        break;
    }
    case TRANSITION_MAP_OPEN: {
        float away = FLOAT_QUOTIENT(page_backdrop_elapsed(backdrop),
                                    (float)MENU_TABS_MOVE_STEPS);
        backdrop->figure_x = FIGURE_X;
        backdrop->transition.fade = away;
        backdrop->figure_angle = -(away * QUARTER_TURN_RADIANS);
        backdrop->figure_y = FIGURE_Y - float_to_int(away * FIGURE_MAP_TRAVEL);
        backdrop->left_x =
            LEFT_X - float_to_int(backdrop->transition.fade * LEFT_SWING);
        moved = 1;
        break;
    }
    }
    if (backdrop->transition.kind) {
        if (backdrop->transition.remaining) {
            backdrop->transition.remaining--;
        } else {
            if (backdrop->transition.kind == TRANSITION_LEAVE ||
                backdrop->transition.kind == TRANSITION_MAP_OPEN ||
                backdrop->transition.kind == MENU_TABS_ENTER_HIDDEN ||
                backdrop->transition.kind == MENU_TABS_LEAVE_HIDDEN) {
                // fade and fade_other stay as the move left them
                backdrop->transition.kind = 0;
            } else {
                transition_stop(&backdrop->transition);
            }
            return 0;
        }
    }
    return moved;
}

#define BACKGROUND_IMAGE 0x161
#define ROW_IMAGE 0x162
#define CROSSING_IMAGE 0x163
#define COLUMN_TOP_IMAGE 0x165
#define COLUMN_MIDDLE_IMAGE 0x164
#define COLUMN_BOTTOM_IMAGE 0x166
#define STRIP_IMAGE 0x167
#define FIGURE_IMAGE 0x168
#define TRAILING_FIGURE_IMAGE 0x169
#define LEFT_UPPER_IMAGE 0x16a
#define LEFT_MIDDLE_IMAGE 0x16b
#define LEFT_LOWER_IMAGE 0x16c
#define BLACK_ORDER 0x1b7
#define BACKGROUND_ORDER 0x1b8
#define ROW_ORDER 0x1b9
#define CROSSING_ORDER 0x1ba
#define COLUMN_ORDER 0x1bb
#define STRIP_ORDER 0x1bd
#define FIGURE_ORDER 0x1bf
#define LEFT_ORDER 0x1d5
#define BACKGROUND_SIZE 512.0F // image size in pixels
#define STRIP_SIZE 256.0F
#define BACKDROP_RED 0xffff0000

int page_backdrop_step_draw(const unsigned short *command)
{
    float aspect = 1.0F;
    if (!(system_state.video_flags & XC_VIDEO_FLAGS_WIDESCREEN)) {
        aspect = 1.25F;
    }
    int moved = page_backdrop_step(command, &page_backdrop);
    // as the pages move out, only the figures and the left sprites fade
    float alpha = page_backdrop.transition.fade_other;
    int kind = page_backdrop.transition.kind;
    if (kind == TRANSITION_LEAVE || kind == MENU_TABS_LEAVE_HIDDEN) {
        alpha = 1.0F;
    }
    int steps = ++page_backdrop.steps;
    float strip = pulse_between(steps, 3 * steps_per_second, 102, 204);
    float background = pulse_between(steps, steps_per_second, 179, 255);
    float crossing = pulse_between(steps + 10, steps_per_second, 25, 77);
    float row = pulse_between(steps + 20, steps_per_second, 25, 38);
    float column = pulse_between(steps + 30, steps_per_second, 25, 77);
    // the strip scrolls left one pixel per step. alternating mirrored
    // sprites repeat after two widths minus the overlaps
    //
    // @hack type: steps becomes unsigned for the remainder although
    // int is enough
    page_backdrop.strip_x =
        -(int)((unsigned int)steps %
               (present_parameters.BackBufferHeight * 2 - 2 * STRIP_OVERLAP));
    // the other layers scroll at half that speed
    if (!(steps & 1)) {
        if (--page_backdrop.row_x < -ROW_SPACING) {
            page_backdrop.row_x = 0;
        }
    }
    // @hack redundant: the crossing sprites and column repeat the steps & 1
    // test above
    if (!(steps & 1)) {
        if (++page_backdrop.crossing_x > present_parameters.BackBufferWidth) {
            page_backdrop.crossing_x = -2 * CROSSING_SPACING;
            int height = present_parameters.BackBufferHeight;
            page_backdrop.crossing_y = rand() % (height - CROSSING_FOOT);
        }
        if (--page_backdrop.column_y < COLUMN_OUT_Y) {
            page_backdrop.column_y = present_parameters.BackBufferHeight;
        }
    }

    Vector black = {0.0F, 0.0F, 0.0F, alpha * 255.0F};
    Panel panel;
    panel.color_top_right = panel.color_bottom_left = panel.color_bottom_right =
        OPAQUE_BLACK;
    panel.x = 0;
    panel.y = 0;
    panel.width = present_parameters.BackBufferWidth;
    panel.height = present_parameters.BackBufferHeight;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel.blend = QUAD_BLEND_ALPHA;
    panel.blended = 0;
    panel.outline = 0;
    panel.color = color_from_vector(&black);
    panel.order = BLACK_ORDER;
    panel_queue(&panel);

    Sprite sprite;
    sprite_init(&sprite, BACKGROUND_IMAGE, SCREEN_MIDDLE_X, SCREEN_MIDDLE_Y,
                BACKGROUND_ORDER);
    sprite.alpha = background * alpha;
    sprite.scale_x =
        (present_parameters.BackBufferWidth / BACKGROUND_SIZE) * aspect;
    sprite.scale_y = present_parameters.BackBufferWidth / BACKGROUND_SIZE;
    sprite.color = BACKDROP_RED;
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite_queue(&sprite);

    for (int i = 0; i < 4; i++) {
        sprite_init(&sprite, STRIP_IMAGE,
                    i * (present_parameters.BackBufferHeight - STRIP_OVERLAP) +
                        page_backdrop.strip_x,
                    0, STRIP_ORDER);
        sprite.scale_x = sprite.scale_y =
            present_parameters.BackBufferHeight / STRIP_SIZE;
        // @hack spelling: computes the flip with arithmetic on i, though (i &
        // 1) ? SPRITE_FLIPPED : SPRITE_UNFLIPPED is enough
        sprite.flip_x = 1 - (i & 1) * 2;
        sprite.alpha = strip * alpha;
        sprite.color = color_from_vector(&black);
        sprite_queue(&sprite);
    }
    for (int i = 0; i < 2; i++) {
        sprite_init(&sprite, ROW_IMAGE, i * ROW_SPACING + page_backdrop.row_x,
                    ROW_Y, ROW_ORDER);
        sprite.alpha = row * alpha;
        sprite.scale_x = sprite.scale_y = 2.0F;
        sprite.blend = QUAD_BLEND_ADD_ALPHA;
        sprite.color = BACKDROP_RED;
        sprite_queue(&sprite);
    }
    for (int i = 0; i < 2; i++) {
        sprite_init(&sprite, CROSSING_IMAGE,
                    page_backdrop.crossing_x + i * CROSSING_SPACING,
                    page_backdrop.crossing_y, CROSSING_ORDER);
        sprite.alpha = crossing * alpha;
        sprite.blend = QUAD_BLEND_ADD_ALPHA;
        sprite.color = BACKDROP_RED;
        sprite_queue(&sprite);
    }

    sprite_init(&sprite, COLUMN_TOP_IMAGE, COLUMN_X, page_backdrop.column_y,
                COLUMN_ORDER);
    sprite.alpha = column * alpha;
    sprite.scale_x = sprite.scale_y = 2.0F;
    sprite.blend = QUAD_BLEND_ADD_ALPHA;
    sprite.color = BACKDROP_RED;
    sprite_queue(&sprite);
    sprite_init(&sprite, COLUMN_MIDDLE_IMAGE, COLUMN_MIDDLE_X,
                page_backdrop.column_y + COLUMN_MIDDLE_DROP, COLUMN_ORDER);
    sprite.alpha = column * alpha;
    sprite.scale_x = sprite.scale_y = 2.0F;
    sprite.blend = QUAD_BLEND_ADD_ALPHA;
    sprite.color = BACKDROP_RED;
    sprite_queue(&sprite);
    sprite_init(&sprite, COLUMN_BOTTOM_IMAGE, COLUMN_X,
                page_backdrop.column_y + COLUMN_BOTTOM_DROP, COLUMN_ORDER);
    sprite.alpha = column * alpha;
    sprite.scale_x = sprite.scale_y = 2.0F;
    sprite.blend = QUAD_BLEND_ADD_ALPHA;
    sprite.color = BACKDROP_RED;
    sprite_queue(&sprite);

#ifdef NGB_ARM64
    // so far from the edge that the figures' halves still meet between two
    // pixels. elsewhere a line shows where they meet
    const ngb::KeptShape shape(ngb::KeptShape::left + 1.5F);
#endif
    // mirror each figure about its center to make four copies. the second
    // figure trails the first by a quarter turn
    short y = page_backdrop.figure_y, x = page_backdrop.figure_x;
    sprite_init(&sprite, FIGURE_IMAGE, page_backdrop.figure_x,
                page_backdrop.figure_y, FIGURE_ORDER);
    sprite.alpha = page_backdrop.transition.fade_other;
    // @hack redundant: each figure's scale set to the 1 sprite_init gave it
    sprite.scale_x = sprite.scale_y = 1.0F;
    sprite.angle = page_backdrop.figure_angle;
    sprite_queue(&sprite);
    sprite.flip_x = SPRITE_FLIPPED;
    sprite.flip_y = SPRITE_UNFLIPPED;
    sprite.anchor = ANCHOR(ANCHOR_END, ANCHOR_START);
    sprite_queue(&sprite);
    sprite.flip_x = SPRITE_UNFLIPPED;
    sprite.flip_y = SPRITE_FLIPPED;
    sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_END);
    sprite_queue(&sprite);
    sprite.flip_x = SPRITE_FLIPPED;
    sprite.flip_y = SPRITE_FLIPPED;
    sprite.anchor = ANCHOR(ANCHOR_END, ANCHOR_END);
    sprite_queue(&sprite);
    sprite_init(&sprite, TRAILING_FIGURE_IMAGE, x, y, FIGURE_ORDER);
    sprite.alpha = page_backdrop.transition.fade_other;
    sprite.scale_x = sprite.scale_y = 1.0F;
    sprite.angle = page_backdrop.figure_angle - QUARTER_TURN_RADIANS;
    sprite_queue(&sprite);
    sprite.flip_x = SPRITE_FLIPPED;
    sprite.flip_y = SPRITE_UNFLIPPED;
    sprite.anchor = ANCHOR(ANCHOR_END, ANCHOR_START);
    sprite_queue(&sprite);
    sprite.flip_x = SPRITE_UNFLIPPED;
    sprite.flip_y = SPRITE_FLIPPED;
    sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_END);
    sprite_queue(&sprite);
    sprite.flip_x = SPRITE_FLIPPED;
    sprite.flip_y = SPRITE_FLIPPED;
    sprite.anchor = ANCHOR(ANCHOR_END, ANCHOR_END);
    sprite_queue(&sprite);

    x = page_backdrop.left_x;
    sprite_init(&sprite, LEFT_UPPER_IMAGE, page_backdrop.left_x, LEFT_UPPER_Y,
                LEFT_ORDER);
    sprite.alpha = page_backdrop.transition.fade_other;
    sprite.angle = -QUARTER_TURN_RADIANS;
    sprite_queue(&sprite);
    sprite_init(&sprite, LEFT_MIDDLE_IMAGE, x, LEFT_MIDDLE_Y, LEFT_ORDER);
    sprite.alpha = page_backdrop.transition.fade_other;
    // @hack redundant: sprite_init already sets the angle to 0, here and below
    sprite.angle = 0.0F;
    sprite_queue(&sprite);
    sprite_init(&sprite, LEFT_LOWER_IMAGE, x, LEFT_LOWER_Y, LEFT_ORDER);
    sprite.alpha = page_backdrop.transition.fade_other;
    sprite.angle = 0.0F;
    sprite_queue(&sprite);
    return moved;
}

void page_backdrop_reset(PageBackdrop *backdrop)
{
    transition_stop(&backdrop->transition);
    backdrop->steps = 0;
    backdrop->crossing_y = CROSSING_START_Y;
    backdrop->strip_x = 0;
    backdrop->crossing_x = 0;
    backdrop->row_x = 0;
    backdrop->column_y = 0;
    backdrop->figure_angle = 0.0F;
    backdrop->figure_x = 0;
    backdrop->figure_y = 0;
    backdrop->left_x = 0;
}
