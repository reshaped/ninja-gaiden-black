// draws inventory tab 4's page: the list of maps, or a map under its caption

#include <stdio.h>
#include <string.h>
#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "file/load.h"
#include "game/play.h"
#include "hud/hud.h"
#include "math/float.h"
#include "math/vector.h"
#include "menu/inventory.h"
#include "menu/item_view.h"
#include "menu/list_page.h"
#include "menu/map_view.h"
#include "menu/pages.h"
#include "menu/style.h"
#include "menu/tabs.h"
#include "menu/transition.h"
#include "render/graphics.h"
#include "render/quad.h"
#include "screen/screen.h"
#include "system/compiler.h"
#include "text/font.h"
#include "text/texts.h"
#include "ui/bank_slots.h"
#include "ui/draw_list.h"
#include "ui/label.h"
#include "ui/sprite.h"
#include "menu/map_page/text.inc"

// steps to wait before loading pictures after a map or row change
#define MAP_PAGE_WAIT 11
#define MAP_PAGE_SECOND_FADE_STEPS 9 // the map's fade in after that

int map_page_draw(const PageRequest *request);

// hidden caption offset in pixels above its resting position. the caption drops
// into place over TRANSITION_STEPS and rises over CAPTION_RISE_STEPS
#define CAPTION_HIDDEN_Y (-100)
#define CAPTION_FALL_SPEED (-CAPTION_HIDDEN_Y / (float)TRANSITION_STEPS)
#define CAPTION_RISE_STEPS 15
#define CAPTION_RISE_SPEED (-CAPTION_HIDDEN_Y / (float)CAPTION_RISE_STEPS)

// @hack link: __forceinline, though static is enough. __forceinline keeps both
// picture requests inline in map_page_step
static __forceinline void page_pictures_take(PageRequest *request)
{
    if (request->choice != INVENTORY_CHOICE_MAPS) {
        map_picture_take(request);
    } else {
        list_pictures_take(request->ids, request->count, request->index);
    }
}

