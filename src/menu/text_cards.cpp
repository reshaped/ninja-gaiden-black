// the texts MENU_TAB_CARDS shows over its list: an item's description, a
// chapter's card and a title's card

#include <math.h>
#include <stdio.h>
#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "file/load.h"
#include "game/boot.h"
#include "game/chapter.h"
#include "game/frame.h"
#include "game/world.h"
#include "item/inventory.h"
#include "math/float.h"
#include "math/float_word.h"
#include "math/vector.h"
#include "menu/list_page.h"
#include "menu/pages.h"
#include "menu/style.h"
#include "menu/text_cards.h"
#include "menu/transition.h"
#include "menu/tween.h"
#include "render/color.h"
#include "render/graphics.h"
#include "render/quad.h"
#include "save/saved_game.h"
#include "text/font.h"
#include "text/texts.h"
#include "ui/bank_slots.h"
#include "ui/draw_list.h"
#include "ui/label.h"
#include "ui/side_banner.h"
#include "ui/sprite.h"
#include "unit/kinds.h"
#include "menu/text_cards/text.inc"

#define CARD_X 360 // where the cards' texts are centred, in pixels
#define CARD_SHADE_ALPHA 128.0F // of the black behind a text, out of 255
#define CARD_SHADE_ORDER 0x1cb
#define CARD_TEXT_ORDER 0x1cc
// the first item's description. the others follow in order of the items' ids
#define DESCRIPTION_TEXT_ID TEXT_ID(0xd, 0)

// the first line, in pixels below BAR_TOP. nothing reads the second column
extern const unsigned short description_place[LANGUAGES][2] = {
#include "menu/text_cards/description_place.inc"
};

// the band of the screen where a line shows whole, in pixels. a line fades out
// over the span past either edge
extern const unsigned short description_fade_top[LANGUAGES] = {
#include "menu/text_cards/description_fade_top.inc"
};

extern const unsigned short description_fade_bottom[LANGUAGES] = {
#include "menu/text_cards/description_fade_bottom.inc"
};

extern const unsigned short description_fade_span[LANGUAGES] = {
#include "menu/text_cards/description_fade_span.inc"
};

// return the item ID for the description. after tournament 1, owning ITEM_BOKUX
// makes ITEM_HID_1 show the ITEM_KEY description
static unsigned short description_item(unsigned short id)
{
    if (saved_game.tournament > 1 && id == ITEM_HID_1 &&
        inventory_count(ITEM_BOKUX) > 0) {
        return ITEM_KEY;
    }
    return id;
}

int description_measure(int *width, int *height, unsigned short id)
{
    id = description_item(id);
    return text_measure(width, height, DESCRIPTION_TEXT_ID | id);
}

#define DESCRIPTION_LINES 8 // shown at once
#define DESCRIPTION_WIDTH 573.0F // the widest the text is drawn, in pixels
// the scroll bar, in pixels
#define BAR_X 82
#define BAR_TOP 171
#define BAR_WIDTH 5
#define BAR_HEIGHT 205
#define BAR_ORDER 0x1ce
#define THUMB_ORDER 0x1cf
#define WINDOW_ALPHA 178.0F // of the window and its scroll bar, out of 255
#define WINDOW_EDGE_ORDER 0x1cc
#define WINDOW_SIDE_ORDER 0x1d0
// the images around the window. the edge serves as its top and its bottom
#define WINDOW_EDGE_IMAGE 0x1c9
#define WINDOW_EDGE_STRETCH 1.173828125F
#define WINDOW_LEFT_TOP_IMAGE 0x1c6
#define WINDOW_LEFT_IMAGE 0x1c7
#define WINDOW_LEFT_STRETCH 6.21875F
#define WINDOW_LEFT_FOOT_IMAGE 0x1c8
#define WINDOW_RIGHT_IMAGE 0x1c5

