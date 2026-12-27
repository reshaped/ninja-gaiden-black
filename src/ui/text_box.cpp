// the text boxes and their tweens, and the captions, the prompt and the
// subtitles that open in them

#include <d3d8types.h>
#include <math.h>
#include <stddef.h>
#include <string.h>
#include "game/boot.h"
#include "game/frame.h"
#include "game/mode.h"
#include "game/play.h"
#include "hud/unit_bars.h"
#include "input/pad.h"
#include "map/ids.h"
#include "map/map.h"
#include "math/float.h"
#include "math/float_quotient.h"
#include "math/vector.h"
#include "menu/style.h"
#include "render/color.h"
#include "render/graphics.h"
#include "render/quad.h"
#include "save/system_save.h"
#include "scene/scene.h"
#include "system/main.h"
#include "text/font.h"
#include "text/texts.h"
#include "ui/bank_slots.h"
#include "ui/label.h"
#include "ui/message_window.h"
#include "ui/sprite.h"
#include "ui/sprite_animation.h"
#include "ui/text_box.h"
#include "ui/text_box/text.inc"

#define TEXT_BOX_TWEENS 100 // the pool the boxes share
#define TEXT_BOX_ORDER 480
// a closed box's label stands this far above the screen's foot, in pixels
#define TEXT_BOX_FOOT_MARGIN 40
#define TIMED_TEXTS 680

// how long the boxes and their animations fade, in 60ths of a second
#define CAPTION_FADE_DURATION 20
#define PROMPT_FADE_DURATION 5
#define FADED_BOX_FADE_DURATION 5
#define WINDOW_FADE_DURATION 20

// the bar behind a caption, whose middle is stretched to the text's width
#define CAPTION_BAR_LEFT_IMAGE 0x22
#define CAPTION_BAR_MIDDLE_IMAGE 0x23
#define CAPTION_BAR_RIGHT_IMAGE 0x24
// the images' size, in pixels
#define CAPTION_BAR_IMAGE_HEIGHT 32.0F
#define CAPTION_BAR_MIDDLE_WIDTH 12.0F
#define CAPTION_BAR_COLOR 0x7f000000
#define CAPTION_BAR_END_SCALE 2.0F

// subtitle timings in 60ths of a second. progressive mode doubles the step
// counts for fade-in, hold and fade-out
struct TimedText {
    unsigned short text; // in SUBTITLE_TEXT_GROUP
    unsigned short fade_in;
    unsigned short hold;
    unsigned short fade_out;
};

// prompt_state's values. nothing sets 2
enum PromptState { PROMPT_NONE, PROMPT_SHOWN, PROMPT_FADING = 3 };

// free the tween but keep closes_box. a linked tween stays on the list
// until the next unpaused step
//
// @hack spelling: the clearing order differs from declaration order
static inline void text_box_tween_clear(TextBoxTween *tween)
{
    tween->from = 0.0F;
    tween->to = 0.0F;
    tween->top = 0.0F;
    tween->bottom = 0.0F;
    tween->period = 0.0F;
    tween->start_step = 0;
    tween->steps = 0;
    tween->step = 0;
    tween->box = -1;
    tween->target = 0;
    tween->next = 0;
    tween->curve = 0;
    tween->waits_while_paused = 1;
}

static inline int text_box_is_busy(unsigned short index)
{
    if (index >= TEXT_BOXES) {
        return 1;
    }
    TextBox *box = &text_boxes[index];
    return box->label.cut || box->label.revealing ||
           (index != SHOP_BOX && (message_strip_state || message_window_state));
}

static inline int text_box_request_is_valid(const TextBoxRequest *request)
{
    return request->box < TEXT_BOXES && request->text &&
           request->anchor <= ANCHOR(ANCHOR_END, ANCHOR_END) &&
           request->mode < TEXT_BOX_MODES;
}

TimedText timed_texts[TIMED_TEXTS] = {
#include "ui/text_box/timed_texts.inc"
};

TextBoxTween text_box_tweens[TEXT_BOX_TWEENS];

TextBox text_boxes[TEXT_BOXES];

float text_box_fades[TEXT_BOXES];

// what each box's label_draw last returned. nothing reads it
int text_box_draw_lines[TEXT_BOXES];

// 1 from a prompt_request to the prompt's next step
int prompt_requested = 0;

// 1 from prompt_open to a fade out or a close
int prompt_shown = 0;

unsigned char prompt_state = 0; // a PromptState

// box's tweens must be free already, for its list is dropped
void text_box_close_at_once(TextBox *box)
{
    // @hack type: cast the places to unsigned short, although ints are enough
    label_init(&box->label, 0,
               (unsigned short)(present_parameters.BackBufferWidth / 2),
               (unsigned short)(present_parameters.BackBufferHeight -
                                TEXT_BOX_FOOT_MARGIN),
               TEXT_BOX_ORDER, 0);
    box->step = -1;
    box->open = 0;
    box->index = 0;
    box->tweens = 0;
}

// only use a requested order strictly between these limits
#define ORDER_FLOOR 300
#define ORDER_CEILING 512

// open box with a label made from request. its tweens must be free already, for
// its list is dropped
void text_box_set(TextBox *box, TextBoxRequest *request)
{
    label_init(&box->label, request->text, request->x, request->y,
               TEXT_BOX_ORDER, request->font);
    box->step = 0;
    box->open = 1;
    box->index = request->box;
    box->tweens = 0;
    box->label.scale_x = request->scale_x;
    box->label.scale_y = request->scale_y;
    box->label.alpha = request->alpha;
    box->label.anchor = request->anchor;
    box->holds = request->holds;
    box->mode = request->mode;
    if (request->order > ORDER_FLOOR && request->order < ORDER_CEILING) {
        box->label.place.order = request->order;
    } else {
        box->label.place.order = TEXT_BOX_ORDER;
    }
    box->label.line_limit = request->line_limit;
    box->label.mode = request->mode;
    box->timing = request->timing;
}

