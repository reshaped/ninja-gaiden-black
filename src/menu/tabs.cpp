// the inventory's tabs. they slide in and out with the page, and the status
// header follows the cursor onto MENU_TAB_USABLE

#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "hud/hud.h"
#include "hud/life_meter.h"
#include "item/table.h"
#include "math/float.h"
#include "math/vector.h"
#include "menu/inventory.h"
#include "menu/item_view.h"
#include "menu/pages.h"
#include "menu/status.h"
#include "menu/tabs.h"
#include "menu/transition.h"
#include "render/graphics.h"
#include "render/quad.h"
#include "ui/draw_list.h"
#include "ui/sprite.h"
#include "menu/tabs/values.inc"

// the status header's rise above its place while its tab is away, in pixels
#define STATUS_HEADER_RISE 40
#define TABS_HIDDEN_Y (-300) // the drop that hides the tabs, in pixels
#define TABS_SLIDE_SPEED 20.0F // in or out, in pixels a step

// the tabs' places, in pixels, with the cursor on the first. a spacing and a
// gap follow it, and a narrower spacing and a gap follow each of the rest
int menu_tab_x_start = MENU_TAB_X_START_INITIAL;
short menu_tab_y = MENU_TAB_Y_INITIAL; // the tabs' middle
short menu_tab_spacing = MENU_TAB_SPACING_INITIAL;
int menu_tab_gap = MENU_TAB_GAP_INITIAL;
#define NARROW_SPACING_SCALE 0.8F

unsigned short list_page_choice_settled;

// the tab the request asked for, which menu_tab takes once the tabs settle
unsigned short menu_tab_asked;

unsigned short menu_tab;

unsigned short item_shown;

void menu_tabs_reset(MenuTabs *tabs)
{
    transition_stop(&tabs->transition);
    tabs->glow = 0;
    tabs->slide_left = 0;
    tabs->unk_36 = 0;
    tabs->offset_y = 0;
    tabs->fade = 0.0F;
    tabs->darkness = 0.0F;
    int x = menu_tab_x_start;
    for (short i = 0; i < MENU_TABS_MAX; i++) {
        tabs->tab_x[i] = x;
        x += (int)(menu_tab_spacing * (i > 0 ? NARROW_SPACING_SCALE : 1.0F)) +
             menu_tab_gap;
    }
}

void transition_stop(Transition *transition)
{
    transition->remaining = 0;
    transition->steps = 0;
    transition->fade = 0.0F;
    transition->progress = 0.0F;
    transition->fade_other = 1.0F;
    transition->offset = 0;
    transition->drop = 0;
    transition->kind = 0;
    transition->unk_1e = 0;
    transition->wait = 0;
    transition->busy_steps = 0;
    transition->second_fade_steps = 0;
    transition->second_fade_on = 0;
}

// steps between hud_level reaching zero and the tabs finishing their exit
#define HUD_LEVEL_FALL_LEAD 4