// advance the requested map transition. return 1 while the page blocks input
int map_page_step(Transition *transition, PageRequest *request)
{
    int result = 0;
    list_page_choice = request->choice;
    // @hack spelling: gotos lead past the switch. the case bodies could
    // hold that code
    switch (request->state) {
    case TRANSITION_ENTER:
    case PAGE_ENTER_MAP_OPEN:
        goto start_enter;
    case TRANSITION_LEAVE:
    case PAGE_LEAVE_MAP_OPEN:
        goto start_leave;
    case TRANSITION_MAP_CLOSE:
        goto start_map_close;
    case TRANSITION_MAP_OPEN:
        goto start_map_open;
    case PAGE_ROW_CHANGE:
        goto start_row_change;
    case PAGE_TAB_CHANGE:
        goto start_tab_change;
    default:
        goto started;
    }

start_enter:
    transition_stop(transition);
    // @hack redundant: transition_stop cleared steps and second_fade_steps
    transition->steps = 0;
    transition->kind = request->state;
    transition->remaining = TRANSITION_STEPS;
    transition->second_fade_on = 1;
    transition->second_fade_steps = 0;
    if (request->state == TRANSITION_ENTER) {
        list_pictures_take(request->ids, request->count, request->index);
    } else {
        map_picture_take(request);
    }
    item_names_key_take();
    goto started;

start_leave:
    transition_stop(transition);
    transition->kind = request->state;
    transition->remaining = TRANSITION_STEPS;
    goto started;

start_map_open:
    transition->kind = TRANSITION_MAP_OPEN;
    transition->remaining = TRANSITION_STEPS;
    transition->wait = MAP_PAGE_WAIT;
    transition->second_fade_on = 1;
    transition->second_fade_steps = MAP_PAGE_SECOND_FADE_STEPS;
    goto started;

start_map_close:
    transition->kind = TRANSITION_MAP_CLOSE;
    transition->remaining = TRANSITION_STEPS;
    transition->wait = MAP_PAGE_WAIT;
    transition->second_fade_on = 1;
    transition->second_fade_steps = MAP_PAGE_SECOND_FADE_STEPS;
    goto started;

start_row_change:
    page_change_from_rest = transition->remaining == 0;
    transition->kind = PAGE_ROW_CHANGE;
    transition->remaining = PAGE_HALF_MOVE_STEPS;
    transition->wait = MAP_PAGE_WAIT;
    transition->second_fade_on = 1;
    transition->second_fade_steps = MAP_PAGE_SECOND_FADE_STEPS;
    goto started;

start_tab_change:
    // @bug logic: this change skips the page_change_from_rest update in
    // list_page_step. if the previous list took focus and left the flag clear,
    // the new rows appear without sliding in
    transition->kind = PAGE_TAB_CHANGE;
    if (menu_tab != MENU_TAB_PAGELESS) {
        transition->remaining = 2 * PAGE_HALF_MOVE_STEPS;
        // @hack redundant: transition->remaining needs no barrier after
        // this store
        _ReadWriteBarrier();
    } else {
        transition->remaining = PAGE_HALF_MOVE_STEPS;
    }
    transition->wait = PAGE_PICTURE_WAIT;
    transition->busy_steps = PAGE_BUSY_STEPS;
    transition->second_fade_on = 1;
    transition->second_fade_steps = PAGE_SECOND_FADE_STEPS;
    item_names_key_take();
    goto started;

started:
    transition->steps++;
    float level;
    switch (transition->kind) {
    case TRANSITION_ENTER: {
        unsigned int elapsed = TRANSITION_STEPS - transition->remaining;
        // @hack redundant: level_again computes level a second time. away can
        // use 1.0F - level
        level = TRANSITION_FRACTION(elapsed);
        float level_again = TRANSITION_FRACTION(elapsed);
        float away = 1.0F - level_again;
        transition->fade = away;
        transition->fade_other = 1.0F - away;
        transition->offset = ROWS_IN_OFFSET - float_to_int(away * ROWS_SLIDE);
        result = 1;
        // @hack redundant: stores transition->progress before and after
        // clamping, though LEVEL_CLAMP_IN_PLACE is enough
        float kept = level;
        transition->progress = kept;
        if (kept > 1.0F) {
            kept = 1.0F;
        }
        transition->progress = kept;
        transition->progress =
            0.0F > transition->progress ? 0.0F : transition->progress;
        break;
    }
    case TRANSITION_MAP_CLOSE: {
        unsigned int elapsed = TRANSITION_STEPS - transition->remaining;
        level = TRANSITION_FRACTION(elapsed);
        transition->fade = 1.0F - level;
        transition->fade_other = level;
        transition->offset = 0;
        transition->drop = (int)(elapsed * -CAPTION_RISE_SPEED);
        transition->progress = level;
        LEVEL_CLAMP_IN_PLACE(transition->progress);
        if (transition->wait-- == 0) {
            list_pictures_take(request->ids, request->count, request->index);
        }
        if (transition->busy_steps) {
            transition->busy_steps--;
            result = 1;
        } else {
            result = 0;
        }
        break;
    }
    case PAGE_ENTER_MAP_OPEN: {
        unsigned int elapsed = TRANSITION_STEPS - transition->remaining;
        level = TRANSITION_FRACTION(elapsed);
        float away = 1.0F - level;
        transition->fade = away;
        transition->fade_other = 1.0F - away;
        transition->offset = 0;
        transition->drop =
            CAPTION_HIDDEN_Y + (int)(elapsed * CAPTION_FALL_SPEED);
        result = 1;
        transition->progress = level;
        LEVEL_CLAMP_IN_PLACE(transition->progress);
        break;
    }
    case TRANSITION_LEAVE: {
        unsigned int elapsed = TRANSITION_STEPS - transition->remaining;
        // @hack redundant: the level calculation needs no barrier before it
        _ReadWriteBarrier();
        level = elapsed * (1.0F / TRANSITION_STEPS);
        memcpy(&transition->fade, &level, sizeof(float));
        transition->fade_other = 1.0F - level;
        transition->offset =
            ROWS_IN_OFFSET - float_to_int(transition->fade * ROWS_SLIDE);
        result = 1;
        // @hack redundant: transition->progress can take level without adding 0
        // through the addend reference
        float zero;
        float &addend = zero;
        addend = 0.0F;
        transition->progress = level + zero;
        LEVEL_CLAMP_IN_PLACE(transition->progress);
        break;
    }
    case TRANSITION_MAP_OPEN: {
        unsigned int elapsed = TRANSITION_STEPS - transition->remaining;
        level = TRANSITION_FRACTION(elapsed);
        transition->fade = level;
        transition->fade_other = level;
        transition->offset = 0;
        transition->drop =
            CAPTION_HIDDEN_Y + (int)(elapsed * CAPTION_FALL_SPEED);
        transition->progress = level;
        LEVEL_CLAMP_IN_PLACE(transition->progress);
        if (transition->wait-- == 0) {
            map_picture_take(request);
        }
        if (transition->busy_steps) {
            transition->busy_steps--;
            result = 1;
        } else {
            result = 0;
        }
        break;
    }
    case PAGE_LEAVE_MAP_OPEN: {
        unsigned int elapsed = TRANSITION_STEPS - transition->remaining;
        level = TRANSITION_FRACTION(elapsed);
        transition->fade = level;
        transition->fade_other = 1.0F - level;
        transition->offset = 0;
        transition->drop = (int)(elapsed * -CAPTION_RISE_SPEED);
        result = 1;
        transition->progress = level;
        LEVEL_CLAMP_IN_PLACE(transition->progress);
        break;
    }
    case PAGE_ROW_CHANGE: {
        if (transition->wait && --transition->wait == 0) {
            page_pictures_take(request);
        }
        if (transition->busy_steps) {
            transition->busy_steps--;
            result = 1;
        } else {
            result = 0;
        }
        transition->progress = (PAGE_HALF_MOVE_STEPS - transition->remaining) *
                               (1.0F / PAGE_HALF_MOVE_STEPS);
        LEVEL_CLAMP_IN_PLACE(transition->progress);
        transition->fade = transition->wait * (1.0F / MAP_PAGE_WAIT);
        LEVEL_CLAMP_IN_PLACE(transition->fade);
        break;
    }
    case PAGE_TAB_CHANGE:
        if (menu_tab != MENU_TAB_PAGELESS) {
            unsigned int elapsed =
                2 * PAGE_HALF_MOVE_STEPS - transition->remaining;
            if (elapsed < PAGE_HALF_MOVE_STEPS) {
                transition->fade = elapsed * (1.0F / PAGE_HALF_MOVE_STEPS);
            } else {
                transition->fade = (elapsed - PAGE_HALF_MOVE_STEPS) *
                                   (1.0F / PAGE_HALF_MOVE_STEPS);
            }
            transition->progress = elapsed * (1.0F / PAGE_HALF_MOVE_STEPS);
            LEVEL_CLAMP_IN_PLACE(transition->progress);
        } else {
            unsigned int elapsed = PAGE_HALF_MOVE_STEPS - transition->remaining;
            // @bug arithmetic: leaving MENU_TAB_PAGELESS skips the outgoing
            // half, but the fade still subtracts its duration. unsigned elapsed
            // wraps until the last step. map_page_draw clamps the resulting
            // fade of about 2.4e8 to 1
            transition->fade = (elapsed - PAGE_HALF_MOVE_STEPS) *
                               (1.0F / PAGE_HALF_MOVE_STEPS);
            transition->progress = elapsed * (1.0F / PAGE_HALF_MOVE_STEPS);
        }
        if (transition->wait-- == 0) {
            page_pictures_take(request);
        }
        if (transition->busy_steps) {
            transition->busy_steps--;
            result = 1;
        } else {
            result = 0;
        }
        break;
    default:
        if (page_record_pending) {
            list_page_choice_settled = list_page_choice;
            page_record_pending = 0;
            list_page_request = *request;
        }
        break;
    }
    if (transition->kind) {
        if (transition->remaining) {
            transition->remaining--;
        } else {
            int kind = transition->kind;
            if (kind == TRANSITION_LEAVE || kind == TRANSITION_MAP_OPEN ||
                kind == PAGE_LEAVE_MAP_OPEN) {
                // the fields stay as the move left them. after a leave they
                // keep the page out of sight
                transition->kind = 0;
                transition->steps = 0;
                return 0;
            }
            // map_page_draw may still count the second fade down
            short fade_steps = transition->second_fade_steps;
            short fading = transition->second_fade_on;
            transition_stop(transition);
            transition->second_fade_on = fading;
            transition->second_fade_steps = fade_steps;
            return 0;
        }
    }
    return result;
}