void text_boxes_reset(void)
{
    float *alpha = &text_boxes[0].label.alpha;
    int x = present_parameters.BackBufferWidth / 2;
    int y = present_parameters.BackBufferHeight - TEXT_BOX_FOOT_MARGIN;
    float *value = text_box_fades;
    for (int i = TEXT_BOXES; i; i--, value++) {
        *value = 1.0F;
    }
    int *line = text_box_draw_lines;
    for (int i = TEXT_BOXES; i; i--, line++) {
        *line = 0;
    }
    for (int i = TEXT_BOXES; i; i--) {
        TextBox *box =
            (TextBox *)((char *)alpha - offsetof(TextBox, label.alpha));
        label_init_alpha_first(&box->label, 0, x, y, TEXT_BOX_ORDER, 0);
        box->step = -1;
        box->open = 0;
        box->index = 0;
        box->tweens = 0;
        alpha = &box[1].label.alpha;
    }
    TextBoxTween *tween = text_box_tweens;
    for (int i = TEXT_BOX_TWEENS; i; i--, tween++) {
        text_box_tween_clear(tween);
    }
    text_box_advance_buttons = TEXT_BOX_ADVANCE_BUTTONS;
}

// a TWEEN_PULSE falls from PULSE_LOW + PULSE_SPAN to PULSE_LOW over a second,
// and rises back over the next. both are in 256ths
#define PULSE_LOW 64.0F
#define PULSE_SPAN 166.0F

void text_box_tweens_step(TextBox *box)
{
    if (box->mode != TEXT_BOX_CAPTION || !world_paused) {
        box->step++;
    }
    float value;
    TextBoxTween *previous = 0;
    for (TextBoxTween *tween = box->tweens; tween;
         previous = tween, tween = tween->next) {
        if (tween->curve == TWEEN_REVEAL) {
            continue;
        }
        short hold = (tween->waits_while_paused != 0 && world_paused)
                         ? tween->waits_while_paused
                         : 0;
        if (hold == 0) {
            int step = tween->step++;
            int steps = tween->steps;
            int end = (steps >= 0 && step >= steps) ? tween->steps : -1;
            // @bug memory: the label still points to a completed
            // TWEEN_LABEL_EFFECT after the tween is freed. clearing it resets
            // the curve to TWEEN_LINEAR, so label_effect_apply queues no
            // character
            if (end < 0) {
                // @bug arithmetic: a tween of one step divides by 0. a
                // TWEEN_LINEAR one then stores a value that is not a
                // number in place of its end
                float per_step = (tween->to - tween->from) / (steps - 1);
                // @bug uninitialized: only TWEEN_LINEAR and TWEEN_PULSE set
                // value. text_box_tween_add also accepts easing, cubic,
                // TWEEN_SHAKE and TWEEN_STILL curves. for targets below
                // TWEEN_LABEL_EFFECT those curves reuse the previous result
                // from this call, or uninitialized stack data if there is none
                switch (tween->curve) {
                case TWEEN_LINEAR:
                    value = step * per_step + tween->from;
                    break;
                case TWEEN_PULSE: {
                    int period = steps_per_second;
                    int phase = step % (period * 2);
                    float rate = PULSE_SPAN / period;
                    int distance =
                        phase - period > 0 ? phase - period : -(phase - period);
                    value = (int)(FLOAT_QUOTIENT(
                                ((distance * rate + PULSE_LOW) * 10.0F + 5.0F),
                                10.0F)) /
                            256.0F;
                    break;
                }
                }
                switch (tween->target) {
                case TWEEN_ALPHA:
                    if (value > 1.0F) {
                        value = 1.0F;
                    } else if (value < 0.0F) {
                        value = 0.0F;
                    }
                    box->label.alpha = value;
                    break;
                case TWEEN_SHADE:
                    box->label.shade = value;
                    break;
                case TWEEN_X:
                    box->label.place.x = value;
                    break;
                case TWEEN_Y:
                    box->label.place.y = value;
                    break;
                case TWEEN_LABEL_EFFECT:
                    box->step = 0;
                    break;
                }
            } else if (previous) {
                // @bug memory: the closes_box tween leaves the list before
                // text_box_close frees the remaining tweens. the removed tween
                // stays allocated until text_boxes_reset
                previous->next = tween->next;
                if (tween->closes_box) {
                    text_box_close(box->index);
                    return;
                }
                text_box_tween_clear(tween);
                tween = previous;
            } else {
                if (tween->closes_box) {
                    text_box_close(box->index);
                    return;
                }
                box->tweens = tween->next;
                text_box_tween_clear(tween);
                // @bug logic: the new first tween is not moved this step,
                // since the for's advance steps past it
                tween = box->tweens;
                if (!tween) {
                    return;
                }
            }
        }
    }
}

// a TEXT_BOX_CAPTION box's steps
#define CAPTION_FADE_OUT_STEP 80
#define CAPTION_CLOSE_STEP 120

