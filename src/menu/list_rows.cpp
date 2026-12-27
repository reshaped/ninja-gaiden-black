// draws the rows of the inventory's lists. they slide one after another, and
// the row under the cursor grows and lights up

#include <math.h>
#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "game/boot.h"
#include "game/frame.h"
#include "math/float.h"
#include "math/float_word.h"
#include "math/vector.h"
#include "menu/inventory.h"
#include "menu/inventory_lists.h"
#include "menu/list_page.h"
#include "menu/pages.h"
#include "menu/style.h"
#include "menu/tabs.h"
#include "menu/transition.h"
#include "menu/tween.h"
#include "render/color.h"
#include "system/compiler.h"
#include "text/texts.h"
#include "ui/bank_slots.h"
#include "ui/draw_list.h"
#include "ui/label.h"
#include "ui/sprite.h"
#include "menu/list_rows/values.inc"

// how far left of its place a row is while it is out, in pixels
float row_slide_distance = ROW_SLIDE_DISTANCE_INITIAL;

int unread_43a0f0 = ROWS_UNREAD_INITIAL;

// described items and maps use ITEM_NAMES_GROUP when this group has no name for
// the entry
#define ENTRY_NAME_GROUP 0x15

// the rows' places in the list, in pixels
#define ROWS_TOP 175 // the first row's top while the page is focused
#define USABLE_ROWS_TOP 29 // tab 2 starts one row lower, in pixels
#define ROW_HEIGHT 29
// from a row's top to the next one's, in ROW_HEIGHTs
#define FOCUSED_ROW_SPACING 1.15F
#define ROW_SPACING 1.05F
#define ROW_X 60 // the left end of a row in its place
#define ROW_NAME_X 110
#define ROWS_ARROW_X 171 // the marks of more rows above and below
#define ROWS_ABOVE_Y 155
#define ROWS_BELOW_Y 391

// a row's parts at a size of 1, in pixels from its left end and its top
#define ROW_MIDDLE_X 63.0F
#define ROW_MIDDLE_STRETCH 5.75F // the middle image's scale_x
#define ROW_RIGHT_X 247.0F
#define ROW_NAME_MIDDLE_Y 16.0F // at a name's scale of 1
#define ROW_PANEL_X 36 // the panel behind the row, at any size
#define ROW_PANEL_Y 2
#define ROW_PANEL_WIDTH 250.0F
#define ROW_PANEL_HEIGHT 25.0F

// the size of the row under the cursor, and of the others
#define FOCUSED_ROW_SIZE 1.0F
#define FOCUSED_NAME_SCALE 1.15F
#define FOCUSED_NAME_WIDTH 220.0F // the widest name, in pixels
#define ROW_SIZE 0.8F
#define ROW_NAME_SCALE 0.92F
#define ROW_NAME_WIDTH 176.0F

#define ROW_SLIDE_STEPS 10
#define ROW_STAGGER_STEPS 2 // the steps from one row's slide to the next's

#define ROWS_ABOVE_IMAGE 0x1f0
#define ROWS_BELOW_IMAGE 0x1f1
#define ROW_LEFT_IMAGE 0x183
#define ROW_MIDDLE_IMAGE 0x185
#define ROW_RIGHT_IMAGE 0x184
#define BACKDROP_ORDER 0x1c9
#define HIGHLIGHT_ORDER 0x1ca
#define NAME_ORDER 0x1cb
#define BAR_ORDER 0x1cc
#define BACKDROP_ALPHA 178.5F // of the panel behind a row, out of 255

