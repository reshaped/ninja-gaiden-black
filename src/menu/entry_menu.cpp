// the entry menu's labels, cursor and mark

#include <d3d8types.h>
#include <math.h>
#include "game/boot.h"
#include "input/pad.h"
#include "math/angle.h"
#include "math/ease.h"
#include "math/vector.h"
#include "menu/entry_menu.h"
#include "menu/level.h"
#include "menu/tween.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "screen/shade.h"
#include "sound/play.h"
#include "system/main.h"
#include "text/font.h"
#include "text/texts.h"
#include "ui/label.h"
#include "ui/sprite.h"
#include "menu/entry_menu/values.inc"

void __stdcall entry_label_reveal_queue(Label *label, EntryLabels *labels);
void __stdcall entry_label_place(EntryLabels *labels, MenuEntryList *list,
                                 unsigned int index, Label *label);
void __stdcall entry_cursor_move(EntryCursor *cursor, int state, int next);

// the cursor's mark and the reveal's bar
#define ENTRY_MARK_IMAGE 0xba
#define ENTRY_MARK_COLOR 0xff8181ff
#define ENTRY_MARK_ORDER 0x1df

#define ENTRY_LABEL_ORDER 0x1e0 // the labels', and so the shade's

float entry_label_scale = ENTRY_LABEL_SCALE_INITIAL;

int unread_428954 = ENTRY_UNREAD_FIRST_INITIAL;

int unread_428958 = ENTRY_UNREAD_SECOND_INITIAL;

// the alpha of a label the cursor is not on
float entry_label_dim_alpha = ENTRY_LABEL_DIM_ALPHA_INITIAL;

// the alphas between which the cursor's label pulses
float entry_label_pulse_low = ENTRY_LABEL_PULSE_LOW_INITIAL;
float entry_label_pulse_high = ENTRY_LABEL_PULSE_HIGH_INITIAL;
int entry_label_pulse_frames = ENTRY_LABEL_PULSE_FRAMES_INITIAL;

// how far the mark reaches past its label at either side, in pixels
short cursor_mark_padding = CURSOR_MARK_PADDING_INITIAL;

// the mark's place down from its label, in pixels. sprite_init narrows the
// sum to a short, so 0xffff is a pixel up
int cursor_mark_offset_y = CURSOR_MARK_OFFSET_Y_INITIAL;

float cursor_mark_scale_y = CURSOR_MARK_SCALE_Y_INITIAL;
float cursor_mark_alpha = CURSOR_MARK_ALPHA_INITIAL; // before its pulse

int unread_42897c = CURSOR_MARK_UNREAD_INITIAL;

float cursor_mark_image_width = CURSOR_MARK_IMAGE_WIDTH_INITIAL;

int cursor_mark_pulse_steps = CURSOR_MARK_PULSE_STEPS_INITIAL;
// how many times wider the pulse makes the mark
float cursor_mark_pulse_growth = CURSOR_MARK_PULSE_GROWTH_INITIAL;

// vertical spacing in pixels, indexed by the number of visible labels minus one
short entry_line_spacings[8] = {
#include "menu/entry_menu/entry_line_spacings.inc"
};

static inline float level_clamp_from(float value, float low)
{
    value = low > value ? low : value;
    return value > 1.0F ? 1.0F : value;
}

// how many of the first count entries are shown
static inline unsigned int entry_list_count_shown(MenuEntryList *list,
                                                  unsigned int count)
{
    unsigned int shown = 0;
    for (unsigned int i = 0; i < count; i++) {
        if (list->entries[i].shown) {
            shown++;
        }
    }
    return shown;
}

// how far mark's pulse has come, 0 to 1
static inline float cursor_mark_pulse(const CursorMark *mark)
{
    float part = (float)mark->steps / (float)cursor_mark_pulse_steps;
    return part > 1.0F ? 1.0F : part;
}

// skip locked entries and move by the requested number of steps from start.
// negative steps move backward. return the last index reached, or start if no
// entry qualifies
int entry_list_find_selectable(EntryMenu *menu, int start, int steps)
{
    int found = start;
    int left = steps;
    if (left > 0) {
        for (int i = start; i < (int)menu->list.count; i++) {
            if (i != start && menu->list.entries[i].on) {
                found = i;
                if (--left == 0) {
                    break;
                }
            }
        }
    } else if (left < 0) {
        for (int i = start; i >= 0; i--) {
            if (i != start && menu->list.entries[i].on) {
                found = i;
                if (++left == 0) {
                    break;
                }
            }
        }
    }
    return found;
}