void text_boxes_step(void)
{
    TextBox *box = text_boxes;
    for (int i = 0; i < TEXT_BOXES; i++, box++) {
        if (!box->open) {
            continue;
        }
        switch (box->mode) {
        case TEXT_BOX_PROMPT:
            if (!prompt_requested && prompt_state != PROMPT_FADING) {
                prompt_close();
            }
            prompt_requested = 0;
            break;
        case TEXT_BOX_CAPTION:
            // @bug logic: a paused world holds step. a pause that starts at
            // CAPTION_FADE_OUT_STEP adds these fades again on every call, until
            // the pools are full and other boxes can't add theirs
            if (box->step == CAPTION_FADE_OUT_STEP) {
                // @hack spelling: assign holds last, out of field order
                TweenRequest fade;
                fade.to = 0.0F;
                fade.duration = CAPTION_FADE_DURATION;
                fade.index = box->index;
                fade.target = TWEEN_ALPHA;
                fade.curve = TWEEN_LINEAR;
                fade.ends_owner = 0;
                fade.waits_while_paused = 1;
                fade.holds = box->holds;
                text_box_tween_add(&fade);
                fade.index = CAPTION_ANIMATION;
                sprite_tween_add(&fade);
                fade.index = CAPTION_ANIMATION + 1;
                sprite_tween_add(&fade);
                fade.index = CAPTION_ANIMATION + 2;
                sprite_tween_add(&fade);
            }
            if (box->step >= CAPTION_CLOSE_STEP) {
                text_box_close(box->index);
                sprite_animation_reset(CAPTION_ANIMATION);
                sprite_animation_reset(CAPTION_ANIMATION + 1);
                sprite_animation_reset(CAPTION_ANIMATION + 2);
            }
            break;
        case TEXT_BOX_SUBTITLE: {
            if (box->timing >= TIMED_TEXTS) {
                text_box_close(box->index);
                break;
            }
            TimedText *entry = &timed_texts[box->timing];
            unsigned short fade_in = entry->fade_in;
            unsigned short hold = entry->hold;
            unsigned short fade_out = entry->fade_out;
            if (present_parameters.Flags & D3DPRESENTFLAG_PROGRESSIVE) {
                fade_in *= 2;
                hold *= 2;
                fade_out *= 2;
            }
            if (box->step == fade_in + hold) {
                // @hack spelling: store ends_owner last, breaking
                // declaration order
                TweenRequest fade;
                fade.to = 0.0F;
                fade.duration = fade_out;
                fade.index = box->index;
                fade.target = TWEEN_ALPHA;
                fade.curve = TWEEN_LINEAR;
                fade.holds = box->holds;
                fade.waits_while_paused = 0;
                fade.ends_owner = 1;
                text_box_tween_add(&fade);
            }
            break;
        }
        case TEXT_BOX_WINDOW:
            // @hack spelling: each fade sets holds last, out of
            // declaration order
            if (message_window_state == MESSAGE_OPEN &&
                (pads[player_pads[0]].pressed & text_box_advance_buttons) &&
                !box->tweens) {
                if (box->label.cut) {
                    TweenRequest fade;
                    fade.to = 0.0F;
                    fade.duration = WINDOW_FADE_DURATION;
                    fade.index = box->index;
                    fade.target = TWEEN_ALPHA;
                    fade.curve = TWEEN_LINEAR;
                    fade.ends_owner = 0;
                    fade.waits_while_paused = 0;
                    fade.holds = 0;
                    text_box_tween_add(&fade);
                } else {
                    text_box_advance(box->index);
                }
            }
            if (box->label.cut == 1 && box->tweens) {
                TextBoxTween *tween = box->tweens;
                if (tween->steps == tween->step && box->label.alpha == 0.0F) {
                    if (label_advance(&box->label, box->holds, box->mode)) {
                        text_box_close(box->index);
                    } else {
                        TweenRequest fade;
                        fade.to = 1.0F;
                        fade.duration = WINDOW_FADE_DURATION;
                        fade.index = box->index;
                        fade.target = TWEEN_ALPHA;
                        fade.curve = TWEEN_LINEAR;
                        fade.ends_owner = 0;
                        fade.waits_while_paused = 0;
                        fade.holds = 0;
                        text_box_tween_add(&fade);
                    }
                }
            }
            break;
        case TEXT_BOX_FADED:
        case TEXT_BOX_TYPED:
        case TEXT_BOX_HELD_CAPTION:
            break;
        case TEXT_BOX_MESSAGE:
        default:
            if (message_strip_state != MESSAGE_OPEN) {
                continue;
            }
            if (pads[player_pads[0]].pressed & text_box_advance_buttons) {
                text_box_advance(box->index);
            }
            break;
        }
        text_box_tweens_step(box);
        if ((scene_state == SCENE_STARTING || scene_state == SCENE_RUNNING ||
             scene_state == SCENE_WAITING) &&
            system_state.unk_f4) {
            continue;
        }
        if (box->mode == TEXT_BOX_FADED || box->mode == TEXT_BOX_SUBTITLE) {
            if (system_save.subtitles) {
                text_box_draw_lines[i] = label_draw(&box->label);
            }
        } else {
            text_box_draw_lines[i] = label_draw(&box->label);
        }
    }
}

#define FADED_IN_ALPHA 0.7F
#define FONT_OTHER_SMALL_SCALE 0.85F
#define ENLARGED_SCALE 1.1F
// the widest a TEXT_BOX_MESSAGE box's first page is drawn, in pixels
#define MESSAGE_WIDTH_MAX 530.0F
// how long a typed character takes to come in, in 60ths of a second. a text's
// @W code adds to it (ui/label.h)
#define REVEAL_DURATION 3