int maps_page_step_draw(PageRequest *request)
{
    int result = map_page_step(&maps_page_transition, request);
    if (!menu_page_focused) {
        draw_list_color_scale = PAGE_UNFOCUSED_SCALE;
    }
    switch (request->choice) {
    case INVENTORY_CHOICE_MAPS: {
        list_page_tabs_draw(&maps_page_transition, request);
        list_rows_draw(&maps_page_transition, request);
        ItemViewRequest view;
        view.transition_kind = request->state;
#ifdef NGB_ARM64
        // no page sets view_choice. the list is no shop list and no card
        view.kind = view.choice = request->choice;
#else
        view.choice = request->view_choice;
#endif
        view.mode = request->mode;
        view.item = request->ids[request->index];
        view.item_before = item_shown;
        // @bug uninitialized: view.kind is unset. if it happens to name a
        // shop list, the view skips its slide in or out
        item_view_step_draw(&view);
        break;
    }
    case INVENTORY_CHOICE_MAP_ALT:
    case INVENTORY_CHOICE_MAP:
        map_page_draw(request);
        if (!menu_page_focused) {
            draw_list_color_scale = 1.0F;
        }
        return result;
    }
    if (!menu_page_focused) {
        draw_list_color_scale = 1.0F;
    }
    return result;
}

