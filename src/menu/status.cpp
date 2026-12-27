// small inventory tabs, status header and pictures for the rows near the cursor

#include <d3d8types.h>
#include <math.h>
#include <string.h>
#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "character/info.h"
#include "game/boot.h"
#include "game/frame.h"
#include "hud/life_meter.h"
#include "item/table.h"
#include "math/float.h"
#include "math/float_quotient.h"
#include "math/scalar.h"
#include "math/vector.h"
#include "menu/inventory.h"
#include "menu/item_view.h"
#include "menu/list_page.h"
#include "menu/pages.h"
#include "menu/status.h"
#include "menu/style.h"
#include "menu/tabs.h"
#include "menu/transition.h"
#include "menu/tween.h"
#include "render/color.h"
#include "render/graphics.h"
#include "render/quad.h"
#include "save/saved_game.h"
#include "system/compiler.h"
#include "text/texts.h"
#include "ui/bank_slots.h"
#include "ui/digits.h"
#include "ui/draw_list.h"
#include "ui/label.h"
#include "ui/sprite.h"

#define BACK_ORDER 0x1c0
#define MIDDLE_ORDER 0x1c1
#define FRONT_ORDER 0x1c2

// the right end of the tabs' backing with no slide, in pixels
short list_tabs_reach_drawn = 0; // at the last draw
// the reach before a tab change or a list change that gave the page focus
short list_tabs_reach_before = 0;
short list_tabs_slide = 0; // in pixels, 0 or less

Sprite gauge_raise_flash;

Sprite gauge_raise_sprite;

// the share of the backing off the screen at level, which eases out
static inline float list_tabs_outside(float level)
{
    float outside = level_clamp(1.0F - level);
    return (outside * outside) * (outside * outside);
}

#define TABS 3 // the most over a list

#define SLOT_0_TAB_TEXT_ID 0x4b
#define SLOT_1_TAB_TEXT_ID 0x4c
#define SLOT_7_TAB_TEXT_ID 0x4d
#define SLOT_7_TAB_DIFFICULTY_0_TEXT_ID 0x4e
#define DESCRIBED_TAB_TEXT_ID 0x4f
#define CHAPTER_TAB_TEXT_ID 0x51
#define TITLE_TAB_TEXT_ID 0x52

// in pixels
#define TABS_LEFT 101
#define TAB_GAP 20
#define TABS_Y 137 // the middle of the texts
#define TABS_END_WIDTH 64 // of the backing's right end

// the backing is stretched from the screen's left edge
#define TABS_BACKING_IMAGE 0x187
#define TABS_BACKING_END_IMAGE 0x186
#define TABS_BACKING_WIDTH 16.0F
#define TABS_BACKING_Y 120

// the glow is stretched over the open tab's text
#define TAB_GLOW_IMAGE 0xba
#define TAB_GLOW_WIDTH 80.0F
#define TAB_GLOW_HEIGHT 32.0F