int text_box_open(TextBoxRequest *request)
{
    TextBox *box = &text_boxes[request->box];
    // @bug memory: outside TEXT_BOX_FADED the code reads box->open before
    // text_box_is_busy checks the index. an index at or above TEXT_BOXES reads
    // past text_boxes before the request is refused
    if (request->mode != TEXT_BOX_FADED && box->open) {
        return 0;
    }
    if (text_box_is_busy(request->box)) {
        return 0;
    }
    if (!text_box_request_is_valid(request)) {
        return 0;
    }
    TextBoxTween *tween = box->tweens;
    while (tween) {
        TextBoxTween *next = tween->next;
        text_box_tween_clear(tween);
        tween = next;
    }
    if (request->font == FONT_OTHER_SMALL) {
        request->font = FONT_OTHER;
        request->scale_x *= FONT_OTHER_SMALL_SCALE;
        request->scale_y *= FONT_OTHER_SMALL_SCALE;
    }
    if (request->mode == TEXT_BOX_FADED) {
        request->scale_x *= ENLARGED_SCALE;
        request->scale_y *= ENLARGED_SCALE;
    } else if (request->mode == TEXT_BOX_MESSAGE) {
        request->scale_x *= ENLARGED_SCALE;
        request->scale_y *= ENLARGED_SCALE;
        Label label;
        label_init(&label, request->text, request->x, request->y,
                   TEXT_BOX_ORDER, request->font);
        label.scale_x = request->scale_x;
        label.scale_y = request->scale_y;
        Vector extent;
        label_measure(&extent, &label);
        if (extent.z > MESSAGE_WIDTH_MAX) {
            float narrowing = MESSAGE_WIDTH_MAX / extent.z;
            request->scale_x *= narrowing;
        }
    }
    text_box_set(box, request);
    // @hack spelling: four arms set holds after their other fields, breaking
    // declaration order
    //
    // @bug logic: the fades below for the animations never show. each opener
    // sets its animations after this returns, and that frees the tweens added
    // to them here. the bar and the border then appear whole at once, around
    // text that fades in
    TweenRequest tween_request;
    switch (request->mode) {
    case TEXT_BOX_PROMPT:
        tween_request.to = FADED_IN_ALPHA;
        tween_request.duration = PROMPT_FADE_DURATION;
        tween_request.index = request->box;
        tween_request.target = TWEEN_ALPHA;
        tween_request.curve = TWEEN_LINEAR;
        tween_request.ends_owner = 0;
        tween_request.waits_while_paused = 1;
        tween_request.holds = request->holds;
        text_box_tween_add(&tween_request);
        label_effect_finish(&box->label);
        tween_request.index = PROMPT_ANIMATION;
        sprite_tween_add(&tween_request);
        tween_request.index = PROMPT_ANIMATION + 1;
        sprite_tween_add(&tween_request);
        return 1;
    case TEXT_BOX_CAPTION:
        tween_request.to = FADED_IN_ALPHA;
        tween_request.duration = CAPTION_FADE_DURATION;
        tween_request.index = request->box;
        tween_request.target = TWEEN_ALPHA;
        tween_request.curve = TWEEN_LINEAR;
        tween_request.ends_owner = 0;
        tween_request.waits_while_paused = 1;
        tween_request.holds = request->holds;
        text_box_tween_add(&tween_request);
        label_effect_finish(&box->label);
        tween_request.index = CAPTION_ANIMATION;
        sprite_tween_add(&tween_request);
        tween_request.index = CAPTION_ANIMATION + 1;
        sprite_tween_add(&tween_request);
        tween_request.index = CAPTION_ANIMATION + 2;
        sprite_tween_add(&tween_request);
        return 1;
    case TEXT_BOX_HELD_CAPTION:
        // holds supplies waits_while_paused. held_caption_open leaves holds
        // clear, so the fades continue during a pause
        tween_request.to = FADED_IN_ALPHA;
        tween_request.duration = CAPTION_FADE_DURATION;
        tween_request.index = request->box;
        tween_request.target = TWEEN_ALPHA;
        tween_request.curve = TWEEN_LINEAR;
        tween_request.holds = 0;
        tween_request.ends_owner = 0;
        tween_request.waits_while_paused = request->holds;
        text_box_tween_add(&tween_request);
        label_effect_finish(&box->label);
        tween_request.index = HELD_CAPTION_ANIMATION;
        sprite_tween_add(&tween_request);
        tween_request.index = HELD_CAPTION_ANIMATION + 1;
        sprite_tween_add(&tween_request);
        tween_request.index = HELD_CAPTION_ANIMATION + 2;
        sprite_tween_add(&tween_request);
        return 1;
    case TEXT_BOX_FADED:
        box->label.alpha = 0.0F;
        tween_request.to = 1.0F;
        tween_request.duration = FADED_BOX_FADE_DURATION;
        tween_request.index = request->box;
        tween_request.target = TWEEN_ALPHA;
        tween_request.curve = TWEEN_LINEAR;
        tween_request.holds = 0;
        tween_request.ends_owner = 0;
        tween_request.waits_while_paused = 0;
        break;
    case TEXT_BOX_WINDOW:
        box->label.alpha = 0.0F;
        tween_request.to = 1.0F;
        tween_request.duration = WINDOW_FADE_DURATION;
        tween_request.index = request->box;
        tween_request.target = TWEEN_ALPHA;
        tween_request.curve = TWEEN_LINEAR;
        tween_request.ends_owner = 0;
        tween_request.waits_while_paused = 0;
        tween_request.holds = request->holds;
        break;
    case TEXT_BOX_SUBTITLE:
        return 1;
    case TEXT_BOX_MESSAGE:
    case TEXT_BOX_TYPED:
    default:
        box->label.revealing = 1;
        tween_request.to = 0.0F;
        tween_request.duration = REVEAL_DURATION;
        tween_request.index = request->box;
        tween_request.target = TWEEN_LABEL_EFFECT;
        tween_request.curve = TWEEN_REVEAL;
        tween_request.ends_owner = 0;
        tween_request.waits_while_paused = 1;
        tween_request.holds = request->holds;
        break;
    }
    text_box_tween_add(&tween_request);
    return 1;
}