// the screen flashes with the reveal sound. rise, hold and fall are in steps
#define ENTRY_REVEAL_SHADE_PRESET 2
#define ENTRY_REVEAL_SHADE_RISE 1
#define ENTRY_REVEAL_SHADE_HOLD 1
#define ENTRY_REVEAL_SHADE_FALL 16
#define ENTRY_REVEAL_SOUND 0x9e

void entry_labels_step(EntryLabels *labels)
{
    if (labels->reveal == ENTRY_REVEAL_RUNNING) {
        if (labels->reveal_steps == ENTRY_REVEAL_STEPS) {
            labels->reveal = ENTRY_REVEAL_NONE;
        } else {
            labels->reveal_steps++;
        }
        if (labels->reveal_steps == ENTRY_REVEAL_SOUND_STEP) {
            screen_shade_track_add(
                ENTRY_REVEAL_SHADE_PRESET, ENTRY_REVEAL_SHADE_RISE,
                ENTRY_REVEAL_SHADE_HOLD, ENTRY_REVEAL_SHADE_FALL);
            bank_sound_start(ENTRY_REVEAL_SOUND, SOUND_NO_UNIT);
        }
    }
    progress_step(&labels->fade);
    if (labels->fade.state.mode == PROGRESS_REST) {
        labels->curve = ENTRY_FADE_REST;
        if (labels->reveal == ENTRY_REVEAL_WAITING) {
            labels->reveal = ENTRY_REVEAL_RUNNING;
            labels->reveal_steps = 0;
        }
    }
}

#define ENTRY_REVEAL_RISE_STEPS 28 // a new label's
// a new label dims, as the cursor's brightens to its pulse
#define ENTRY_REVEAL_DIM_STEPS (ENTRY_REVEAL_STEPS - ENTRY_REVEAL_MARK_STEP)

void __stdcall entry_labels_draw(EntryLabels *labels, MenuEntryList *list,
                                 unsigned int selected)
{
    for (unsigned int i = 0; i < list->count; i++) {
        if (!list->entries[i].shown) {
            continue;
        }
        Label label;
        entry_label_place(labels, list, i, &label);
        if (list->entries[i].is_new && labels->reveal != ENTRY_REVEAL_NONE) {
            int step = labels->reveal_steps;
            if (step < ENTRY_REVEAL_MARK_STEP) {
                label.alpha = level_clamp_from(
                    step * (1.0F / ENTRY_REVEAL_RISE_STEPS), 0.0F);
            } else {
                label.alpha =
                    level_clamp_from(1.0F - (step - ENTRY_REVEAL_MARK_STEP) *
                                                (1.0F / ENTRY_REVEAL_DIM_STEPS),
                                     entry_label_dim_alpha);
            }
            if (step <= ENTRY_REVEAL_SOUND_STEP) {
                entry_label_reveal_queue(&label, labels);
            }
        } else if (i == selected) {
            int step = labels->reveal == ENTRY_REVEAL_NONE
                           ? ENTRY_REVEAL_STEPS
                           : labels->reveal_steps;
            float brightened =
                level_clamp_from((step - ENTRY_REVEAL_MARK_STEP) *
                                     (1.0F / ENTRY_REVEAL_DIM_STEPS),
                                 0.0F);
            float low =
                (entry_label_pulse_low - entry_label_dim_alpha) * brightened +
                entry_label_dim_alpha;
            float high = (entry_label_pulse_high - low) * brightened + low;
            label.alpha = (sinf((float)system_state.frame_count /
                                entry_label_pulse_frames * TURN_RADIANS) +
                           1.0F) *
                              (high - low) * 0.5F +
                          low;
            if (labels->curve == ENTRY_FADE_SQUARE) {
                label.alpha *= ease_inline(EASE_OUT_SQUARE,
                                           progress_value_update(&labels->fade),
                                           0.0F, 1.0F);
            } else if (labels->curve == ENTRY_FADE_CUBE) {
                label.alpha *= ease_inline(EASE_IN_CUBIC,
                                           progress_value_update(&labels->fade),
                                           0.0F, 1.0F);
            } else {
                label.alpha *= progress_value_update(&labels->fade);
            }
        } else {
            label.alpha = entry_label_dim_alpha;
            if (labels->curve == ENTRY_FADE_SQUARE) {
                label.alpha *= ease_inline(EASE_IN_SQUARE,
                                           progress_value_update(&labels->fade),
                                           0.0F, 1.0F);
            } else if (labels->curve == ENTRY_FADE_CUBE) {
                label.alpha *= ease_inline(EASE_IN_CUBIC,
                                           progress_value_update(&labels->fade),
                                           0.0F, 1.0F);
            } else {
                label.alpha *= progress_value_update(&labels->fade);
            }
        }
        label_draw(&label);
    }
    screen_shade.order = ENTRY_LABEL_ORDER;
    screen_shade.bucket = DRAW_LAST;
    screen_shade.tracks_only = 1;
}