short description_draw(unsigned short id, const PageRequest *request)
{
#ifdef NGB_ARM64
    const ngb::KeptShape shape(ngb::KeptShape::middle);
#endif
    float fade = 1.0F;
    float alpha = menu_alpha;
    unsigned short y = description_place[language][0] + BAR_TOP;
    unsigned short fade_top = description_fade_top[language];
    unsigned short fade_bottom = description_fade_bottom[language];
    unsigned short fade_span = description_fade_span[language];
    // @hack type: remaining is read as int, where unsigned int fits
    //
    // @hack redundant: each fade in subtracts its complement from 1 rather than
    // use the fraction directly
    switch (cards_page_transition.kind) {
    case TRANSITION_ENTER:
        fade =
            1.0F -
            (1.0F - TRANSITION_FRACTION(TRANSITION_STEPS -
                                        (int)cards_page_transition.remaining));
        break;
    case TRANSITION_LEAVE:
        fade = 1.0F - TRANSITION_FRACTION(TRANSITION_STEPS -
                                          (int)cards_page_transition.remaining);
        break;
    case PAGE_LIST_CHANGE:
    case PAGE_TAB_CHANGE:
        fade = 1.0F - (1.0F - (2 * PAGE_HALF_MOVE_STEPS -
                               (int)cards_page_transition.remaining) *
                                  (1.0F / (2 * PAGE_HALF_MOVE_STEPS)));
        break;
    }
    if (!menu_page_focused) {
        draw_list_color_scale = PAGE_UNFOCUSED_SCALE;
    }
    Panel panel;
    panel.color_top_right = panel.color_bottom_left = panel.color_bottom_right =
        OPAQUE_BLACK;
    panel.x = 88;
    panel.y = 166;
    panel.width = 578;
    panel.height = 213;
    panel.blend = QUAD_BLEND_ALPHA;
    panel.blended = 0;
    panel.outline = 0;
    // @hack redundant: panel.color reads menu_alpha again rather than
    // reuse alpha
    panel.color = (unsigned int)FLOAT_WORD((menu_alpha * fade * WINDOW_ALPHA))
                  << 24;
    panel.order = CARD_SHADE_ORDER;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel_queue(&panel);
    id = description_item(id);
    const char *text = text_for(DESCRIPTION_TEXT_ID | id, text_language);
    // @bug logic: a missing text skips the reset of draw_list_color_scale. on a
    // page without the focus, the draws after this one stay dimmed
    if (!text) {
        return 0;
    }
    // @hack type: ready keeps the key_slot_is_loaded answer in an int. bool
    // fits a yes or no
    int ready = key_slot_is_loaded(DESCRIPTION_KEY);
    float key_level = key_fade(DESCRIPTION_KEY);
    if (language == LANGUAGE_JAPANESE && !ready) {
        if (!description_key_taken) {
            description_key_take();
            description_key_taken = 1;
        }
        if (!menu_page_focused) {
            draw_list_color_scale = 1.0F;
        }
        return 0;
    }
    description_key_taken = 0;
    float offset = request->offset;
    Label label;
    label_init(&label, text, 0, 0, CARD_TEXT_ORDER, menu_font);
    float level = alpha * fade;
    // @hack redundant: an alpha set for label_measure, which doesn't read it
    label.alpha = level;
    // @hack redundant: both labels repeat label_init's anchor and scales
    label.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    label.scale_x = label.scale_y = 1.0F;
    label.line_limit = LABEL_ALL_LINES;
    Vector box;
    int lines = label_measure(&box, &label);
    // a label scales Japanese's FONT_FULL_WIDTH by FONT_FULL_WIDTH_SCALE
    float line_height;
    if (language != LANGUAGE_JAPANESE) {
        line_height = font_char_height(menu_font);
    } else {
        line_height = font_char_height(menu_font) * FONT_FULL_WIDTH_SCALE;
    }
    float hidden = lines - DESCRIPTION_LINES;
    int offset_most = float_to_int(floor(hidden * line_height));
    if (offset > offset_most) {
        offset = offset_most;
    }
    if (offset < 0.0F) {
        offset = 0.0F;
    }
    int pixels = float_to_int(offset + 0.5F);
    float lines_up = pixels / line_height;
    label_init(&label, text, 97, y - pixels, CARD_TEXT_ORDER, menu_font);
    label.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    label.alpha = level;
    if (language == LANGUAGE_JAPANESE) {
        label.alpha = level * key_level;
    }
    label.scale_x = label.scale_y = 1.0F;
    if (box.z > DESCRIPTION_WIDTH) {
        label.scale_x = DESCRIPTION_WIDTH / box.z;
    }
    label.line_limit = LABEL_ALL_LINES;
    label.fades = 1;
    label.fade_top = fade_top;
    label.fade_bottom = fade_bottom;
    label.fade_span = fade_span;
    label_draw(&label);
    Sprite sprite;
    sprite_init(&sprite, WINDOW_EDGE_IMAGE, 65, 167, WINDOW_EDGE_ORDER);
    sprite.scale_x = WINDOW_EDGE_STRETCH;
    sprite.alpha = level;
    sprite_queue(&sprite);
    sprite_init(&sprite, WINDOW_EDGE_IMAGE, 65, 379, WINDOW_EDGE_ORDER);
    sprite.scale_x = WINDOW_EDGE_STRETCH;
    sprite.alpha = level;
    sprite_queue(&sprite);
    sprite_init(&sprite, WINDOW_LEFT_TOP_IMAGE, 77, 158, WINDOW_SIDE_ORDER);
    sprite.alpha = level;
    sprite_queue(&sprite);
    sprite_init(&sprite, WINDOW_LEFT_FOOT_IMAGE, 77, 373, WINDOW_SIDE_ORDER);
    sprite.alpha = level;
    sprite_queue(&sprite);
    sprite_init(&sprite, WINDOW_LEFT_IMAGE, 77, 174, WINDOW_SIDE_ORDER);
    sprite.scale_y = WINDOW_LEFT_STRETCH;
    sprite.alpha = level;
    sprite_queue(&sprite);
    sprite_init(&sprite, WINDOW_RIGHT_IMAGE, 664, 162, WINDOW_SIDE_ORDER);
    sprite.alpha = level;
    sprite_queue(&sprite);
    Vector bar = {0.0F, 0.0F, 0.0F, level * WINDOW_ALPHA};
    // @hack redundant: unchanged fields set again, here and for the thumb
    panel.color_top_right = panel.color_bottom_left = panel.color_bottom_right =
        OPAQUE_BLACK;
    panel.x = BAR_X;
    panel.y = BAR_TOP;
    panel.width = BAR_WIDTH;
    panel.height = BAR_HEIGHT;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel.blend = QUAD_BLEND_ALPHA;
    panel.blended = 0;
    panel.outline = 0;
    panel.color = color_pack(&bar.x);
    panel.order = BAR_ORDER;
    panel_queue(&panel);
    Vector thumb = {255.0F, 0.0F, 0.0F, level * WINDOW_ALPHA};
    short height = lines > DESCRIPTION_LINES
                       ? float_to_int(ceil(((float)DESCRIPTION_LINES / lines) *
                                           BAR_HEIGHT))
                       : BAR_HEIGHT;
    // @bug arithmetic: a text of exactly DESCRIPTION_LINES lines divides 0 by 0
    // here. float_to_int gives 0x80000000 for the NaN, whose low half is 0, so
    // the thumb stays at the top
    short top = float_to_int(ceil((BAR_HEIGHT - height) / hidden * lines_up));
    panel.color_top_right = panel.color_bottom_left = panel.color_bottom_right =
        OPAQUE_BLACK;
    panel.x = BAR_X;
    panel.y = BAR_TOP + top;
    panel.width = BAR_WIDTH;
    panel.height = height;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel.blend = QUAD_BLEND_ALPHA;
    panel.blended = 0;
    panel.outline = 0;
    panel.color = color_pack(&thumb.x);
    panel.order = THUMB_ORDER;
    panel_queue(&panel);
    if (!menu_page_focused) {
        draw_list_color_scale = 1.0F;
    }
    return 0;
}