#define FADE_OUT_ALPHA_MIN 0.1F // a fainter box closes without a fade

int text_box_close(unsigned short index)
{
    if (index >= TEXT_BOXES) {
        return 0;
    }
    TextBox *box = &text_boxes[index];
    // @bug memory: box->tweens still points to the first freed tween.
    // any new fade goes after it. until the next unpaused step, another
    // box can reuse the freed tween and detach the fade. a freed tween
    // also keeps closes_box. removing an old closing fade closes the
    // box again and links another fade after the freed tween. the box
    // repeats the close every step without fading.
    //
    // @bug memory: a label can still point to its freed effect. label_draw
    // reads the cleared TWEEN_LINEAR curve and draws no text during the
    // fade below
    TextBoxTween *tween = box->tweens;
    while (tween) {
        TextBoxTween *next = tween->next;
        text_box_tween_clear(tween);
        tween = next;
    }
    if (box->holds) {
        if (message_strip_state == MESSAGE_OPEN) {
            message_strip_close_and_release();
        }
        if (message_window_state == MESSAGE_OPEN) {
            message_window_close_and_release();
        }
    }
    TweenRequest fade;
    if (box->mode == TEXT_BOX_WINDOW && box->label.alpha > FADE_OUT_ALPHA_MIN &&
        message_window_state == MESSAGE_CLOSING) {
        fade.duration = WINDOW_FADE_DURATION;
        fade.index = box->index;
    } else if (box->mode == TEXT_BOX_FADED &&
               box->label.alpha > FADE_OUT_ALPHA_MIN) {
        fade.duration = FADED_BOX_FADE_DURATION;
        fade.index = box->index;
    } else {
        if (box->mode == TEXT_BOX_PROMPT) {
            prompt_state = PROMPT_NONE;
        }
        text_box_fades[index] = 1.0F;
        text_box_close_at_once(box);
        return 1;
    }
    // @hack spelling: set ends_owner last rather than following
    // declaration order
    fade.to = 0.0F;
    fade.target = TWEEN_ALPHA;
    fade.curve = TWEEN_LINEAR;
    fade.holds = 0;
    fade.waits_while_paused = 0;
    fade.ends_owner = 1;
    text_box_tween_add(&fade);
    return 1;
}

int text_box_advance(unsigned short index)
{
    if (index >= TEXT_BOXES) {
        return 0;
    }
    TextBox *box = &text_boxes[index];
    if (label_advance(&box->label, box->holds, box->mode)) {
        text_box_close(index);
    }
    return 1;
}

int text_box_tween_add(const TweenRequest *request)
{
    if (!request) {
        return 0;
    }
    if (request->target >= TWEEN_TARGETS) {
        return 0;
    }
    if (request->curve >= TWEEN_CURVES) {
        return 0;
    }
    TextBox *box = &text_boxes[request->index];
    if (box->open != 1) {
        return 0;
    }
    int i;
    TextBoxTween *tween = text_box_tweens;
    for (i = 0; i < TEXT_BOX_TWEENS; i++, tween++) {
        if (tween->box < 0) {
            break;
        }
    }
    if (i >= TEXT_BOX_TWEENS) {
        return 0;
    }
    text_box_tween_clear(tween);
    tween->steps = SIXTIETHS_IN_STEPS(request->duration);
    tween->start_step = box->step;
    tween->to = request->to;
    tween->target = request->target;
    tween->box = request->index;
    tween->curve = request->curve;
    tween->closes_box = request->ends_owner;
    tween->waits_while_paused = request->waits_while_paused;
    switch (tween->target) {
    case TWEEN_ALPHA:
        tween->from = box->label.alpha;
        break;
    case TWEEN_SHADE:
        tween->from = box->label.shade;
        break;
    case TWEEN_X:
        tween->from = box->label.place.x;
        break;
    case TWEEN_Y:
        tween->from = box->label.place.y;
        break;
    case TWEEN_LABEL_EFFECT:
        tween->from = 0.0F;
        // @bug logic: TWEEN_REVEAL leaves label.revealing unchanged. if clear,
        // label_draw never ends the reveal. the last character's alpha keeps
        // increasing and the draw list takes the low byte in 255ths, repeating
        // the fade
        box->label.effect.tween = tween;
        box->label.effect.steps = 0;
        if (request->curve == TWEEN_REVEAL) {
            box->label.effect.shown = 0;
        }
        break;
    }
    if (box->tweens) {
        TextBoxTween *last = box->tweens;
        for (int n = 0; n < TEXT_BOX_TWEENS; n++) {
            if (last == tween) {
                return 1;
            }
            if (!last->next) {
                last->next = tween;
                return 1;
            }
            last = last->next;
        }
        return 0;
    }
    box->tweens = tween;
    switch (box->mode) {
    case TEXT_BOX_CAPTION:
        break;
    case TEXT_BOX_PROMPT:
        break;
    case TEXT_BOX_FADED:
        break;
    case TEXT_BOX_TYPED:
        break;
    case TEXT_BOX_HELD_CAPTION:
        break;
    case TEXT_BOX_SUBTITLE:
        break;
    case TEXT_BOX_WINDOW:
        message_window_open(request->holds, &box->label);
        break;
    default:
        message_strip_open(request->holds, &box->label);
        break;
    }
    return 1;
}