// start the move request asks for, and take a step of the move under way. it
// returns 1 while the tabs move in or out, and 0 on the step the move ends
int menu_tabs_step(MenuTabs *tabs, PageRequest *request)
{
    int moving = 0;
    menu_tabs_request_asked = request->state;
    menu_tab_asked = request->index;
    if (request->index == MENU_TAB_PAGELESS) {
        item_shown = ITEM_NONE;
    }
    switch (request->state) {
    case TRANSITION_ENTER:
    case MENU_TABS_ENTER_HIDDEN:
        menu_tabs_reset(tabs);
        menu_tab_page_reset(request->index);
        tabs->transition.kind = request->state;
        tabs->transition.remaining = MENU_TABS_MOVE_STEPS;
        tabs->transition.fade = 1.0F;
        // @hack redundant: the next three stores, which change nothing
        tabs->fade = 0.0F;
        tabs->darkness = 0.0F;
        menu_tab_asked = request->index;
        menu_tab = request->index;
        if (request->index == MENU_TAB_USABLE) {
            hud_level_rise(tabs->transition.remaining);
        } else {
            tabs->offset_y = -STATUS_HEADER_RISE;
        }
        break;
    case TRANSITION_LEAVE:
    case MENU_TABS_LEAVE_HIDDEN:
        tabs->transition.kind = request->state;
        tabs->transition.remaining = MENU_TABS_MOVE_STEPS;
        tabs->fade = 1.0F;
        tabs->darkness = 1.0F;
        if (request->index == MENU_TAB_USABLE) {
            hud_level_fall(tabs->transition.remaining - HUD_LEVEL_FALL_LEAD);
        }
        life_meter_reset();
        break;
    case TRANSITION_MAP_CLOSE:
        tabs->transition.kind = TRANSITION_MAP_CLOSE;
        tabs->transition.remaining = MENU_TABS_MOVE_STEPS;
        tabs->transition.fade = 1.0F;
        break;
    case TRANSITION_MAP_OPEN:
        tabs->transition.kind = TRANSITION_MAP_OPEN;
        tabs->transition.remaining = MENU_TABS_MOVE_STEPS;
        break;
    case MENU_TABS_SLIDE:
        tabs_change_from_rest = tabs->transition.remaining == 0;
        tabs->transition.kind = MENU_TABS_SLIDE;
        menu_tab_page_reset(request->index_before);
        life_meter_reset();
        break;
    case MENU_TABS_CHANGE:
        tabs_change_from_rest = tabs->transition.remaining == 0;
        tabs->transition.kind = MENU_TABS_CHANGE;
        tabs->transition.remaining = TRANSITION_STEPS;
        menu_tab_page_reset(request->index_before);
        if (request->index == MENU_TAB_USABLE) {
            hud_level_rise(tabs->transition.remaining);
        } else if ((request->index == MENU_TAB_NINPO ||
                    request->index == MENU_TAB_CARDS) &&
                   request->index_before == MENU_TAB_USABLE) {
            hud_level_fall(tabs->transition.remaining);
        }
        life_meter_reset();
        break;
    }
    switch (tabs->transition.kind) {
    case TRANSITION_ENTER: {
        unsigned int elapsed =
            MENU_TABS_MOVE_STEPS - tabs->transition.remaining;
        float away = 1.0F - elapsed * (1.0F / MENU_TABS_MOVE_STEPS);
        tabs->transition.fade = away;
        tabs->transition.fade_other = 1.0F - away;
        moving = 1;
        if (request->index == MENU_TAB_NINPO) {
            tabs->fade = tabs->transition.fade_other;
        } else {
            tabs->fade = 0.0F;
        }
        tabs->transition.drop =
            TABS_HIDDEN_Y + (int)(elapsed * TABS_SLIDE_SPEED);
        break;
    }
    case MENU_TABS_ENTER_HIDDEN:
        tabs->transition.fade =
            1.0F - (MENU_TABS_MOVE_STEPS - tabs->transition.remaining) *
                       (1.0F / MENU_TABS_MOVE_STEPS);
        tabs->transition.fade_other = 1.0F - tabs->transition.fade;
        tabs->fade = 0.0F;
        tabs->transition.drop = TABS_HIDDEN_Y;
        moving = 1;
        break;
    case TRANSITION_LEAVE: {
        unsigned int elapsed =
            MENU_TABS_MOVE_STEPS - tabs->transition.remaining;
        tabs->transition.fade_other =
            1.0F - elapsed * (1.0F / MENU_TABS_MOVE_STEPS);
        moving = 1;
        if (request->index == MENU_TAB_NINPO) {
            tabs->fade = tabs->transition.fade_other;
        } else {
            tabs->fade = 0.0F;
        }
        tabs->transition.drop = (int)(elapsed * -TABS_SLIDE_SPEED);
        break;
    }
    case MENU_TABS_LEAVE_HIDDEN:
        tabs->transition.fade_other =
            1.0F - (MENU_TABS_MOVE_STEPS - tabs->transition.remaining) *
                       (1.0F / MENU_TABS_MOVE_STEPS);
        tabs->fade = 0.0F;
        tabs->transition.drop = TABS_HIDDEN_Y;
        moving = 1;
        break;
    case TRANSITION_MAP_CLOSE: {
        unsigned int elapsed =
            MENU_TABS_MOVE_STEPS - tabs->transition.remaining;
        float away = 1.0F - elapsed * (1.0F / MENU_TABS_MOVE_STEPS);
        tabs->transition.fade = away;
        tabs->transition.fade_other = 1.0F - away;
        tabs->transition.drop =
            TABS_HIDDEN_Y + (int)(elapsed * TABS_SLIDE_SPEED);
        moving = 1;
        break;
    }
    case TRANSITION_MAP_OPEN: {
        unsigned int elapsed =
            MENU_TABS_MOVE_STEPS - tabs->transition.remaining;
        tabs->transition.fade_other =
            1.0F - elapsed * (1.0F / MENU_TABS_MOVE_STEPS);
        tabs->transition.drop = (int)(elapsed * -TABS_SLIDE_SPEED);
        moving = 1;
        break;
    }
    case MENU_TABS_SLIDE:
        // @hack redundant: moving set to the 0 it holds
        moving = 0;
        tabs->transition.fade = TRANSITION_PROGRESS(&tabs->transition);
        // the slide sets no steps. from rest it ends on its first step
        for (int i = 0; i < request->items; i++) {
            float dx;
            float spacing = menu_tab_spacing;
            // @hack type: casts menu_tab_gap to short for gap. the int can
            // convert straight to float
            float gap = (short)menu_tab_gap;
            bool whole = request->index_before == i || request->index == i;
            if (whole) {
                if (tabs->slide_left) {
                    dx = -((gap + spacing) * (1.0F / TRANSITION_STEPS));
                } else {
                    dx = (gap + spacing) * (1.0F / TRANSITION_STEPS);
                }
            } else {
                if (tabs->slide_left) {
                    dx = -((spacing * NARROW_SPACING_SCALE + gap) *
                           (1.0F / TRANSITION_STEPS));
                } else {
                    dx = (spacing * NARROW_SPACING_SCALE + gap) *
                         (1.0F / TRANSITION_STEPS);
                }
            }
            tabs->tab_x[i] += (int)dx;
        }
        break;
    case MENU_TABS_CHANGE: {
        // the status header moves only on a change from rest. it is drawn only
        // on its own tab, so its fade out never shows
        float progress = TRANSITION_PROGRESS(&tabs->transition);
        tabs->transition.fade = progress;
        if (tabs_change_from_rest) {
            if (request->index == MENU_TAB_USABLE) {
                tabs->transition.fade_other = progress;
                tabs->darkness = progress;
                tabs->offset_y = float_to_int(progress * STATUS_HEADER_RISE) -
                                 STATUS_HEADER_RISE;
            } else if ((request->index == MENU_TAB_NINPO ||
                        request->index == MENU_TAB_CARDS) &&
                       list_page_choice_settled == INVENTORY_CHOICE_USABLE) {
                tabs->transition.fade_other = 1.0F - progress;
                tabs->darkness = 1.0F - progress;
                tabs->offset_y = -float_to_int(progress * STATUS_HEADER_RISE);
            }
            if (request->index == MENU_TAB_NINPO) {
                tabs->fade = tabs->transition.fade;
            } else if ((request->index == MENU_TAB_EQUIP ||
                        request->index == MENU_TAB_USABLE) &&
                       list_page_choice_settled == INVENTORY_CHOICE_SLOT_2) {
                tabs->fade = 1.0F - tabs->transition.fade;
            }
        } else {
            if (request->index == MENU_TAB_USABLE) {
                tabs->offset_y = 0;
                tabs->darkness = 1.0F;
                hud_level = 1.0F;
            } else {
                tabs->offset_y = -STATUS_HEADER_RISE;
                tabs->darkness = 0.0F;
                hud_level = 0.0F;
            }
            hud_level_timer.state = FADE_TIMER_REST;
            hud_level_timer.length = 0;
            hud_level_timer.left = 0;
            if (request->index == MENU_TAB_NINPO) {
                tabs->fade = 1.0F;
            } else {
                tabs->fade = 0.0F;
            }
        }
        // @hack redundant: moving set to the 0 it holds
        moving = 0;
        break;
    }
    default:
        menu_tabs_request_settled = menu_tabs_request_asked;
        menu_tab = menu_tab_asked;
        break;
    }
    if (tabs->transition.kind) {
        if (tabs->transition.remaining) {
            tabs->transition.remaining--;
        } else {
            if (tabs->transition.kind == TRANSITION_LEAVE ||
                tabs->transition.kind == TRANSITION_MAP_OPEN ||
                tabs->transition.kind == MENU_TABS_ENTER_HIDDEN ||
                tabs->transition.kind == MENU_TABS_LEAVE_HIDDEN) {
                tabs->transition.kind = 0;
            } else {
                transition_stop(&tabs->transition);
            }
            return 0;
        }
    }
    return moving;
}