void list_rows_draw(const Transition *transition, const PageRequest *request)
{
#ifdef NGB_ARM64
    const ngb::KeptShape shape(ngb::KeptShape::left);
#endif
    struct {
        union {
            // added to the row's advance, -1 to 1, in pixels
            int extra_advance;
            float level; // how far out the row is, 0 to 1
        };
        union {
            int top; // how much lower the list stands, in pixels
            float name_scale;
        };
    } move;
    struct {
        float alpha;
        float size;
        int place; // the row's place among those shown
    } row;
    struct {
        int y; // the next row's
        int group; // the text group of the rows' names
    } list;
    struct {
        float alpha;
        float name_width; // the widest a name is drawn, in pixels
        unsigned int backdrop_color;
        Panel panel;
        int names_ready;
        float pulse;
    } page;
    struct {
        Vector ready_color;
        Vector white;
        Vector backdrop; // only w: the alpha of the panel behind a row
        unsigned short pad;
        __declspec(align(8)) Label label;
    } name;

    move.top = 0;
    page.alpha = menu_alpha;
    // @hack redundant: menu_base_color overwrites the initial highlight
    Vector highlight = {0.0F, 170.0F, 255.0F, 255.0F};
    page.pulse = pulse_between(menu_steps, steps_per_second, 0, 255);
    vector_copy(&highlight, &menu_base_color);
    page.names_ready = key_slot_is_loaded(ITEM_NAMES_KEY);

    struct {
        union {
            int right_offset; // horizontal offset of the right end, in pixels
            short height; // of the panel behind the row
        };
        float name_fade;
        float spacing;
    } ends;
    if (language == LANGUAGE_JAPANESE) {
        ends.name_fade = key_fade(ITEM_NAMES_KEY);
    } else {
        ends.name_fade = 1.0F;
    }

    unsigned short shown;
    // @hack redundant: techniques and slot 2 repeat the first case. maps
    // repeat the described list. the techniques case adds a barrier
    switch (request->choice) {
    case INVENTORY_CHOICE_SLOT_0:
    case INVENTORY_CHOICE_SLOT_1:
    case INVENTORY_CHOICE_SLOT_7:
        list.group = ITEM_NAMES_GROUP;
        shown = INVENTORY_ROWS_SHOWN;
        break;
    case INVENTORY_CHOICE_USABLE:
        shown = INVENTORY_USABLE_ROWS_SHOWN;
        move.top = USABLE_ROWS_TOP;
        list.group = ITEM_NAMES_GROUP;
        break;
    case INVENTORY_CHOICE_SLOT_2:
        list.group = ITEM_NAMES_GROUP;
        shown = INVENTORY_ROWS_SHOWN;
        break;
    case INVENTORY_CHOICE_DESCRIBED:
        list.group = ENTRY_NAME_GROUP;
        shown = INVENTORY_ROWS_SHOWN;
        break;
    case INVENTORY_CHOICE_TECHNIQUES:
        shown = INVENTORY_ROWS_SHOWN;
        _WriteBarrier();
        list.group = ITEM_NAMES_GROUP;
        break;
    case INVENTORY_CHOICE_MAPS:
        list.group = ENTRY_NAME_GROUP;
        shown = INVENTORY_ROWS_SHOWN;
        break;
    default:
        return;
    }
    list_has_rows = 0;
    for (int i = 0; i < request->items; i++) {
        if (request->kinds[i] != 0 &&
            request->kinds[i] != INVENTORY_MARK_EMPTY) {
            list_has_rows = 1;
        }
    }
    name.backdrop.w = transition->fade_other * page.alpha * BACKDROP_ALPHA;
    list.y = move.top + ROWS_TOP;
    Sprite sprite;
    if (!menu_page_focused) {
        list.y +=
            1 + float_to_int(ROW_HEIGHT * (FOCUSED_ROW_SPACING - ROW_SPACING));
    } else if (request->count > shown) {
        if (request->first > 0) {
            sprite_init(&sprite, ROWS_ABOVE_IMAGE, ROWS_ARROW_X,
                        move.top + ROWS_ABOVE_Y, BACKDROP_ORDER);
            sprite.alpha = transition->fade_other;
            sprite_queue(&sprite);
        }
        if (request->count - shown > request->first) {
            sprite_init(&sprite, ROWS_BELOW_IMAGE, ROWS_ARROW_X, ROWS_BELOW_Y,
                        BACKDROP_ORDER);
            sprite.alpha = transition->fade_other;
            sprite_queue(&sprite);
        }
    }
    // @hack redundant: stagger counts the same rows as row.place
    row.place = 0;
    for (int stagger = 0; row.place < shown; row.place++, ++stagger) {
        unsigned char kind = request->kinds[request->first + row.place];
        if (kind == 0 || kind == INVENTORY_MARK_EMPTY) {
            continue;
        }
        unsigned int delay = stagger * ROW_STAGGER_STEPS;
        unsigned int elapsed;
        short name_x;
        float tab_out_level, tab_back_level, in_level, list_out_level,
            list_back_level;
        short x;
        short left;

        // each row slides by the square of its level. a change of tab or list,
        // or to or from a level-up, slides the rows out and back in. a change
        // from MENU_TAB_PAGELESS only slides them in. while
        // page_change_from_rest is clear the rows stay in place, except in that
        // change
        //
        // @hack spelling: jumps between cases share the clamps and the
        // page_change_from_rest test. each case could clamp its own level, with
        // one test after the switch
        //
        // @hack redundant: six upper bounds cannot be exceeded. below_limit
        // jumps straight to clamp_fall
        switch (transition->kind) {
        case TRANSITION_ENTER:
        case TRANSITION_MAP_CLOSE: {
            elapsed = TRANSITION_STEPS - transition->remaining;
            if (elapsed >= delay) {
                move.level =
                    1.0F - (elapsed - delay) * (1.0F / ROW_SLIDE_STEPS);
                if (move.level > 1.0F) {
                    goto upper;
                }
            clamp_fall:
                if (move.level < 0.0F) {
                    move.level = 0.0F;
                }
            square_fall:
                x = -(int)(move.level * move.level * row_slide_distance);
            } else {
                x = (int)-row_slide_distance;
            }
            goto check;
        }
        case TRANSITION_LEAVE:
        case TRANSITION_MAP_OPEN: {
            elapsed = TRANSITION_STEPS - transition->remaining;
            if (elapsed < delay) {
                goto reset;
            } else {
                move.level = (elapsed - delay) * (1.0F / ROW_SLIDE_STEPS);
                if (move.level > 1.0F) {
                    goto upper;
                }
            clamp_rise:
                if (move.level < 0.0F) {
                    move.level = 0.0F;
                }
            square_rise:
                x = -(int)(move.level * move.level * row_slide_distance);
                goto hold_after_rise;
            }
        }
        case PAGE_TAB_CHANGE:
            if (menu_tab != MENU_TAB_PAGELESS) {
                elapsed = 2 * PAGE_HALF_MOVE_STEPS - transition->remaining;
                if (elapsed >= delay) {
                    elapsed -= delay;
                    if (elapsed < ROW_SLIDE_STEPS) {
                        tab_out_level = elapsed * (1.0F / ROW_SLIDE_STEPS);
                        if (tab_out_level > 1.0F) {
                            move.level = 1.0F;
                            goto square_fall;
                        }
                        move.level = tab_out_level;
                        goto below_limit;
                    }
                    tab_back_level = 1.0F - (elapsed - ROW_SLIDE_STEPS) *
                                                (1.0F / ROW_SLIDE_STEPS);
                    if (tab_back_level > 1.0F) {
                    upper:
                        move.level = 1.0F;
                        goto square_fall;
                    }
                    move.level = tab_back_level;
                    goto below_limit;
                below_limit:
                    goto clamp_fall;
                }
            reset:
                x = 0;
            check:
                if (page_change_from_rest) {
                    goto shifted;
                }
                left = ROW_X;
                name_x = ROW_NAME_X;
                goto positioned;
            } else {
                elapsed = PAGE_HALF_MOVE_STEPS - transition->remaining;
                if (elapsed >= delay) {
                    in_level =
                        1.0F - (elapsed - delay) * (1.0F / ROW_SLIDE_STEPS);
                    if (in_level > 1.0F) {
                        in_level = 1.0F;
                    }
                    if (in_level < 0.0F) {
                        in_level = 0.0F;
                    }
                    x = -(int)(in_level * in_level * row_slide_distance);
                } else {
                    x = -(int)row_slide_distance;
                }
                goto shifted;
            }
        case PAGE_LIST_CHANGE:
        case PAGE_LEVEL_UP_OPEN:
        case PAGE_LEVEL_UP_CLOSE: {
            elapsed = 2 * PAGE_HALF_MOVE_STEPS - transition->remaining;
            if (elapsed < delay) {
                x = 0;
            } else {
                elapsed -= delay;
                if (elapsed < ROW_SLIDE_STEPS) {
                    list_out_level = elapsed * (1.0F / ROW_SLIDE_STEPS);
                    if (list_out_level > 1.0F) {
                        move.level = 1.0F;
                        goto square_rise;
                    }
                    move.level = list_out_level;
                    goto clamp_rise;
                }
                list_back_level = 1.0F - (elapsed - ROW_SLIDE_STEPS) *
                                             (1.0F / ROW_SLIDE_STEPS);
                if (list_back_level > 1.0F) {
                    move.level = 1.0F;
                    goto square_rise;
                }
                move.level = list_back_level;
                goto clamp_rise;
            }
        hold_after_rise:
            if (page_change_from_rest) {
                goto shifted;
            }
            left = ROW_X;
            name_x = ROW_NAME_X;
            goto positioned;
        }
        default:
            x = transition->offset;
            goto shifted;
        }
    shifted:
        left = x + ROW_X;
        name_x = x + ROW_NAME_X;
    positioned:
        float alpha;
        short inset; // of the bar from left, in pixels

        // @hack redundant: both arms give alpha the same fade. the highlight
        // replaces the initial extra_advance
        if (menu_page_focused && request->index - request->first == row.place) {
            ends.spacing = FOCUSED_ROW_SPACING;
            row.size = FOCUSED_ROW_SIZE;
            move.name_scale = FOCUSED_NAME_SCALE;
            page.name_width = FOCUSED_NAME_WIDTH;
            alpha = left ? transition->fade_other : transition->fade_other;
            inset = 0;
            ends.right_offset = -12;
            move.extra_advance = -1;
        } else {
            ends.spacing = ROW_SPACING;
            move.name_scale = ROW_NAME_SCALE;
            row.size = ROW_SIZE;
            page.name_width = ROW_NAME_WIDTH;
            alpha = left ? transition->fade_other : transition->fade_other;
            inset = 5;
            ends.right_offset = -9;
            move.extra_advance = 0;
        }

        row.alpha = alpha * page.alpha;
        // @hack spelling: the conversion and shift fit in one expression, but a
        // barrier separates them
        unsigned int backdrop_alpha = (unsigned int)FLOAT_WORD(name.backdrop.w);
        _ReadWriteBarrier();
        page.backdrop_color = backdrop_alpha << 24;
        sprite_init(&sprite, ROW_LEFT_IMAGE, left + inset, list.y, BAR_ORDER);
        sprite.scale_x = sprite.scale_y = row.size;
        sprite.alpha = row.alpha;
        sprite_queue(&sprite);
        sprite_init(&sprite, ROW_MIDDLE_IMAGE,
                    left + inset +
                        float_to_int(floorf(row.size * ROW_MIDDLE_X)),
                    list.y, BAR_ORDER);
        sprite.scale_x = row.size * ROW_MIDDLE_STRETCH;
        sprite.scale_y = row.size;
        sprite.alpha = row.alpha;
        sprite_queue(&sprite);
        // @hack spelling: writes out sprite_init with a barrier after order,
        // though a call is enough
        int right_x = float_to_int(floorf(row.size * ROW_RIGHT_X));
        sprite.image = ROW_RIGHT_IMAGE;
        sprite.x = right_x + ends.right_offset + left + inset;
        sprite.y = list.y;
        sprite.order = BAR_ORDER;
        _WriteBarrier();
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
        sprite.flip_x = SPRITE_UNFLIPPED;
        sprite.flip_y = SPRITE_UNFLIPPED;
        sprite.blend = 0;
        sprite.shade = 1.0F;
        sprite.angle = 0.0F;
        sprite.color = -1;
        sprite.scale_y = row.size;
        sprite.scale_x = row.size;
        sprite.alpha = row.alpha;
        sprite_queue(&sprite);
        page.panel.color_top_right = page.panel.color_bottom_left =
            page.panel.color_bottom_right = OPAQUE_BLACK;
        struct {
            short width;
        } edge;
        edge.width = (short)(row.size * ROW_PANEL_WIDTH);
        page.panel.width = edge.width;
        ends.height = (short)(row.size * ROW_PANEL_HEIGHT);
        page.panel.height = ends.height;
        page.panel.blended = page.panel.blend = 0;
        page.panel.outline = 0;
        page.panel.x = left + ROW_PANEL_X;
        page.panel.y = list.y + ROW_PANEL_Y;
        page.panel.color = page.backdrop_color;
        page.panel.order = BACKDROP_ORDER;
        page.panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
        panel_queue(&page.panel);
        if (menu_page_focused && request->index - request->first == row.place) {
            highlight.w = row.alpha * page.pulse * 255.0F;
            // @hack redundant: every field set again, where only the color and
            // the order change
            page.panel.color_top_right = page.panel.color_bottom_left =
                page.panel.color_bottom_right = OPAQUE_BLACK;
            page.panel.x = left + ROW_PANEL_X;
            page.panel.y = list.y + ROW_PANEL_Y;
            move.extra_advance = 1;
            page.panel.width = edge.width;
            page.panel.height = ends.height;
            page.panel.blended = page.panel.blend = 0;
            page.panel.outline = 0;
            // @hack spelling: packs the color one channel at a time through a
            // reference, though color_pack(&highlight.x) is enough
            unsigned int &color = page.panel.color;
            color = (unsigned int)FLOAT_WORD(highlight.w);
            color <<= 8;
            color |= (unsigned int)FLOAT_WORD(highlight.x) & 0xff;
            color <<= 8;
            color |= (unsigned int)FLOAT_WORD(highlight.y) & 0xff;
            color <<= 8;
            color |= (unsigned int)FLOAT_WORD(highlight.z) & 0xff;
            page.panel.order = HIGHLIGHT_ORDER;
            page.panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
            panel_queue(&page.panel);
            // @hack redundant: rereads request->kinds here and below, though
            // kind is enough
            row_marked_not_used = request->kinds[request->first + row.place] ==
                                  INVENTORY_MARK_NOT_USED;
        }
        kind = request->kinds[request->first + row.place];
        if (kind == INVENTORY_MARK_LISTED || kind == INVENTORY_MARK_READY ||
            kind == INVENTORY_MARK_NOT_USED) {
            unsigned short id = request->ids[request->first + row.place];
            const char *text =
                text_for((list.group << TEXT_GROUP_SHIFT) | id, text_language);
            if ((request->choice == INVENTORY_CHOICE_DESCRIBED ||
                 request->choice == INVENTORY_CHOICE_MAPS) &&
                !text) {
                text = text_for((ITEM_NAMES_GROUP << TEXT_GROUP_SHIFT) | id,
                                text_language);
            }
            if (text) {
                // @hack type: (short)list.y adds a cast that the int list.y
                // does not need
                label_init(&name.label, text, name_x,
                           (short)list.y + float_to_int(move.name_scale *
                                                        ROW_NAME_MIDDLE_Y),
                           NAME_ORDER, menu_font);
                unsigned char label_kind =
                    request->kinds[request->first + row.place];
                name.label.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
                if (label_kind == INVENTORY_MARK_READY) {
                    name.ready_color.x = 255.0F;
                    name.ready_color.y = 255.0F;
                    name.ready_color.z = 0.0F;
                    name.ready_color.w = row.alpha * 255.0F;
                    vector_copy(&label_color, &name.ready_color);
                }
                name.label.scale_x = name.label.scale_y = move.name_scale;
                name.label.alpha = row.alpha;
                Vector box;
                label_measure(&box, &name.label);
                if (box.z > page.name_width) {
                    name.label.scale_x =
                        page.name_width / box.z * move.name_scale;
                }
                if (language == LANGUAGE_JAPANESE) {
                    name.label.place.y -= 2;
                }
                if (language != LANGUAGE_JAPANESE || page.names_ready) {
                    name.label.alpha *= ends.name_fade;
                    label_draw(&name.label);
                }
                name.white.x = 255.0F;
                name.white.y = 255.0F;
                name.white.z = 255.0F;
                name.white.w = 255.0F;
                vector_copy(&label_color, &name.white);
            }
        }
        list.y += move.extra_advance + (int)(ends.spacing * ROW_HEIGHT);
    }
}