int text_box_tweens_finish(unsigned short index)
{
    TextBox *box = &text_boxes[index];
    if (box->open != 1) {
        return 0;
    }
    // @bug memory: box->tweens still names the first tween this loop frees. the
    // box's next step outside a pause takes it off. until then
    // text_box_tween_add may give it to another box. this box then steps it
    // too, and stores its values on its own label
    TextBoxTween *tween = box->tweens;
    while (tween) {
        switch (tween->target) {
        case TWEEN_ALPHA:
            box->label.alpha = tween->to;
            break;
        case TWEEN_SHADE:
            box->label.shade = tween->to;
            break;
        case TWEEN_X:
            box->label.place.x = tween->to;
            break;
        case TWEEN_Y:
            box->label.place.y = tween->to;
            break;
        case TWEEN_LABEL_EFFECT:
            box->label.effect.steps = 0;
            box->label.effect.tween = 0;
            break;
        }
        TextBoxTween *done = tween;
        tween = tween->next;
        text_box_tween_clear(done);
    }
    return 1;
}

// a byte of this or more leads a two-byte character (text/texts.h)
#define TWO_BYTE_LEAD 0x80
#define CAPTION_SCALE 1.3F
// multiply by CAPTION_SCALE for the ratio of bar height to text height. the
// measured text already includes CAPTION_SCALE
#define CAPTION_BAR_HEIGHT_SCALE 1.2F

void caption_open(const char *text, unsigned short x, unsigned short y)
{
    // @hack spelling: fill request in the order shown here rather than in
    // declaration order
    TextBoxRequest request;
    request.text = text;
    request.x = x;
    request.scale_x = CAPTION_SCALE;
    request.scale_y = CAPTION_SCALE;
    request.y = y;
    request.box = CAPTION_BOX;
    request.alpha = 0.0F;
    request.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    request.line_limit = LABEL_PAGE_LINES;
    request.timing = TEXT_BOX_UNTIMED;
    request.font =
        (unsigned char)text[0] < TWO_BYTE_LEAD ? FONT_OTHER : FONT_FULL_WIDTH;
    if (map_current >= MAP_LIVE_STORY_00 && map_current <= MAP_LIVE_STORY_03 &&
        strstr(text, CAPTION_FONT_OTHER_WORD_TEXT)) {
        request.font = FONT_OTHER;
    } else if (game_mode_running == MODE_MISSION_PLAY &&
               language == LANGUAGE_JAPANESE) {
        request.font = FONT_FULL_WIDTH;
    }
    request.holds = 0;
    request.mode = TEXT_BOX_CAPTION;
    request.order = TEXT_BOX_ORDER;
    if (language == LANGUAGE_JAPANESE) {
        unsigned short key = map_key(map_current);
        if (key >= KEYS || !key_slot_is_loaded(key)) {
            return;
        }
    }
    if (text_box_open(&request) != 1) {
        return;
    }
    short middle = present_parameters.BackBufferWidth / 2;
    Label label;
    label_init(&label, text, x, y, TEXT_BOX_ORDER, request.font);
    label.scale_x = CAPTION_SCALE;
    label.scale_y = CAPTION_SCALE;
    Vector extent;
    label_measure(&extent, &label);
    // @hack redundant: the parentheses round the quotient
    float scale_y = (extent.w / CAPTION_BAR_IMAGE_HEIGHT) * CAPTION_SCALE *
                    CAPTION_BAR_HEIGHT_SCALE;
    short top = extent.y;
    short width = extent.z;
    short half = width / 2;
    Sprite bar;
    sprite_init(&bar, CAPTION_BAR_LEFT_IMAGE, middle - width % 2 - half, top,
                TEXT_BOX_ORDER - 1);
    bar.anchor = ANCHOR(ANCHOR_END, ANCHOR_MIDDLE);
    bar.scale_x = CAPTION_BAR_END_SCALE;
    bar.scale_y = scale_y;
    bar.color = CAPTION_BAR_COLOR;
    sprite_animation_set(CAPTION_ANIMATION, &bar);
    sprite_init(&bar, CAPTION_BAR_MIDDLE_IMAGE, middle, top,
                TEXT_BOX_ORDER - 1);
    bar.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    bar.scale_x = FLOAT_QUOTIENT(extent.z, CAPTION_BAR_MIDDLE_WIDTH);
    bar.scale_y = scale_y;
    bar.color = CAPTION_BAR_COLOR;
    sprite_animation_set(CAPTION_ANIMATION + 1, &bar);
    sprite_init(&bar, CAPTION_BAR_RIGHT_IMAGE, middle + half, top,
                TEXT_BOX_ORDER - 1);
    bar.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
    bar.scale_x = CAPTION_BAR_END_SCALE;
    bar.scale_y = scale_y;
    bar.color = CAPTION_BAR_COLOR;
    sprite_animation_set(CAPTION_ANIMATION + 2, &bar);
}

int caption_close(void)
{
    text_box_close(CAPTION_BOX);
    sprite_animation_reset(CAPTION_ANIMATION);
    sprite_animation_reset(CAPTION_ANIMATION + 1);
    return sprite_animation_reset(CAPTION_ANIMATION + 2);
}