void list_page_tabs_draw(const Transition *transition,
                         const PageRequest *request)
{
#ifdef NGB_ARM64
    const ngb::KeptShape shape(ngb::KeptShape::left);
#endif
    unsigned short choices[TABS];
    // @hack redundant: a fourth id, which nothing reads or writes
    int text_ids[TABS + 1];
    unsigned short count;
    int extra_width = 0; // of the backing, as it slides out
    float fade = 1.0F;
    float glow = pulse_between(menu_steps, steps_per_second, 51, 255);
    switch (request->choice) {
    case INVENTORY_CHOICE_SLOT_0:
    case INVENTORY_CHOICE_SLOT_1:
    case INVENTORY_CHOICE_SLOT_7:
        count = TABS;
        choices[0] = INVENTORY_CHOICE_SLOT_0;
        choices[1] = INVENTORY_CHOICE_SLOT_1;
        choices[2] = INVENTORY_CHOICE_SLOT_7;
        text_ids[0] = SLOT_0_TAB_TEXT_ID;
        text_ids[1] = SLOT_1_TAB_TEXT_ID;
        text_ids[2] = saved_game.difficulty ? SLOT_7_TAB_TEXT_ID
                                            : SLOT_7_TAB_DIFFICULTY_0_TEXT_ID;
        break;
    // @hack redundant: the usable list matches the default case
    case INVENTORY_CHOICE_USABLE:
        count = 0;
        break;
    case INVENTORY_CHOICE_DESCRIBED:
    case INVENTORY_CHOICE_TECHNIQUES:
    case INVENTORY_CHOICE_CHAPTER:
    case INVENTORY_CHOICE_TITLE:
        count = TABS;
        choices[0] = INVENTORY_CHOICE_DESCRIBED;
        choices[1] = INVENTORY_CHOICE_CHAPTER;
        choices[2] = INVENTORY_CHOICE_TITLE;
        text_ids[0] = DESCRIBED_TAB_TEXT_ID;
        text_ids[1] = CHAPTER_TAB_TEXT_ID;
        text_ids[2] = TITLE_TAB_TEXT_ID;
        break;
    default:
        count = 0;
        break;
    }
    float scale = language == LANGUAGE_JAPANESE ? 1.0F : 0.7F;
    short reach; // a slide of -reach takes the backing off the screen
    Sprite sprite;
    Label label;
    Vector box;
    if (count) {
        reach = TABS_LEFT + TABS_END_WIDTH - TAB_GAP;
        for (int i = 0; i < count; i++) {
            const char *text = text_for(text_ids[i], text_language);
            if (text) {
                label_init(&label, text, 0, 0, MIDDLE_ORDER, menu_font);
                label.scale_x = scale;
                label_measure(&box, &label);
                reach += float_to_int(box.z);
            }
            reach += TAB_GAP;
        }
    } else {
        reach = TABS_LEFT + TABS_END_WIDTH;
    }
    if (request->state == PAGE_TAB_CHANGE) {
        list_tabs_reach_before = list_tabs_reach_drawn;
    }
    switch (transition->kind) {
    case TRANSITION_ENTER:
    case TRANSITION_MAP_CLOSE: {
        float outside = list_tabs_outside(transition->fade_other);
        if (count) {
            list_tabs_slide = -float_to_int(reach * outside);
        } else {
            list_tabs_slide = -reach;
        }
        break;
    }
    // @hack redundant: the arm above written again
    case TRANSITION_LEAVE:
    case TRANSITION_MAP_OPEN: {
        float outside = list_tabs_outside(transition->fade_other);
        if (count) {
            list_tabs_slide = -float_to_int(reach * outside);
        } else {
            list_tabs_slide = -reach;
        }
        break;
    }
    case PAGE_TAB_CHANGE:
        // @hack redundant: both arms take the same outside and fade, and with
        // tabs the same slide
        if (menu_tab != MENU_TAB_PAGELESS) {
            float outside = list_tabs_outside(transition->progress);
            fade = transition->progress;
            if (count) {
                list_tabs_slide = -float_to_int(reach * outside);
            } else {
                // @hack spelling: ABS(reach - list_tabs_reach_before) > 0
                // spells out the test reach != list_tabs_reach_before
                if (ABS(reach - list_tabs_reach_before) > 0) {
                    extra_width = -float_to_int(
                        (reach - list_tabs_reach_before) * outside);
                    list_tabs_slide = -float_to_int(list_tabs_reach_before *
                                                    transition->progress);
                }
            }
        } else {
            float outside = list_tabs_outside(transition->progress);
            fade = transition->progress;
            if (count) {
                list_tabs_slide = -float_to_int(reach * outside);
            } else {
                list_tabs_slide = -reach;
            }
        }
        break;
    case PAGE_LIST_CHANGE:
        if (!menu_page_focused_before && menu_page_focused) {
            list_tabs_reach_before = list_tabs_reach_drawn;
        } else if (count) {
            list_tabs_slide = 0;
        }
        break;
    default:
        // @hack redundant: fade set to the 1 it holds
        fade = 1.0F;
        break;
    }
    list_tabs_reach_drawn = reach;
    short width = TABS_LEFT;
    // @hack type: casts extra_width to short, where extra_width itself fits
    short extra = (short)extra_width;
    short x = TABS_LEFT + list_tabs_slide;
    for (int i = 0; i < count; i++) {
        float shade = 0.5F;
        const char *text = text_for(text_ids[i], text_language);
        if (text) {
            // @hack redundant: this test made again for the glow
            if (request->mode == PAGE_CURSOR_IN_LIST &&
                request->choice == choices[i]) {
                shade = 1.0F;
            } else if (request->choice == choices[i]) {
                shade = 0.8F;
            }
            label_init(&label, text, x, TABS_Y, MIDDLE_ORDER, menu_font);
            label.scale_x = scale;
            label.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
            label_measure(&box, &label);
            width += float_to_int(box.z);
            label.alpha = transition->fade_other * fade;
            label.shade = shade;
            label_draw(&label);
            if (request->mode == PAGE_CURSOR_IN_LIST &&
                request->choice == choices[i]) {
                Vector glow_box;
                label_measure(&glow_box, &label);
                sprite_init(&sprite, TAB_GLOW_IMAGE, 0, TABS_Y, FRONT_ORDER);
                sprite.x = float_to_int(glow_box.x + glow_box.z * 0.5F);
                sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
                sprite.scale_x = FLOAT_QUOTIENT(glow_box.z, TAB_GLOW_WIDTH);
                sprite.scale_y = glow_box.w / TAB_GLOW_HEIGHT;
                sprite.color = color_pack(&menu_base_color.x);
                sprite.alpha = transition->fade_other * glow * fade;
                sprite.blend = QUAD_BLEND_ADD_ALPHA;
                sprite_queue(&sprite);
            }
        }
        // @bug logic: a tab with no text moves x by the width of the last text
        // measured, but widens the backing by the gap alone. box is unset if no
        // tab has a text
        x += float_to_int(box.z) + TAB_GAP;
        width += TAB_GAP;
    }
    if (count) {
        width -= TAB_GAP;
    }
    x = list_tabs_slide;
    sprite_init(&sprite, TABS_BACKING_IMAGE, list_tabs_slide, TABS_BACKING_Y,
                BACK_ORDER);
    sprite.scale_x = (extra + width) / TABS_BACKING_WIDTH;
    sprite.alpha = transition->fade_other;
    sprite_queue(&sprite);
    sprite_init(&sprite, TABS_BACKING_END_IMAGE, x + extra + width,
                TABS_BACKING_Y, BACK_ORDER);
    sprite.alpha = transition->fade_other;
    sprite_queue(&sprite);
}