// shift the tabs after the first, through the selected one, by this fraction of
// menu_tab_spacing. keep a full spacing after the selected tab and narrow the
// others
#define TAB_SHIFT (-0.2)

#define TABS_LEFT_IMAGE 0x16f
#define TABS_RIGHT_IMAGE 0x170
#define TABS_BACK_IMAGE 0x171
#define TABS_BACK_TOP_IMAGE 0x172
#define TABS_BACK_BOTTOM_IMAGE 0x173

#define TABS_BAND_ORDER 0x1cb
#define TABS_BACK_ORDER 0x1cc
#define TAB_ORDER 0x1cd
#define TAB_CURSOR_ORDER 0x1ce
#define TABS_SIDES_ORDER 0x1d6

int menu_tabs_step_draw(PageRequest *request)
{
#ifdef NGB_ARM64
    ngb::KeptShape shape(ngb::KeptShape::middle);
#endif
    int tab_images[MENU_TABS_MAX] = {0x17b, 0x17a, 0x178, 0x17c, 0x179, 0x177};
    int cursor_images[MENU_TABS_MAX] = {0x181, 0x180, 0x17e,
                                        0x182, 0x17f, 0x17d};
    MenuTabs *tabs = &menu_tabs;
    int moving = menu_tabs_step(tabs, request);
    tabs->glow++;
    menu_page_focused_before = menu_page_focused;
    menu_page_focused = 0;
    for (unsigned int i = 0; i < request->items; i++) {
        if (request->kinds[i] == ROW_KIND_FOCUSED) {
            menu_page_focused = 1;
        }
    }
    if (request->index == MENU_TAB_PAGELESS) {
        list_has_rows = 0;
    }
    Sprite sprite;
    short y = tabs->transition.drop + 44;
    sprite_init(&sprite, TABS_LEFT_IMAGE, 52, y, TABS_SIDES_ORDER);
    sprite.alpha = 0.85F;
    if (!tabs_sides_lit) {
        sprite.shade = 0.4F;
    }
    sprite_queue(&sprite);
    sprite_init(&sprite, TABS_RIGHT_IMAGE, 636, y, TABS_SIDES_ORDER);
    sprite.alpha = 0.85F;
    if (!tabs_sides_lit) {
        sprite.shade = 0.4F;
    }
    sprite_queue(&sprite);
    tabs_sides_lit = 1;
    short back_y = tabs->transition.drop + 22;
#ifdef NGB_ARM64
    shape.off();
#endif
    sprite_init(&sprite, TABS_BACK_IMAGE, 0, back_y - 4, TABS_BACK_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, TABS_BACK_TOP_IMAGE, 255, back_y + 10,
                TABS_BACK_ORDER);
    sprite.scale_x = 1.8125F;
    sprite_queue(&sprite);
    sprite_init(&sprite, TABS_BACK_BOTTOM_IMAGE, 255, back_y + 74,
                TABS_BACK_ORDER);
    sprite.scale_x = 1.8125F;
    sprite_queue(&sprite);
    // a white band across the screen behind the tabs, clear at its top right
    Vector white = {255.0F, 255.0F, 255.0F, 128.0F};
    Panel panel;
    panel.y = tabs->transition.drop + 10;
    panel.x = 0;
    panel.width = present_parameters.BackBufferWidth;
    panel.height = 23;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel.blend = QUAD_BLEND_ALPHA;
    panel.outline = 0;
    panel.color_top_right = 0xffffff;
    unsigned int band = color_from_vector(&white);
    panel.color_bottom_left = band;
    panel.color_bottom_right = band;
    panel.blended = 1;
    panel.color = band;
    panel.order = TABS_BAND_ORDER;
    panel_queue(&panel);
#ifdef NGB_ARM64
    shape.about(ngb::KeptShape::middle);
#endif
    short tabs_y = tabs->transition.drop + menu_tab_y;
    for (unsigned int i = 0; i < request->items; i++) {
        float scale;
        float shade = 1.0F;
        int offset = 0;
        if (request->index == i) {
            scale = 1.0F;
            // @hack redundant: shade set to the 1 it holds
            shade = 1.0F;
        } else {
            scale = 0.85F;
            if (menu_page_focused) {
                shade = 0.6F;
            }
        }
        if (i > 0 && request->index >= i) {
            // @hack type: TAB_SHIFT uses double in place of float
            offset = (int)(menu_tab_spacing * TAB_SHIFT);
        }
        sprite_init(&sprite, tab_images[i], tabs->tab_x[i] + offset, tabs_y,
                    TAB_ORDER);
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        sprite.shade = shade;
        sprite.scale_x = sprite.scale_y = scale;
        sprite_queue(&sprite);
        // the cursor's mark lies over its tab until the page takes the focus
        if (!menu_page_focused && request->index == i) {
            sprite_init(&sprite, cursor_images[i], tabs->tab_x[i] + offset,
                        tabs_y, TAB_CURSOR_ORDER);
            // @hack redundant: alpha set to the 1 sprite_init gives it
            sprite.alpha = 1.0F;
            sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
            sprite.scale_x = sprite.scale_y = scale;
            sprite_queue(&sprite);
        }
    }
#ifdef NGB_ARM64
    shape.off();
#endif
    if (request->index == MENU_TAB_USABLE) {
        moving |= menu_status_step_draw(tabs, request);
    }
    return moving;
}