void entry_labels_open(EntryLabels *labels, MenuEntryList *list)
{
    labels->fade.state.mode = PROGRESS_RISE;
    labels->fade.state.elapsed = 0;
    labels->fade.state.value = 0.0F;
    labels->curve = ENTRY_FADE_STRAIGHT;
    labels->reveal = ENTRY_REVEAL_NONE;
    labels->reveal_steps = 0;
    for (unsigned int i = 0; i < list->count; i++) {
        if (list->entries[i].is_new) {
            labels->reveal = ENTRY_REVEAL_WAITING;
            break;
        }
    }
}

void entry_labels_open_cubic(EntryLabels *labels, MenuEntryList *list)
{
    labels->fade.state.mode = PROGRESS_RISE;
    labels->fade.state.elapsed = 0;
    labels->fade.state.value = 0.0F;
    labels->curve = ENTRY_FADE_CUBE;
    labels->reveal = ENTRY_REVEAL_NONE;
    labels->reveal_steps = 0;
    for (unsigned int i = 0; i < list->count; i++) {
        if (list->entries[i].is_new) {
            labels->reveal = ENTRY_REVEAL_WAITING;
            break;
        }
    }
}

#define ENTRY_REVEAL_BAR_PADDING 30.0F // past the label at either side
#define ENTRY_REVEAL_BAR_RISE 2 // above the label's middle
#define ENTRY_REVEAL_BAR_ALPHA 0.4F
#define ENTRY_MARK_IMAGE_WIDTH 100.0F