#define MONEY_MARK_IMAGE 0x1ad
#define MONEY_GLOW_IMAGE 0x1ae
#define CLLCT_MARK_IMAGE 0x1af
#define FRAME_IMAGE 0x1b0 // the first of six, from the left

#define MONEY_SHOWN_MOST 99999
#define MONEY_DIGITS 5
#define CLLCT_DIGITS 2

// the header's parts, in pixels down from the tabs
#define FRAME_Y 83
#define SHADE_Y 89
#define CLLCT_Y 93
#define MONEY_MARK_X 458
#define MONEY_MARK_Y 22 // from FRAME_Y

#define SHADE_ALPHA 204.0F // in 255ths, at a darkness of 1
#define SHADE_HEIGHT 100

int menu_status_step_draw(MenuTabs *tabs, const PageRequest *request)
{
#ifdef NGB_ARM64
    ngb::KeptShape shape(ngb::KeptShape::left);
#endif
    Vector blue = {25.0F, 160.0F, 229.0F, 255.0F};
    Sprite sprite;
    Panel panel;
    life_meter_draw(character_infos[0].slot_items[2],
                    character_infos[0].health_total,
                    character_infos[0].health_max_total,
                    character_infos[0].points, character_infos[0].points_max);
#ifdef NGB_ARM64
    shape.about(MONEY_MARK_X);
#endif
    short y = tabs->transition.drop + tabs->offset_y + FRAME_Y;
    sprite_init(&sprite, MONEY_MARK_IMAGE, MONEY_MARK_X, y + MONEY_MARK_Y,
                MIDDLE_ORDER);
    sprite.blend = QUAD_BLEND_ADD_ALPHA;
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.scale_x = sprite.scale_y = 0.8F;
    sprite_queue(&sprite);
    sprite_init(&sprite, MONEY_GLOW_IMAGE, MONEY_MARK_X, y + MONEY_MARK_Y,
                FRONT_ORDER);
    sprite.blend = QUAD_BLEND_ADD_ALPHA;
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    float steps = tabs->glow;
    sprite.scale_x = sprite.scale_y = 0.8F;
    float wave = (sin(steps * 0.1025F) + cos(steps * 0.165F)) * 0.5F;
    sprite.alpha = wave * 0.4F + 0.6F;
    sprite_queue(&sprite);
    sprite_init(&sprite, DIGITS_IMAGE, 476, y + 16, MIDDLE_ORDER);
    sprite.scale_x = sprite.scale_y = 0.6F;
    unsigned int money = saved_game.money;
    if (money > MONEY_SHOWN_MOST) {
        money = MONEY_SHOWN_MOST;
    }
    number_digits_queue(&sprite, money, MONEY_DIGITS, color_pack(&blue.x), 1);
    y = tabs->transition.drop + tabs->offset_y + CLLCT_Y;
#ifdef NGB_ARM64
    shape.about(575);
#endif
    sprite_init(&sprite, CLLCT_MARK_IMAGE, 575, y, MIDDLE_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, DIGITS_IMAGE, 610, y + 6, MIDDLE_ORDER);
    sprite.scale_x = sprite.scale_y = 0.6F;
    number_digits_queue(&sprite, status_cllct_count, CLLCT_DIGITS,
                        color_pack(&blue.x), 1);
#ifdef NGB_ARM64
    shape.off();
#endif
    // @hack spelling: keep parentheses around the product
    Vector black = {0.0F, 0.0F, 0.0F, (tabs->darkness * SHADE_ALPHA)};
    panel.x = 0;
    panel.y = tabs->transition.drop + tabs->offset_y + SHADE_Y;
    panel.width = present_parameters.BackBufferWidth;
    panel.height = SHADE_HEIGHT;
    panel.blend = QUAD_BLEND_ALPHA;
    panel.outline = 0;
    unsigned int top_color = color_from_vector(&black);
    panel.color = top_color;
    panel.color_top_right = top_color;
    panel.color_bottom_left = 0;
    panel.color_bottom_right = 0;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel.blended = 1;
    panel.order = BACK_ORDER;
    panel_queue(&panel);
    y = tabs->transition.drop + tabs->offset_y + FRAME_Y;
    sprite_init(&sprite, FRAME_IMAGE, 178, y, FRONT_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, FRAME_IMAGE + 1, 205, y, FRONT_ORDER);
    sprite.scale_x = 1.6791044F;
    sprite_queue(&sprite);
    sprite_init(&sprite, FRAME_IMAGE + 2, 430, y, FRONT_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, FRAME_IMAGE + 3, 449, y, FRONT_ORDER);
    sprite.scale_x = 6.21875F;
    sprite_queue(&sprite);
    sprite_init(&sprite, FRAME_IMAGE + 4, 648, y, FRONT_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, FRAME_IMAGE + 5, 667, y, FRONT_ORDER);
    sprite.scale_x = 2.12F;
    sprite_queue(&sprite);
    int moving = collection_step_draw(tabs, request);
    int raising = 0;
    if (gauge_raise_active) {
        gauge_raise_step();
        sprite_queue(&gauge_raise_sprite);
        sprite_queue(&gauge_raise_flash);
        if (gauge_raise_active == 1) {
            raising = 1;
        }
        _WriteBarrier();
    }
    return item_level_up_step_draw() | raising | moving;
}