// the first chapter's name and subtitle. the others follow in chapter order
#define CHAPTER_NAME_GROUP 0xe
#define CHAPTER_NAME_FIRST 0x100
#define CHAPTER_SUBTITLE_TEXT_ID TEXT_ID(0xf, 0)
#define CHAPTER_NUMBERED_LAST 15 // later chapters show no number
#define CHAPTER_TEXT_WIDTH 583.0F // the widest a text is drawn, in pixels
// the texts' pulse, in 256ths
#define CHAPTER_PULSE_LOW 153
#define CHAPTER_PULSE_HIGH 230
// the black band behind the texts, in pixels
#define CHAPTER_BAND_Y 151
#define CHAPTER_BAND_HEIGHT 235
#define CHAPTER_FADE_HEIGHT 30 // of the fades into it, above and below
#define CHAPTER_BANNER_ORDER 0x1bf
#define CHAPTER_NUMBER_MARK_IMAGE 0x176 // either side of the number

void chapter_card_step_draw(unsigned short chapter)
{
    // @hack redundant: fade set to 0, which every way below stores over
    float fade = 0.0F;
    float alpha = menu_alpha;
    if (!menu_page_focused) {
        draw_list_color_scale = PAGE_UNFOCUSED_SCALE;
    }
    float pulse = pulse_between(menu_steps, steps_per_second * 2,
                                CHAPTER_PULSE_LOW, CHAPTER_PULSE_HIGH);
    if (cards_page_transition.second_fade_on) {
        if (cards_page_transition.wait > 0 || load_queue_busy_inline()) {
            fade = 0.0F;
        } else {
            // @hack redundant: fade is 1.0F - away, and away is 1 less the
            // share. fade can take the share directly
            float away = 1.0F - (PAGE_SECOND_FADE_STEPS -
                                 cards_page_transition.second_fade_steps) *
                                    (1.0F / PAGE_SECOND_FADE_STEPS);
            fade = 1.0F - away;
            if (!cards_page_transition.second_fade_steps--) {
                cards_page_transition.second_fade_on = 0;
                cards_page_transition.second_fade_steps = 0;
            }
        }
    } else {
        fade = 1.0F;
    }
    // @hack redundant: black reads menu_alpha again rather than reuse alpha
    //
    // @hack redundant: each use packs black anew
    Vector black = {0.0F, 0.0F, 0.0F, menu_alpha * fade * CARD_SHADE_ALPHA};
    Panel panel;
    panel.x = 0;
    panel.y = CHAPTER_BAND_Y - CHAPTER_FADE_HEIGHT;
    panel.width = present_parameters.BackBufferWidth;
    panel.height = CHAPTER_FADE_HEIGHT;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel.blend = QUAD_BLEND_ALPHA;
    panel.outline = 0;
    panel.color = 0;
    panel.color_top_right = 0;
    panel.color_bottom_left = color_from_vector(&black);
    panel.color_bottom_right = color_from_vector(&black);
    panel.blended = 1;
    panel.order = CARD_SHADE_ORDER;
    panel_queue(&panel);
    // @hack redundant: unchanged fields set again, here and for the band
    panel.x = 0;
    panel.y = CHAPTER_BAND_Y + CHAPTER_BAND_HEIGHT;
    panel.width = present_parameters.BackBufferWidth;
    panel.height = CHAPTER_FADE_HEIGHT;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel.blend = QUAD_BLEND_ALPHA;
    panel.outline = 0;
    panel.color = color_from_vector(&black);
    panel.color_top_right = color_from_vector(&black);
    panel.color_bottom_left = 0;
    panel.color_bottom_right = 0;
    panel.blended = 1;
    panel.order = CARD_SHADE_ORDER;
    panel_queue(&panel);
    panel.color_top_right = panel.color_bottom_left = panel.color_bottom_right =
        OPAQUE_BLACK;
    panel.x = 0;
    panel.y = CHAPTER_BAND_Y;
    panel.width = present_parameters.BackBufferWidth;
    panel.height = CHAPTER_BAND_HEIGHT;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel.blend = QUAD_BLEND_ALPHA;
    panel.blended = 0;
    panel.outline = 0;
    panel.color = color_from_vector(&black);
    panel.order = CARD_SHADE_ORDER;
    panel_queue(&panel);
    float level = alpha * fade;
    side_banner_queue(
        image_catalog_image(chapter_current, CATALOG_CHAPTER_IMAGE, 0), level,
        CHAPTER_BANNER_ORDER, 1);
#ifdef NGB_ARM64
    const ngb::KeptShape shape(ngb::KeptShape::middle);
#endif
    // @hack type: int ready holds a result that fits in a bool
    int ready = key_slot_is_loaded(CHAPTER_SCREEN_KEY);
    if (language == LANGUAGE_JAPANESE && !ready) {
        if (!text_key_taken) {
            chapter_screen_key_take();
            text_key_taken = 1;
        }
    } else {
        text_key_taken = 0;
        const char *name =
            text_for(TEXT_ID(CHAPTER_NAME_GROUP, chapter + CHAPTER_NAME_FIRST),
                     text_language);
        char text[256];
        // @bug logic: sprintf takes name before the test for null. nothing
        // comes of it, since sprintf writes a null string's text as "(null)"
        if (language == LANGUAGE_JAPANESE) {
            sprintf(text, CHAPTER_NAME_JAPANESE_FORMAT_TEXT, name);
        } else {
            sprintf(text, CHAPTER_NAME_FORMAT_TEXT, name);
        }
        // @bug logic: a missing name skips the reset of draw_list_color_scale,
        // as in description_draw. so does a missing subtitle below
        if (!name) {
            return;
        }
        Label label;
        label_init(&label, text, CARD_X, 236, CARD_TEXT_ORDER, menu_font);
        float text_alpha = pulse * alpha * fade;
        label.alpha = text_alpha;
        label.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_START);
        label.scale_x = label.scale_y = 1.3F;
        Vector box;
        label_measure(&box, &label);
        if (box.z > CHAPTER_TEXT_WIDTH) {
            label.scale_x = (CHAPTER_TEXT_WIDTH / box.z) * label.scale_x;
        }
        label_draw(&label);
        if (chapter <= CHAPTER_NUMBERED_LAST) {
            label_init(&label, CHAPTER_HEADING_TEXT, CARD_X, 181,
                       CARD_TEXT_ORDER, menu_font);
            label.alpha = text_alpha;
            label.scale_x = 0.8F;
            label.scale_y = 0.95F;
            label.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_START);
            label_draw(&label);
            sprintf(text, CHAPTER_NUMBER_FORMAT_TEXT, chapter + 1);
            label_init(&label, text, CARD_X, 203, CARD_TEXT_ORDER, menu_font);
            label.alpha = text_alpha;
            label.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_START);
            label.scale_x = label.scale_y = 1.6F;
            label_draw(&label);
            Sprite sprite;
            sprite_init(&sprite, CHAPTER_NUMBER_MARK_IMAGE, 284, 187,
                        CARD_TEXT_ORDER);
            sprite.alpha = text_alpha;
            sprite_queue(&sprite);
            sprite_init(&sprite, CHAPTER_NUMBER_MARK_IMAGE, 372, 187,
                        CARD_TEXT_ORDER);
            // @bug logic: the right mark uses level while the left uses
            // text_alpha. only the left mark pulses with the text
            sprite.alpha = level;
            sprite.flip_x = SPRITE_FLIPPED;
            sprite_queue(&sprite);
        }
        const char *subtitle =
            text_for(CHAPTER_SUBTITLE_TEXT_ID | chapter, text_language);
        if (!subtitle) {
            return;
        }
        label_init(&label, subtitle, CARD_X, 286, CARD_TEXT_ORDER, menu_font);
        label.alpha = text_alpha;
        // @hack redundant: anchor and scales stored as label_init left them
        label.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
        // in any language but Japanese, the lines share a left edge. the text
        // is centred as a whole below, by its measured width
        if (language == LANGUAGE_JAPANESE) {
            label.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_START);
        }
        label.scale_x = label.scale_y = 1.0F;
        label.line_limit = LABEL_ALL_LINES;
        label_measure(&box, &label);
        if (box.z > CHAPTER_TEXT_WIDTH) {
            label.scale_x = (CHAPTER_TEXT_WIDTH / box.z) * label.scale_x;
        }
        label_measure(&box, &label);
        if (language != LANGUAGE_JAPANESE) {
            int width = present_parameters.BackBufferWidth;
            label.place.x = width / 2 - float_to_int(box.z * 0.5F);
        }
        label_draw(&label);
    }
    if (!menu_page_focused) {
        draw_list_color_scale = 1.0F;
    }
}