// queue the bar that a new label is revealed by. it rises from nothing to
// full height by ENTRY_REVEAL_SOUND_STEP, and narrows from twice its final
// width
void __stdcall entry_label_reveal_queue(Label *label, EntryLabels *labels)
{
    Vector box;
    Sprite sprite;
    label_measure(&box, label);
    int steps = labels->reveal_steps;
    float part = steps * (1.0F / ENTRY_REVEAL_SOUND_STEP);
    float grown;
    if (0.0F > part) {
        grown = 0.0F;
    } else {
        // @hack redundant: a loop takes the part twice instead of one
        // level_clamp_from(part, 0.0F) call
        for (int i = 0; i < 2; i++) {
            grown = part;
            part = steps * (1.0F / ENTRY_REVEAL_SOUND_STEP);
        }
        if (part > 1.0F) {
            grown = 1.0F;
        }
    }
    sprite_init(&sprite, ENTRY_MARK_IMAGE,
                present_parameters.BackBufferWidth / 2,
                (int)box.y - ENTRY_REVEAL_BAR_RISE, ENTRY_MARK_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.scale_x = (1.0F - grown + 1.0F) *
                     (box.z + ENTRY_REVEAL_BAR_PADDING * 2) *
                     (1.0F / ENTRY_MARK_IMAGE_WIDTH);
    sprite.scale_y = grown;
    sprite.color = ENTRY_MARK_COLOR;
    sprite.alpha = grown * ENTRY_REVEAL_BAR_ALPHA;
    sprite_queue(&sprite);
}

#define ENTRY_LABEL_GROUP 9

// set label up for the entry at index, in its place in the column
void __stdcall entry_label_place(EntryLabels *labels, MenuEntryList *list,
                                 unsigned int index, Label *label)
{
    unsigned int before = entry_list_count_shown(list, index);
    short spacing =
        entry_line_spacings[entry_list_count_shown(list, list->count) - 1];
    unsigned short middle = labels->middle;
    unsigned int id = TEXT_ID(ENTRY_LABEL_GROUP, labels->first_text + index);
    // @hack redundant: count the whole list's shown labels again instead of
    // saving the count that picks the spacing
    short y =
        middle +
        (int)(((float)before -
               (float)(entry_list_count_shown(list, list->count) - 1) * 0.5F) *
              spacing);
    // @bug mismatched-call: text_for expects text_language. passing language
    // works for 0 and 1 because their entry labels match. a higher value from
    // another title leaves the label missing and the cursor mark size unset
    label_init(label, text_for(id, language),
               present_parameters.BackBufferWidth / 2, y, ENTRY_LABEL_ORDER,
               FONT_OTHER);
    label->anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    label->scale_x = label->scale_y = entry_label_scale;
}

void __stdcall entry_cursor_update(EntryCursor *cursor, Pad pad,
                                   EntryMenu *menu)
{
    int state = cursor->state;
    switch (cursor->state) {
    case ENTRY_CURSOR_REST:
        if (cursor->move_bits & pad.pressed) {
            state = ENTRY_CURSOR_PRESSED;
        }
        break;
    case ENTRY_CURSOR_ARRIVED:
        if (cursor->move_bits & pad.held) {
            state = ENTRY_CURSOR_REPEATING;
        }
        break;
    }
    if (state != cursor->state) {
        int steps;
        if (cursor->forward & pad.held) {
            steps = 1;
        } else {
            steps = (cursor->back & pad.held) ? -1 : 0;
        }
        int next = entry_list_find_selectable(menu, cursor->current, steps);
        if (next != cursor->current) {
            entry_cursor_move(cursor, state, next);
        }
    }
    if (cursor->state == ENTRY_CURSOR_REST) {
        return;
    }
    if (cursor->state == ENTRY_CURSOR_ARRIVED) {
        cursor->state = ENTRY_CURSOR_REST;
    } else if (cursor->left == 0) {
        cursor->state = ENTRY_CURSOR_ARRIVED;
        cursor->current = cursor->next;
        cursor->length = 0;
    } else {
        cursor->left--;
    }
}

void __stdcall entry_cursor_move(EntryCursor *cursor, int state, int next)
{
    bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
    cursor->next = next;
    cursor->state = state;
    switch (state) {
    case ENTRY_CURSOR_PRESSED:
        cursor->left = cursor->press_steps;
        break;
    case ENTRY_CURSOR_REPEATING:
        cursor->left = cursor->hold_steps;
        break;
    }
    cursor->length = cursor->left;
}

void __stdcall cursor_mark_step_queue(MenuEntryList *list, EntryLabels *labels,
                                      CursorMark *mark, EntryCursor *cursor,
                                      float alpha)
{
    if (mark->level.time < mark->level.duration) {
        mark->level.time++;
    }
    if (mark->pulsing) {
        mark->steps++;
    }
    Vector from;
    Vector to;
    Label label;
    entry_label_place(labels, list, cursor->current, &label);
    label_measure(&from, &label);
    entry_label_place(labels, list, cursor->next, &label);
    label_measure(&to, &label);
    float moved = cursor->length == 0
                      ? 0.0F
                      : 1.0F - (float)cursor->left / (float)cursor->length;
    float eased = cursor->state == ENTRY_CURSOR_PRESSED
                      ? ease_inline(EASE_OUT_SQUARE, moved, 0.0F, 1.0F)
                      : moved;
    float width = (to.z - from.z) * eased + from.z;
    Sprite sprite;
    sprite_init(&sprite, ENTRY_MARK_IMAGE,
                present_parameters.BackBufferWidth / 2,
                (int)((to.y - from.y) * eased + from.y) + cursor_mark_offset_y,
                ENTRY_MARK_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.scale_x =
        (cursor_mark_padding * 2 + width) / cursor_mark_image_width *
        (!mark->pulsing
             ? 1.0F
             : (cursor_mark_pulse_growth - 1.0F) * cursor_mark_pulse(mark) +
                   1.0F);
    sprite.scale_y = (!mark->pulsing ? 1.0F : 1.0F - cursor_mark_pulse(mark)) *
                     cursor_mark_scale_y;
    sprite.color = ENTRY_MARK_COLOR;
    float fade = !mark->pulsing
                     ? cursor_mark_alpha
                     : (1.0F - cursor_mark_alpha) * cursor_mark_pulse(mark) +
                           cursor_mark_alpha;
    sprite.alpha = tween_now(&mark->level) * fade * alpha;
    sprite_queue(&sprite);
}