#define ROW_PICTURES (ITEM_SLOTS - 1) // the slots left for the list's rows

void list_pictures_take(unsigned short *ids, unsigned short count,
                        unsigned short at)
{
    // one more than item_slots_take reads, for the four rows copied below
    unsigned short taken[ITEM_SLOTS + 1];
    if (!ids) {
        return;
    }
#ifdef NGB_ARM64
    // the xbox values are unknown. a row without an item takes no picture
    taken[1] = taken[2] = taken[3] = ITEM_NONE;
#endif
    unsigned short start;
    unsigned short copied;
    if (count >= ITEM_SLOTS) {
        if (at <= count - ROW_PICTURES) {
            // at count - ROW_PICTURES the copy ends with ids[count], one past
            // the list. item_slots_take ignores that final ID
            start = at;
            copied = ITEM_SLOTS;
        } else {
            // @bug memory: the copy starts a row late. the third picture is
            // ids[count], past the list, and ids[count - 3] gets none
            start = count - 2;
            copied = ROW_PICTURES;
        }
    } else {
        // @bug uninitialized: item_slots_take reads three ids here, and a
        // shorter list leaves the rest unset
        start = 0;
        copied = count;
    }
    memmove(&taken[1], &ids[start], copied * sizeof(*ids));
    if (item_level_up_mode == ITEM_LEVEL_UP_NONE) {
        taken[0] = item_shown_before;
    } else {
        taken[0] = level_up_spent_item;
    }
    item_slots_take(taken, CATALOG_ITEM_IMAGE, 0, ITEM_SLOTS);
}