#define TITLE_WIDTH 573.0F // the widest it is drawn, in pixels
#define TITLE_Y 260 // its middle, in pixels
// of the fades into the band, above and below, in pixels
#define TITLE_FADE_HEIGHT 70
#define TITLE_DIM_ALPHA 0.6F // as a share of the title's own
#define TITLE_LOGO_ALPHA 0.9F
#define TITLE_LOGO_ORDER 0x1ca

void title_card_step_draw(unsigned short id, unsigned short dim)
{
#ifdef NGB_ARM64
    const ngb::KeptShape shape(ngb::KeptShape::middle);
#endif
    float alpha = menu_alpha;
    // @hack redundant: black's alpha is replaced before use
    Vector black = {0.0F, 0.0F, 0.0F, CARD_SHADE_ALPHA};
    Vector clear = {0.0F, 0.0F, 0.0F, 0.0F};
    if (!menu_page_focused) {
        draw_list_color_scale = PAGE_UNFOCUSED_SCALE;
    }
    float fade;
    if (cards_page_transition.second_fade_on) {
        if (cards_page_transition.wait > 0 || load_queue_busy_inline()) {
            fade = 0.0F;
        } else {
            // @hack redundant: the fade taken as 1 minus its complement
            float away = 1.0F - (PAGE_SECOND_FADE_STEPS -
                                 cards_page_transition.second_fade_steps) *
                                    (1.0F / PAGE_SECOND_FADE_STEPS);
            fade = 1.0F - away;
            if (!cards_page_transition.second_fade_steps--) {
                cards_page_transition.second_fade_on = 0;
                cards_page_transition.second_fade_steps = 0;
            }
        }
    } else {
        fade = 1.0F;
    }
    Sprite sprite;
    sprite_init(&sprite, image_catalog_image(0, CATALOG_TITLE_LOGO, 0), 276,
                159, TITLE_LOGO_ORDER);
    // @hack redundant: sprite.alpha reads menu_alpha again although alpha
    // already holds it
    sprite.alpha = menu_alpha * fade * TITLE_LOGO_ALPHA;
    sprite_queue(&sprite);
    // @hack type: a bool can record this load check, but ready is an int
    int ready = key_slot_is_loaded(CARD_TITLES_KEY);
    float key_level = key_fade(CARD_TITLES_KEY);
    if (language == LANGUAGE_JAPANESE && !ready) {
        unsigned short key = CARD_TITLES_KEY;
        if (!key_slot_is_loaded(key)) {
            key_slots_take(1, &key, 1);
        }
    } else {
        const char *text =
            text_for(CARD_TITLES_GROUP << TEXT_GROUP_SHIFT | id, text_language);
        // @bug logic: a missing text skips the reset of draw_list_color_scale,
        // as in description_draw
        if (!text) {
            return;
        }
        Label label;
        if (id) {
            label_init(&label, text, 97, TITLE_Y, CARD_TEXT_ORDER, menu_font);
            label.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        } else {
            // @hack type: the middle takes a short cast. an int holds it
            // without one
            label_init(&label, text,
                       (short)(present_parameters.BackBufferWidth / 2), TITLE_Y,
                       CARD_TEXT_ORDER, menu_font);
            label.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        }
        float level = fade * alpha;
        label.alpha = level;
        if (language == LANGUAGE_JAPANESE) {
            label.alpha *= key_level;
        }
        label.line_limit = LABEL_ALL_LINES;
        if (dim) {
            label.alpha *= TITLE_DIM_ALPHA;
        }
        Vector box;
        label_measure(&box, &label);
        if (box.z > TITLE_WIDTH) {
            label.scale_x = (TITLE_WIDTH / box.z) * label.scale_x;
        }
        if (id) {
            label_measure(&box, &label);
            // @hack redundant: the anchor set again to what it holds
            label.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
            label.place.x = CARD_X - float_to_int(box.z * 0.5F);
        }
        label_draw(&label);
        // @hack redundant: both colours packed again at each use
        if (!dim) {
            black.w = level * CARD_SHADE_ALPHA;
            Panel panel;
            panel_init(&panel, 0, TITLE_Y, present_parameters.BackBufferWidth,
                       float_to_int(box.w));
            panel.color = color_pack(&black.x);
            panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
            panel.order = CARD_SHADE_ORDER;
            panel_queue(&panel);

            float half = box.w * 0.5F;
            // @hack type: both fades cast y to short before panel_init. int
            // also holds it
            panel_init(&panel, 0, (short)(TITLE_Y - float_to_int(floor(half))),
                       present_parameters.BackBufferWidth, TITLE_FADE_HEIGHT);
            panel.color = color_pack(&clear.x);
            panel.color_top_right = color_pack(&clear.x);
            panel.color_bottom_left = color_pack(&black.x);
            panel.color_bottom_right = color_pack(&black.x);
            panel.blended = 1;
            panel.order = CARD_SHADE_ORDER;
            panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_END);
            panel_queue(&panel);

            panel_init(&panel, 0, (short)(TITLE_Y + float_to_int(ceil(half))),
                       present_parameters.BackBufferWidth, TITLE_FADE_HEIGHT);
            panel.color = color_pack(&black.x);
            panel.color_top_right = color_pack(&black.x);
            panel.color_bottom_left = color_pack(&clear.x);
            panel.color_bottom_right = color_pack(&clear.x);
            panel.blended = 1;
            panel.order = CARD_SHADE_ORDER;
            panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
            panel_queue(&panel);
        }
    }
    if (!menu_page_focused) {
        draw_list_color_scale = 1.0F;
    }
}