// the shade over the left, right and bottom edges of the screen. each fades out
// from its edge inwards
#define EDGE_SHADE 0x80000000
#define EDGE_SHADE_ORDER 0x1cd
#define SIDE_SHADE_WIDTH 200
#define RIGHT_SHADE_X 520
#define FOOT_SHADE_Y 380
#define FOOT_SHADE_HEIGHT 100

#define MAP_HINT_TEXT_ID 0x40
#define MAP_FROM_STAGE_HINT_TEXT_ID 0x41
#define HINT_X 56
#define HINT_Y 423
#define HINT_SCALE 0.75F
#define HINT_ORDER 0x1ce

// the caption: a line across its top, a band under that with the map's name,
// and an end piece at each side. the right one has the map's number and how
// many there are. each place is at rest, in pixels
#define CAPTION_TOP_IMAGE 0x1ee
#define CAPTION_TOP_LEFT_STRETCH 171.5F
#define CAPTION_TOP_RIGHT_STRETCH 172.5F
#define CAPTION_TOP_RIGHT_X 375
#define CAPTION_TOP_MIDDLE_IMAGE 0x1ef
#define CAPTION_TOP_MIDDLE_X 343
#define CAPTION_TOP_Y 29
#define CAPTION_TOP_ORDER 0x1ce
#define CAPTION_BAND_COLOR 0x800c0019 // at its foot. its top is clear
#define CAPTION_BAND_Y 35
#define CAPTION_BAND_WIDTH 720
#define CAPTION_BAND_HEIGHT 27
#define CAPTION_BAND_ORDER 0x1d0
#define CAPTION_LEFT_IMAGE 0x1ec
#define CAPTION_RIGHT_IMAGE 0x1ed
#define CAPTION_RIGHT_X 668
#define CAPTION_ENDS_Y 18
#define CAPTION_ENDS_ORDER 0x1d1
// the names of the map pictures, in the order of map_images
#define MAP_PICTURE_NAME_TEXT_ID (0x11 << TEXT_GROUP_SHIFT)
#define CAPTION_NAME_SCALE 1.24F
#define CAPTION_NAME_WIDTH 460.0F // the widest it is drawn
#define CAPTION_NAME_ORDER 0x1cf
#define CAPTION_NUMBER_IMAGE 0x1eb // behind the numbers
#define CAPTION_NUMBER_BACK_X 597
#define CAPTION_NUMBER_BACK_DROP 7 // below CAPTION_ENDS_Y
#define CAPTION_NUMBER_X 629
#define CAPTION_NUMBER_Y 46
#define CAPTION_SEPARATOR_X 637
#define CAPTION_SEPARATOR_Y 36
#define CAPTION_SEPARATOR_SCALE 1.25F
#define CAPTION_COUNT_X 653
#define CAPTION_COUNT_Y 51
#define CAPTION_NUMBER_ALPHA 0.75F
#define CAPTION_NUMBER_ORDER 0x1d0