// ratio of bar height to text height
#define HELD_CAPTION_BAR_HEIGHT_SCALE 3.0F

void held_caption_open(const char *text, unsigned short x, unsigned short y)
{
    // @hack spelling: the order of these request assignments differs from
    // declaration order
    TextBoxRequest request;
    request.text = text;
    request.x = x;
    request.scale_x = 1.0F;
    request.scale_y = 1.0F;
    request.y = y;
    request.box = HELD_CAPTION_BOX;
    request.alpha = 0.0F;
    request.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    request.font = menu_font;
    request.line_limit = LABEL_PAGE_LINES;
    request.timing = TEXT_BOX_UNTIMED;
    request.holds = 0;
    request.mode = TEXT_BOX_HELD_CAPTION;
    request.order = TEXT_BOX_ORDER;
    if (text_box_open(&request) != 1) {
        return;
    }
    short middle = present_parameters.BackBufferWidth / 2;
    Label label;
    label_init(&label, text, x, y, TEXT_BOX_ORDER, request.font);
    label.scale_x = 1.0F;
    label.scale_y = 1.0F;
    Vector extent;
    label_measure(&extent, &label);
    // @hack redundant: the parentheses round the quotient
    float scale_y =
        (extent.w / CAPTION_BAR_IMAGE_HEIGHT) * HELD_CAPTION_BAR_HEIGHT_SCALE;
    short top = extent.y;
    short half = extent.z / 2;
    Sprite bar;
    sprite_init(&bar, CAPTION_BAR_LEFT_IMAGE, middle - half, top,
                TEXT_BOX_ORDER - 1);
    bar.anchor = ANCHOR(ANCHOR_END, ANCHOR_MIDDLE);
    bar.scale_x = CAPTION_BAR_END_SCALE;
    bar.scale_y = scale_y;
    bar.color = CAPTION_BAR_COLOR;
    sprite_animation_set(HELD_CAPTION_ANIMATION, &bar);
    sprite_init(&bar, CAPTION_BAR_MIDDLE_IMAGE, middle, top,
                TEXT_BOX_ORDER - 1);
    bar.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    bar.scale_x = FLOAT_QUOTIENT(extent.z, CAPTION_BAR_MIDDLE_WIDTH);
    bar.scale_y = scale_y;
    bar.color = CAPTION_BAR_COLOR;
    sprite_animation_set(HELD_CAPTION_ANIMATION + 1, &bar);
    sprite_init(&bar, CAPTION_BAR_RIGHT_IMAGE, middle + half, top,
                TEXT_BOX_ORDER - 1);
    bar.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
    bar.scale_x = CAPTION_BAR_END_SCALE;
    bar.scale_y = scale_y;
    bar.color = CAPTION_BAR_COLOR;
    sprite_animation_set(HELD_CAPTION_ANIMATION + 2, &bar);
}

void held_caption_fade_out(void)
{
    // @hack spelling: set ends_owner last rather than in declaration order
    TweenRequest fade;
    fade.to = 0.0F;
    fade.duration = CAPTION_FADE_DURATION;
    fade.index = HELD_CAPTION_BOX;
    fade.target = TWEEN_ALPHA;
    fade.curve = TWEEN_LINEAR;
    fade.holds = 0;
    fade.waits_while_paused = 0;
    fade.ends_owner = 1;
    text_box_tween_add(&fade);
    fade.index = HELD_CAPTION_ANIMATION;
    sprite_tween_add(&fade);
    fade.index = HELD_CAPTION_ANIMATION + 1;
    sprite_tween_add(&fade);
    fade.index = HELD_CAPTION_ANIMATION + 2;
    sprite_tween_add(&fade);
}

// in pixels
#define PROMPT_RIGHT 643
#define PROMPT_FOOT 438 // its foot while no unit bar shows
#define PROMPT_BAR_RISE 28 // how far each unit bar raises it
#define PROMPT_ORDER 450
#define PROMPT_SCALE 1.2F
// the border, whose front pulses over the text
#define PROMPT_BACK_IMAGE 3
#define PROMPT_FRONT_IMAGE 4
#define PROMPT_IMAGE_WIDTH 92.0F // in pixels
#define PROMPT_PULSE_TOP 63.75F // in 256ths
#define PROMPT_PULSE_PERIOD 60.0F // the steps of its fall to 0