// draw the map under its caption and its hint. until the pictures are loaded
// the map takes the transition's fade, and then it fades in. it returns 0
int map_page_draw(const PageRequest *request)
{
    if (!menu_page_focused) {
        draw_list_color_scale = PAGE_UNFOCUSED_SCALE;
    }
    float fade;
    if (maps_page_transition.second_fade_on) {
        if (maps_page_transition.wait <= 0 && !load_queue_busy_inline()) {
            float level = maps_page_transition.second_fade_steps *
                          (1.0F / MAP_PAGE_SECOND_FADE_STEPS);
            LEVEL_CLAMP_IN_PLACE(level);
            fade = 1.0F - level;
            if (maps_page_transition.second_fade_steps-- == 0) {
                maps_page_transition.second_fade_on = 0;
                maps_page_transition.second_fade_steps = 0;
            }
        } else {
            fade = maps_page_transition.fade;
        }
    } else {
        fade = 1.0F;
    }
    LEVEL_CLAMP_IN_PLACE(fade);
    Panel panel;
    panel.x = 0;
    panel.y = 0;
    panel.width = SIDE_SHADE_WIDTH;
    panel.height = present_parameters.BackBufferHeight;
    panel.blend = QUAD_BLEND_ALPHA;
    panel.outline = 0;
    panel.color = EDGE_SHADE;
    panel.color_top_right = 0;
    panel.color_bottom_left = EDGE_SHADE;
    panel.color_bottom_right = 0;
    panel.blended = 1;
    panel.order = EDGE_SHADE_ORDER;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel_queue(&panel);
    // @hack redundant: sets every panel field again for the right and foot
    // shades and the caption's band, though setting those that change is enough
    panel.x = RIGHT_SHADE_X;
    panel.y = 0;
    panel.width = SIDE_SHADE_WIDTH;
    panel.height = present_parameters.BackBufferHeight;
    panel.blend = QUAD_BLEND_ALPHA;
    panel.outline = 0;
    panel.color = 0;
    panel.color_top_right = EDGE_SHADE;
    panel.color_bottom_left = 0;
    panel.color_bottom_right = EDGE_SHADE;
    panel.blended = 1;
    panel.order = EDGE_SHADE_ORDER;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel_queue(&panel);
    panel.x = 0;
    panel.y = FOOT_SHADE_Y;
    panel.width = present_parameters.BackBufferWidth;
    panel.height = FOOT_SHADE_HEIGHT;
    panel.blend = QUAD_BLEND_ALPHA;
    panel.outline = 0;
    panel.color = 0;
    panel.color_top_right = 0;
    panel.color_bottom_left = EDGE_SHADE;
    panel.color_bottom_right = EDGE_SHADE;
    panel.blended = 1;
    panel.order = EDGE_SHADE_ORDER;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel_queue(&panel);
#ifdef NGB_ARM64
    ngb::KeptShape shape(ngb::KeptShape::middle);
#endif
    Label label;
    if (request->choice != INVENTORY_CHOICE_MAP) {
        label_init(&label, text_for(PICK_PROMPT_TEXT_ID, text_language), HINT_X,
                   HINT_Y, HINT_ORDER, FONT_OTHER);
        label.scale_x = label.scale_y = HINT_SCALE;
        label.alpha = maps_page_transition.fade_other;
        label_draw(&label);
    } else {
        label_init(&label,
                   (request->kinds[request->index] != ROW_KIND_MAP_FROM_STAGE
                        ? text_for(MAP_HINT_TEXT_ID, text_language)
                        : text_for(MAP_FROM_STAGE_HINT_TEXT_ID, text_language)),
                   HINT_X, HINT_Y, HINT_ORDER, FONT_OTHER);
        label.scale_x = label.scale_y = HINT_SCALE;
        label.alpha = maps_page_transition.fade_other;
        label_draw(&label);
    }
#ifdef NGB_ARM64
    shape.off();
#endif
    Sprite sprite;
    short y = maps_page_transition.drop + CAPTION_TOP_Y;
    sprite_init(&sprite, CAPTION_TOP_IMAGE, 0, y, CAPTION_TOP_ORDER);
    sprite.scale_x = CAPTION_TOP_LEFT_STRETCH;
    sprite_queue(&sprite);
    sprite_init(&sprite, CAPTION_TOP_IMAGE, CAPTION_TOP_RIGHT_X, y,
                CAPTION_TOP_ORDER);
    sprite.scale_x = CAPTION_TOP_RIGHT_STRETCH;
    sprite_queue(&sprite);
    sprite_init(&sprite, CAPTION_TOP_MIDDLE_IMAGE, CAPTION_TOP_MIDDLE_X, y,
                CAPTION_TOP_ORDER);
    sprite_queue(&sprite);
    panel.x = 0;
    panel.y = maps_page_transition.drop + CAPTION_BAND_Y;
    panel.width = CAPTION_BAND_WIDTH;
    panel.height = CAPTION_BAND_HEIGHT;
    panel.blend = QUAD_BLEND_ALPHA;
    panel.outline = 0;
    panel.color = 0;
    panel.color_top_right = 0;
    panel.color_bottom_left = CAPTION_BAND_COLOR;
    panel.color_bottom_right = CAPTION_BAND_COLOR;
    panel.blended = 1;
    panel.order = CAPTION_BAND_ORDER;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel_queue(&panel);
    y = maps_page_transition.drop + CAPTION_ENDS_Y;
    sprite_init(&sprite, CAPTION_LEFT_IMAGE, 0, y, CAPTION_ENDS_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, CAPTION_RIGHT_IMAGE, CAPTION_RIGHT_X, y,
                CAPTION_ENDS_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, CAPTION_NUMBER_IMAGE, CAPTION_NUMBER_BACK_X,
                y + CAPTION_NUMBER_BACK_DROP, CAPTION_NUMBER_ORDER);
    sprite_queue(&sprite);
    const char *text = text_for(
        MAP_PICTURE_NAME_TEXT_ID | request->ids[request->index], text_language);
    if (text) {
        Vector box;
        y = maps_page_transition.drop + CAPTION_BAND_Y;
        label_init(&label, text, SCREEN_MIDDLE_X, y, CAPTION_NAME_ORDER,
                   menu_font);
        label.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_START);
        label.scale_x = label.scale_y = CAPTION_NAME_SCALE;
        label_measure(&box, &label);
        if (box.z > CAPTION_NAME_WIDTH) {
            label.scale_x = (CAPTION_NAME_WIDTH / box.z) * label.scale_x;
        }
        label_draw(&label);
    }
    // @hack redundant: the numbers' scales and the separator's anchor set to
    // what label_init gave them
    char number[256];
    y = maps_page_transition.drop + CAPTION_NUMBER_Y;
    sprintf(number, ROW_NUMBER_FORMAT_TEXT, request->index + 1);
    label_init(&label, number, CAPTION_NUMBER_X, y, CAPTION_NUMBER_ORDER,
               FONT_OTHER);
    label.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    label.scale_x = label.scale_y = 1.0F;
    label.alpha = CAPTION_NUMBER_ALPHA;
    label_draw(&label);
    y = maps_page_transition.drop + CAPTION_SEPARATOR_Y;
    label_init(&label, ROW_NUMBER_SEPARATOR_TEXT, CAPTION_SEPARATOR_X, y,
               CAPTION_NUMBER_ORDER, FONT_OTHER);
    label.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    label.scale_x = label.scale_y = CAPTION_SEPARATOR_SCALE;
    label.alpha = CAPTION_NUMBER_ALPHA;
    label_draw(&label);
    sprintf(number, ROW_NUMBER_FORMAT_TEXT, request->count);
    y = maps_page_transition.drop + CAPTION_COUNT_Y;
    label_init(&label, number, CAPTION_COUNT_X, y, CAPTION_NUMBER_ORDER,
               FONT_OTHER);
    label.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    label.scale_x = label.scale_y = 1.0F;
    label.alpha = CAPTION_NUMBER_ALPHA;
    label_draw(&label);
    // @hack redundant: alpha * fade calculated again after the clamp
    float alpha = maps_page_transition.fade_other;
    float alpha_scale = alpha * fade;
    LEVEL_CLAMP_IN_PLACE(alpha_scale);
    draw_list_alpha_scale = alpha_scale;
    map_view_alpha = alpha * fade;
    map_view_update();
    map_view_draw();
    // show the player marker only on the map for the current area
    if (mark_box_current == map_view.picture_index) {
        map_marker_draw();
    }
    draw_list_alpha_scale = 1.0F;
    if (!menu_page_focused) {
        draw_list_color_scale = 1.0F;
    }
    return 0;
}