void prompt_open(const char *text)
{
    // the front's red, green, blue and alpha, from 0 to 255
    Vector color = {0.0F, 170.0F, 255.0F, 255.0F};
    const char *shown = text ? text : PROMPT_DEFAULT_TEXT;
    short shift = unit_bars_count() * -PROMPT_BAR_RISE;
    Label label;
    label_init(&label, shown, PROMPT_RIGHT, PROMPT_FOOT, PROMPT_ORDER,
               FONT_OTHER);
    label.scale_x = label.scale_y = PROMPT_SCALE;
    label.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    Vector extent;
    label_measure(&extent, &label);
    short x = PROMPT_RIGHT - float_to_int(ceil(extent.z / 2));
    short y = PROMPT_FOOT + shift - float_to_int(ceil(extent.w / 2));
    // @hack spelling: fill request in the order shown here rather than in
    // declaration order
    TextBoxRequest request;
    request.text = shown;
    request.x = x;
    request.scale_x = PROMPT_SCALE;
    request.scale_y = PROMPT_SCALE;
    request.y = y;
    request.box = PROMPT_BOX;
    request.alpha = 0.0F;
    request.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    request.font = FONT_OTHER;
    request.line_limit = LABEL_PAGE_LINES;
    request.timing = TEXT_BOX_UNTIMED;
    request.holds = 0;
    request.mode = TEXT_BOX_PROMPT;
    request.order = PROMPT_ORDER;
    if (text_box_open(&request) != 1) {
        return;
    }
    float scale_x = FLOAT_QUOTIENT(extent.z, PROMPT_IMAGE_WIDTH);
    Sprite border;
    sprite_init(&border, PROMPT_BACK_IMAGE, x, y, request.order - 1);
    border.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    border.scale_x = scale_x;
    border.scale_y = PROMPT_SCALE;
    sprite_animation_set(PROMPT_ANIMATION, &border);
    sprite_init(&border, PROMPT_FRONT_IMAGE, x, y, request.order + 1);
    border.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    border.blend = QUAD_BLEND_ADD_ALPHA;
    border.scale_x = scale_x;
    border.scale_y = PROMPT_SCALE;
    // @hack redundant: a test of color's address, which is never null
    if (&color) {
        border.color = color_pack(&color.x);
    }
    sprite_animation_set(PROMPT_ANIMATION + 1, &border);
    TweenRequest pulse;
    pulse.to = 0.0F;
    pulse.duration = -1;
    pulse.index = PROMPT_ANIMATION + 1;
    pulse.target = TWEEN_ALPHA;
    pulse.curve = TWEEN_PULSE;
    pulse.holds = 0;
    pulse.ends_owner = 0;
    pulse.waits_while_paused = 1;
    pulse.top = PROMPT_PULSE_TOP;
    pulse.bottom = 0.0F;
    pulse.period = PROMPT_PULSE_PERIOD;
    sprite_tween_add(&pulse);
    prompt_shown = 1;
    prompt_state = PROMPT_SHOWN;
}

void prompt_fade_out(void)
{
    // @hack spelling: ends_owner breaks declaration order by coming last
    TweenRequest fade;
    fade.to = 0.0F;
    fade.duration = PROMPT_FADE_DURATION;
    fade.index = PROMPT_BOX;
    fade.target = TWEEN_ALPHA;
    fade.curve = TWEEN_LINEAR;
    fade.holds = 1;
    fade.waits_while_paused = 0;
    fade.ends_owner = 1;
    text_box_tween_add(&fade);
    fade.index = PROMPT_ANIMATION;
    sprite_tween_add(&fade);
    fade.index = PROMPT_ANIMATION + 1;
    sprite_tween_add(&fade);
    prompt_shown = 0;
    prompt_state = PROMPT_FADING;
}

void prompt_request(const char *text, int font)
{
    prompt_requested = 1;
    if (!prompt_shown && !text_boxes[PROMPT_BOX].label.cut &&
        !text_boxes[PROMPT_BOX].label.revealing &&
        message_strip_state == MESSAGE_CLOSED &&
        message_window_state == MESSAGE_CLOSED && font < FONTS) {
        prompt_open(text);
    }
}

void prompt_close(void)
{
    text_box_close(PROMPT_BOX);
    sprite_animation_reset(PROMPT_ANIMATION);
    sprite_animation_reset(PROMPT_ANIMATION + 1);
    prompt_requested = 0;
    prompt_shown = 0;
    prompt_state = PROMPT_NONE;
}

void main_box_close(void)
{
    text_box_close(MAIN_BOX);
    message_windows_reset();
}

#define SUBTITLE_TEXT_GROUP 6
#define SUBTITLE_Y 400 // its middle, in pixels

void subtitle_open(unsigned short id)
{
    if (id >= TIMED_TEXTS) {
        return;
    }
    TimedText *entry = &timed_texts[id];
    // @hack type: test only the low byte of language instead of language itself
    unsigned char subtitle_language =
        (unsigned char)language == LANGUAGE_JAPANESE ? TEXT_JAPANESE
                                                     : TEXT_OTHER;
    text_language = subtitle_language;
    menu_font = FONT_OTHER;
    if (language == LANGUAGE_JAPANESE) {
        menu_font = FONT_FULL_WIDTH;
    }
    const char *text =
        text_for(SUBTITLE_TEXT_GROUP << TEXT_GROUP_SHIFT | entry->text,
                 subtitle_language);
    if (!text) {
        return;
    }
    // @hack spelling: fill request in the order shown here rather than in
    // declaration order
    TextBoxRequest request;
    request.text = text;
    request.x = present_parameters.BackBufferWidth / 2;
    request.scale_x = 1.0F;
    request.scale_y = 1.0F;
    request.y = SUBTITLE_Y;
    request.box = MAIN_BOX;
    request.alpha = 0.0F;
    request.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    request.font = menu_font;
    request.line_limit = LABEL_PAGE_LINES;
    request.holds = 0;
    request.mode = TEXT_BOX_SUBTITLE;
    request.order = TEXT_BOX_ORDER;
    request.timing = id;
    if (text_box_open(&request) != 1) {
        return;
    }
    unsigned short fade_in = entry->fade_in;
    if (present_parameters.Flags & D3DPRESENTFLAG_PROGRESSIVE) {
        fade_in *= 2;
    }
    TweenRequest fade;
    fade.to = 1.0F;
    fade.duration = fade_in;
    fade.index = MAIN_BOX;
    fade.target = TWEEN_ALPHA;
    fade.curve = TWEEN_LINEAR;
    fade.holds = 0;
    fade.ends_owner = 0;
    fade.waits_while_paused = 0;
    text_box_tween_add(&fade);
}
