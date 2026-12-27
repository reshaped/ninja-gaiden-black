// the options' header and top page, and the moves of the other pages

#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "game/frame.h"
#include "hud/hud.h"
#include "math/float.h"
#include "math/scalar.h"
#include "menu/message_bar.h"
#include "menu/options.h"
#include "menu/style.h"
#include "menu/transition.h"
#include "menu/tween.h"
#include "render/graphics.h"
#include "render/quad.h"
#include "screen/screen.h"
#include "text/font.h"
#include "text/texts.h"
#include "ui/bank_slots.h"
#include "ui/sprite.h"
#include "menu/options_draw/values.inc"

int options_header_transition_step(Transition *transition,
                                   const PageRequest *request);
int options_top_transition_step(Transition *transition,
                                const PageRequest *request);

int menu_caption_font = MENU_CAPTION_FONT_INITIAL;

float unread_43b464 = UNREAD_FLOAT_INITIAL;

// how far the top page and its rows slide left, in pixels
float options_top_slide_distance = OPTIONS_TOP_SLIDE_DISTANCE_INITIAL;

float options_slide_distance = OPTIONS_SLIDE_DISTANCE_INITIAL;

int options_hint_pick = OPTIONS_HINT_PICK_INITIAL;

int options_hint_shown = OPTIONS_HINT_SHOWN_INITIAL;

short options_slide_on = OPTIONS_SLIDE_ON_INITIAL;

Transition options_controller_transition;

unsigned short options_help_mode;

MessageBar options_caption_message;

Transition options_gauges_transition;

unsigned short options_help_index;

Transition options_caption_transition;

int options_page_still;

unsigned short options_help_page;

Transition options_top_transition;

int options_caption_free;

Transition options_page_transition;

unsigned char options_text_language;

Transition options_header_transition;

int options_pulse_steps = 0;

short options_text_scroll = 0;

int options_text_steps = 0;

int options_hint_stream_level = 0;

static inline void transition_stop_fade_other_last(Transition *transition)
{
    transition->remaining = 0;
    transition->steps = 0;
    transition->fade = 0.0F;
    transition->progress = 0.0F;
    transition->offset = 0;
    transition->drop = 0;
    transition->kind = 0;
    transition->unk_1e = 0;
    transition->wait = 0;
    transition->busy_steps = 0;
    transition->second_fade_steps = 0;
    transition->second_fade_on = 0;
    transition->fade_other = 1.0F;
}

void options_transitions_reset(void)
{
    options_hint_pick = 1;
    options_hint_shown = 1;
    options_hint_stream_level = 0;
    transition_stop_fade_other_last(&options_header_transition);
    transition_stop_fade_other_last(&options_top_transition);
    transition_stop_fade_other_last(&options_page_transition);
    transition_stop_fade_other_last(&options_gauges_transition);
    transition_stop_fade_other_last(&options_controller_transition);
    transition_stop_fade_other_last(&options_caption_transition);
    options_caption_message.id = 0;
    options_caption_message.steps = 0;
    options_pulse_steps = 0;
    options_text_steps = 0;
    options_text_scroll = 0;
    options_help_page = 0;
    options_help_index = 0;
    options_help_mode = OPTIONS_HELP_TOP;
    options_caption_message.fade = 1.0F;
    unread_43b464 = 1.0F;
    options_page_still = 1;
    options_caption_free = 1;
    unsigned short key = OPTIONS_KEY;
    key_slots_take(1, &key, KEY_SLOT_UNNAMED);
}

// the header's pieces. their y is in pixels from the moving header's top
#define HEADER_MIDDLE_IMAGE 0x23d
#define HEADER_BAR_IMAGE 0x23e
#define HEADER_SIDE_IMAGE 0x23f
#define HEADER_END_IMAGE 0x241
#define HEADER_MIDDLE_Y 53 // where the middle piece's centre stands
#define HEADER_BAR_Y 28
#define HEADER_SIDE_Y 33
#define HEADER_END_Y (-2)
#define HEADER_LEFT_SIDE_X 222
#define HEADER_RIGHT_SIDE_X 457
#define HEADER_RIGHT_END_X 721 // the right end's right edge
#define HEADER_BAR_ORDER 0x1c2
#define HEADER_MIDDLE_ORDER 0x1c3
#define HEADER_END_ORDER 0x1c5

int options_header_step_draw(const PageRequest *request)
{
#ifdef NGB_ARM64
    ngb::KeptShape shape(ngb::KeptShape::middle);
#endif
    int result =
        options_header_transition_step(&options_header_transition, request);
    short y = options_header_transition.drop;
    Sprite sprite;
    sprite_init(&sprite, HEADER_MIDDLE_IMAGE, SCREEN_MIDDLE_X,
                options_header_transition.drop + HEADER_MIDDLE_Y,
                HEADER_MIDDLE_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite_queue(&sprite);
    sprite_init(&sprite, HEADER_BAR_IMAGE, 0, y + HEADER_BAR_Y,
                HEADER_BAR_ORDER);
    sprite.scale_x = present_parameters.BackBufferWidth / STRETCHED_IMAGE_SIZE;
    sprite_queue(&sprite);
    sprite_init(&sprite, HEADER_SIDE_IMAGE, HEADER_LEFT_SIDE_X,
                y + HEADER_SIDE_Y, HEADER_MIDDLE_ORDER);
    sprite_queue(&sprite);
    sprite_init(&sprite, HEADER_SIDE_IMAGE, HEADER_RIGHT_SIDE_X,
                y + HEADER_SIDE_Y, HEADER_MIDDLE_ORDER);
    sprite_queue(&sprite);
#ifdef NGB_ARM64
    shape.about(ngb::KeptShape::left);
#endif
    sprite_init(&sprite, HEADER_END_IMAGE, 0, y + HEADER_END_Y,
                HEADER_END_ORDER);
    sprite_queue(&sprite);
#ifdef NGB_ARM64
    shape.about(ngb::KeptShape::right);
#endif
    sprite_init(&sprite, HEADER_END_IMAGE, HEADER_RIGHT_END_X, y + HEADER_END_Y,
                HEADER_END_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_END, ANCHOR_START);
    sprite.flip_x = SPRITE_FLIPPED;
    sprite_queue(&sprite);
    // a copy at half the size brightens the right end's corner
    sprite.scale_x = sprite.scale_y = 0.5F;
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.blend = QUAD_BLEND_ADD_ALPHA;
    sprite_queue(&sprite);
    return result;
}

// how far above its place the header comes in from, in pixels
#define HEADER_RAISE 112

// advance the header and pulse. set the screen's fonts and languages
int options_header_transition_step(Transition *transition,
                                   const PageRequest *request)
{
    int result = 0;
    options_pulse_steps++;
    unsigned char screens_language;
    if ((unsigned char)options_language) {
        screens_language = TEXT_OTHER;
    } else {
        screens_language = TEXT_JAPANESE;
    }
    text_language = screens_language;
    menu_font = FONT_OTHER;
    if (!options_language) {
        menu_font = FONT_FULL_WIDTH;
    }
    menu_caption_font = FONT_OTHER;
    if (!options_language) {
        menu_caption_font = FONT_FULL_WIDTH;
    }
    unsigned char pages_language;
    if (options_language & 0xff) {
        pages_language = TEXT_OTHER;
    } else {
        pages_language = TEXT_JAPANESE;
    }
    options_text_language = pages_language;
    // the options ask for neither map transition
    //
    // @hack redundant: on entry and exit the second switch overwrites
    // fade_other and drop before use
    unsigned short kind = request->state;
    switch (kind) {
    case TRANSITION_ENTER:
    case TRANSITION_MAP_CLOSE:
        transition->kind = kind;
        transition->remaining = TRANSITION_STEPS;
        if (kind == TRANSITION_ENTER) {
            transition->fade_other = 0.0F;
        }
        transition->drop = -HEADER_RAISE;
        break;
    case TRANSITION_LEAVE:
    case TRANSITION_MAP_OPEN:
        transition->kind = kind;
        transition->remaining = TRANSITION_STEPS;
        if (kind == TRANSITION_LEAVE) {
            transition->fade_other = 1.0F;
        }
        transition->drop = 0;
        break;
    }
    switch (transition->kind) {
    case TRANSITION_ENTER:
    case TRANSITION_MAP_CLOSE: {
        float left = 1.0F - TRANSITION_PROGRESS(transition);
        transition->fade = left * left;
        transition->fade_other = 1.0F - transition->fade;
        if (transition->kind == TRANSITION_ENTER) {
            transition->drop = -float_to_int(transition->fade * HEADER_RAISE);
        }
        result = 1;
        break;
    }
    case TRANSITION_LEAVE:
    case TRANSITION_MAP_OPEN: {
        unsigned int elapsed = TRANSITION_STEPS - transition->remaining;
        transition->fade =
            TRANSITION_FRACTION(elapsed) * TRANSITION_FRACTION(elapsed);
        if (transition->kind == TRANSITION_LEAVE) {
            transition->fade_other = 1.0F - TRANSITION_FRACTION(elapsed);
        }
        result = 1;
        transition->drop = -float_to_int(transition->fade * HEADER_RAISE);
        break;
    }
    }
    if (transition->kind == 0) {
        return result;
    }
    if (transition->remaining != 0) {
        transition->remaining--;
        return result;
    }
    if (transition->kind == TRANSITION_LEAVE ||
        transition->kind == TRANSITION_MAP_OPEN) {
        transition->kind = 0;
    } else {
        transition_stop(transition);
    }
    return 0;
}

// the open page's row shifts right, and the rest dim. offsets are in pixels
#define ROW_NAME_IMAGE 0x248 // plus the row
#define ROW_BAR_IMAGE 0x245
#define ROW_SECOND_BAR_IMAGE 0x244
#define FIRST_ROW_TOP 110 // top edge of the first row bar
#define ROW_SPACING 40
#define ROW_BAR_X 34
#define ROW_NAME_X 59
#define ROW_NAME_Y 9 // below the bar's top
#define ROW_SECOND_BAR_X 23 // right of the bar's left edge
#define ROW_SECOND_BAR_Y 2 // below the bar's top
#define ROW_SECOND_BAR_SCALE 103.5F
#define PICKED_SHIFT 15
#define UNPICKED_SHADE 0.5F
// the cursor is a middle piece between two copies of one end. their x is
// counted from the bar's left edge, and the alpha of the pulse in 255ths
#define CURSOR_END_IMAGE 0x242
#define CURSOR_MIDDLE_IMAGE 0x243
#define CURSOR_LEFT_X 12
#define CURSOR_MIDDLE_X 44
#define CURSOR_RIGHT_X 209
#define CURSOR_MIDDLE_SCALE 9.705882F
#define CURSOR_RISE 9 // above the bar's top
#define CURSOR_PULSE_LOW 102
#define CURSOR_PULSE_HIGH 204
#define ROW_BAR_ORDER 0x1e0
#define ROW_NAME_ORDER 0x1e1
#define ROW_SECOND_BAR_ORDER 0x1e2
#define CURSOR_ORDER 0x1e3

int options_top_rows_step_draw(const PageRequest *request)
{
#ifdef NGB_ARM64
    const ngb::KeptShape shape(ngb::KeptShape::left);
#endif
    int picked = 0;
    int name_images[TOP_ROWS] = {ROW_NAME_IMAGE,     ROW_NAME_IMAGE + 1,
                                 ROW_NAME_IMAGE + 2, ROW_NAME_IMAGE + 3,
                                 ROW_NAME_IMAGE + 4, ROW_NAME_IMAGE + 5};
    int result = options_top_transition_step(&options_top_transition, request);
    float pulse_level = pulse(options_pulse_steps, CURSOR_PULSE_HIGH,
                              CURSOR_PULSE_LOW, steps_per_second) *
                        (1.0F / 255.0F);
    options_help_mode = OPTIONS_HELP_TOP;
    for (int i = 0; i < TOP_ROWS; i++) {
        if (request->states[i] == ROW_PICKED) {
            picked = 1;
            options_help_mode = OPTIONS_HELP_SETTINGS;
            break;
        }
    }
    if (!picked) {
        options_text_steps = 0;
        options_text_scroll = 0;
    }
    options_hint_pick = 1;
    options_hint_shown = 1;

    Sprite sprite;
    int name_y = FIRST_ROW_TOP + ROW_NAME_Y;
    short top = FIRST_ROW_TOP;
    for (unsigned int i = 0; i < TOP_ROWS; i++) {
        int shift = 0;
        float shade = 1.0F;
        if (request->states[i] == ROW_PICKED) {
            shift = PICKED_SHIFT;
        } else if (picked) {
            shade = UNPICKED_SHADE;
        }
        // the top page asks for no map transition
        short slide;
        short bar_x;
        short name_x;
        switch (options_top_transition.kind) {
        case TRANSITION_ENTER:
        case TRANSITION_MAP_CLOSE:
        case OPTIONS_TRANSITION_INNER_CLOSE: {
            unsigned int elapsed =
                TRANSITION_STEPS - options_top_transition.remaining;
            if (elapsed >= i * OPTIONS_ROW_STAGGER) {
                float left =
                    level_clamp(1.0F - (elapsed - i * OPTIONS_ROW_STAGGER) *
                                           (1.0F / OPTIONS_ROW_SLIDE_STEPS));
                // @hack redundant: the cast to int before the negation
                slide = -(int)(left * left * options_top_slide_distance);
            } else {
                slide = -options_top_slide_distance;
            }
            if (!options_slide_on) {
                bar_x = ROW_BAR_X;
                name_x = ROW_NAME_X;
            } else {
                bar_x = slide + ROW_BAR_X;
                name_x = slide + ROW_NAME_X;
            }
            break;
        }
        case TRANSITION_LEAVE:
        case TRANSITION_MAP_OPEN:
        case OPTIONS_TRANSITION_INNER_OPEN: {
            unsigned int elapsed =
                TRANSITION_STEPS - options_top_transition.remaining;
            if (elapsed >= i * OPTIONS_ROW_STAGGER) {
                float gone = level_clamp((elapsed - i * OPTIONS_ROW_STAGGER) *
                                         (1.0F / OPTIONS_ROW_SLIDE_STEPS));
                // @hack redundant: the cast to int before the negation
                slide = -(int)(gone * gone * options_top_slide_distance);
            } else {
                slide = 0;
            }
            if (!options_slide_on) {
                bar_x = ROW_BAR_X;
                name_x = ROW_NAME_X;
            } else {
                bar_x = slide + ROW_BAR_X;
                name_x = slide + ROW_NAME_X;
            }
            break;
        }
        default:
            slide = options_top_transition.offset;
            bar_x = slide + ROW_BAR_X;
            name_x = slide + ROW_NAME_X;
            break;
        }
        if (i == request->index) {
            sprite_init(&sprite, CURSOR_END_IMAGE,
                        shift + bar_x + CURSOR_LEFT_X, top - CURSOR_RISE,
                        CURSOR_ORDER);
            sprite.shade = shade;
            sprite.alpha = pulse_level;
            sprite_queue(&sprite);
            sprite.x = shift + bar_x + CURSOR_RIGHT_X;
            sprite.flip_x = SPRITE_FLIPPED;
            sprite_queue(&sprite);
            sprite.image = CURSOR_MIDDLE_IMAGE;
            sprite.x = shift + bar_x + CURSOR_MIDDLE_X;
            sprite.scale_x = CURSOR_MIDDLE_SCALE;
            sprite.flip_x = SPRITE_UNFLIPPED;
            sprite_queue(&sprite);
        }
        bar_x += shift;
        sprite_init(&sprite, ROW_BAR_IMAGE, bar_x, top, ROW_BAR_ORDER);
        sprite.shade = shade;
        sprite_queue(&sprite);
        sprite_init(&sprite, ROW_SECOND_BAR_IMAGE, bar_x + ROW_SECOND_BAR_X,
                    top + ROW_SECOND_BAR_Y, ROW_SECOND_BAR_ORDER);
        sprite.shade = shade;
        sprite.scale_x = ROW_SECOND_BAR_SCALE;
        sprite_queue(&sprite);
        top += ROW_SPACING;
        sprite_init(&sprite, name_images[i], shift + name_x, name_y,
                    ROW_NAME_ORDER);
        sprite.shade = shade;
        sprite_queue(&sprite);
        name_y += ROW_SPACING;
    }
    return result;
}

int options_top_transition_step(Transition *transition,
                                const PageRequest *request)
{
    int result = 0;
    unsigned short kind = request->state;
    // a request for an INNER_ move skips drawing the top page
    //
    // @hack spelling: leaving and the two inner moves have separate cases. one
    // shared case could store kind
    switch (kind) {
    case TRANSITION_ENTER:
        transition_stop(transition);
        // @hack redundant: steps cleared again after transition_stop
        transition->steps = 0;
        transition->kind = request->state;
        transition->second_fade_on = 1;
        transition->second_fade_steps = PAGE_SECOND_FADE_STEPS;
        transition->remaining = TRANSITION_STEPS;
        break;
    case TRANSITION_LEAVE:
        transition->kind = kind;
        transition->remaining = TRANSITION_STEPS;
        break;
    case OPTIONS_TRANSITION_INNER_OPEN:
        transition->kind = OPTIONS_TRANSITION_INNER_OPEN;
        transition->remaining = TRANSITION_STEPS;
        break;
    case OPTIONS_TRANSITION_INNER_CLOSE:
        transition->kind = OPTIONS_TRANSITION_INNER_CLOSE;
        transition->remaining = TRANSITION_STEPS;
        break;
    }
    transition->steps++;
    options_help_page = request->caption_index;
    switch (transition->kind) {
    case TRANSITION_ENTER:
    case OPTIONS_TRANSITION_INNER_CLOSE:
        transition->fade = 1.0F - TRANSITION_PROGRESS(transition);
        transition->progress = TRANSITION_PROGRESS(transition);
        transition->fade_other = TRANSITION_PROGRESS(transition);
        transition->offset =
            -float_to_int(transition->fade * options_top_slide_distance);
        result = 1;
        break;
    case TRANSITION_LEAVE:
    case OPTIONS_TRANSITION_INNER_OPEN:
        transition->progress = TRANSITION_PROGRESS(transition);
        transition->fade = TRANSITION_PROGRESS(transition);
        transition->fade_other = 1.0F - TRANSITION_PROGRESS(transition);
        transition->offset = -float_to_int(TRANSITION_PROGRESS(transition) *
                                           options_top_slide_distance);
        result = 1;
        break;
    }
    if (transition->kind != 0) {
        if (transition->remaining != 0) {
            transition->remaining--;
        } else if (transition->kind == TRANSITION_LEAVE ||
                   transition->kind == TRANSITION_MAP_OPEN) {
            // no case above starts a TRANSITION_MAP_OPEN
            transition->kind = 0;
            transition->steps = result = 0;
        } else {
            transition_stop(transition);
            result = 0;
        }
    }
    return result;
}

// the controller's page slides in from the right by this, in pixels
#define CONTROLLER_SLIDE 670

int options_controller_transition_step(Transition *transition,
                                       const PageRequest *request)
{
    int result = 0;
    unsigned short kind = request->state;
    switch (kind) {
    case TRANSITION_LEAVE:
        transition->kind = kind;
        transition->remaining = TRANSITION_STEPS;
        break;
    case OPTIONS_TRANSITION_INNER_OPEN:
        transition->kind = kind;
        transition->remaining = TRANSITION_STEPS;
        break;
    case OPTIONS_TRANSITION_INNER_CLOSE:
        transition->kind = kind;
        transition->remaining = TRANSITION_STEPS;
        break;
    }
    transition->steps++;
    switch (transition->kind) {
    case TRANSITION_LEAVE:
    case OPTIONS_TRANSITION_INNER_CLOSE:
        transition->progress = TRANSITION_PROGRESS(transition);
        transition->fade = TRANSITION_PROGRESS(transition);
        transition->fade_other = 1.0F - TRANSITION_PROGRESS(transition);
        transition->offset =
            float_to_int(TRANSITION_PROGRESS(transition) * CONTROLLER_SLIDE);
        result = 1;
        break;
    case OPTIONS_TRANSITION_INNER_OPEN:
        transition->fade = 1.0F - TRANSITION_PROGRESS(transition);
        transition->progress = TRANSITION_PROGRESS(transition);
        transition->fade_other = TRANSITION_PROGRESS(transition);
        transition->offset = float_to_int(transition->fade * CONTROLLER_SLIDE);
        result = 1;
        break;
    }
    if (transition->kind == 0) {
        return result;
    }
    if (transition->remaining != 0) {
        transition->remaining--;
        return result;
    }
    if (transition->kind == TRANSITION_LEAVE ||
        transition->kind == OPTIONS_TRANSITION_INNER_CLOSE) {
        transition->kind = 0;
        transition->steps = 0;
    } else {
        transition_stop(transition);
    }
    return 0;
}

// the gauges' page slides in from the right by this, in pixels
#define GAUGES_SLIDE 285

int options_gauges_transition_step(Transition *transition,
                                   const PageRequest *request)
{
    int result = 0;
    unsigned short kind = request->state;
    // @hack spelling: the switch has a case per kind and a goto past the count.
    // a single shared case could replace this arrangement
    switch (kind) {
    case TRANSITION_LEAVE:
        transition->kind = kind;
        break;
    case OPTIONS_TRANSITION_INNER_OPEN:
        transition->kind = kind;
        break;
    case OPTIONS_TRANSITION_INNER_CLOSE:
        transition->kind = kind;
        break;
    default:
        goto step;
    }
    transition->remaining = TRANSITION_STEPS;
step:
    transition->steps++;
    switch (transition->kind) {
    case TRANSITION_LEAVE:
    case OPTIONS_TRANSITION_INNER_CLOSE: {
        unsigned int elapsed = TRANSITION_STEPS - transition->remaining;
        transition->fade = TRANSITION_FRACTION(elapsed);
        transition->fade_other = 1.0F - TRANSITION_FRACTION(elapsed);
        transition->progress = TRANSITION_FRACTION(elapsed);
        transition->offset = float_to_int(transition->fade * GAUGES_SLIDE);
        result = 1;
        break;
    }
    case OPTIONS_TRANSITION_INNER_OPEN:
        transition->fade = 1.0F - TRANSITION_PROGRESS(transition);
        transition->progress = TRANSITION_PROGRESS(transition);
        transition->fade_other = 1.0F - transition->fade;
        transition->offset = float_to_int(transition->fade * GAUGES_SLIDE);
        result = 1;
        break;
    }
    if (transition->kind == 0) {
        return result;
    }
    if (transition->remaining != 0) {
        transition->remaining--;
        return result;
    }
    if (transition->kind == TRANSITION_LEAVE ||
        transition->kind == OPTIONS_TRANSITION_INNER_CLOSE) {
        transition->kind = 0;
        transition->steps = 0;
    } else {
        transition_stop(transition);
    }
    return 0;
}

// the rows of the controller's and the gauges' pages slide in from the right by
// this, in pixels
#define ROW_SLIDE 285

void options_row_slide(Transition *transition, short *offset, float *fade,
                       unsigned int index)
{
    switch (transition->kind) {
    case TRANSITION_LEAVE:
    case OPTIONS_TRANSITION_INNER_CLOSE: {
        unsigned int elapsed = TRANSITION_STEPS - transition->remaining;
        if (elapsed >= index * OPTIONS_ROW_STAGGER) {
            float gone = level_clamp((elapsed - index * OPTIONS_ROW_STAGGER) *
                                     (1.0F / OPTIONS_ROW_SLIDE_STEPS));
            *fade = 1.0F - gone;
            *offset = float_to_int(gone * gone * ROW_SLIDE);
        } else {
            *offset = 0;
            *fade = 1.0F;
        }
        break;
    }
    case OPTIONS_TRANSITION_INNER_OPEN: {
        unsigned int elapsed = TRANSITION_STEPS - transition->remaining;
        if (elapsed >= index * OPTIONS_ROW_STAGGER) {
            float left =
                level_clamp(1.0F - (elapsed - index * OPTIONS_ROW_STAGGER) *
                                       (1.0F / OPTIONS_ROW_SLIDE_STEPS));
            *fade = 1.0F - left;
            *offset = float_to_int(left * left * ROW_SLIDE);
        } else {
            *offset = ROW_SLIDE;
            *fade = 0.0F;
        }
        break;
    }
    default:
        *offset = transition->offset;
        *fade = transition->fade_other;
        return;
    }
    if (!options_slide_on) {
        *offset = 0;
    }
}

// slide distance in pixels for INNER_ transitions. hide the settings pages
// while the transition is pending
#define PAGE_INNER_SLIDE 660

int options_page_transition_step(Transition *transition,
                                 const PageRequest *request)
{
    int result = 0;
    unsigned short kind = request->state;
    switch (kind) {
    case OPTIONS_TRANSITION_PAGE_OPEN:
        transition_stop(transition);
        // @hack redundant: steps cleared again after transition_stop
        transition->steps = 0;
        transition->kind = request->state;
        transition->second_fade_on = 1;
        transition->second_fade_steps = PAGE_SECOND_FADE_STEPS;
        transition->remaining = TRANSITION_STEPS;
        break;
    case TRANSITION_LEAVE:
        transition->kind = kind;
        transition->remaining = TRANSITION_STEPS;
        break;
    case OPTIONS_TRANSITION_INNER_OPEN:
        transition->kind = kind;
        transition->remaining = TRANSITION_STEPS;
        break;
    case OPTIONS_TRANSITION_INNER_CLOSE:
        transition->kind = kind;
        transition->remaining = TRANSITION_STEPS;
        break;
    case OPTIONS_TRANSITION_PAGE_CLOSE:
        transition->kind = kind;
        transition->remaining = TRANSITION_STEPS;
        break;
    }
    transition->steps++;
    options_help_index = request->caption_index;
    options_page_still = 1;
    // during TRANSITION_LEAVE this returns 0 on every step. only the top page
    // draws
    switch (transition->kind) {
    case OPTIONS_TRANSITION_PAGE_OPEN: {
        unsigned int elapsed = TRANSITION_STEPS - transition->remaining;
        transition->fade = 1.0F - TRANSITION_FRACTION(elapsed);
        transition->progress = TRANSITION_FRACTION(elapsed);
        transition->fade_other = 1.0F - transition->fade;
        transition->offset =
            -float_to_int(transition->fade * options_slide_distance);
        options_caption_message.id = 0;
        result = 1;
        options_page_still = 0;
        break;
    }
    case OPTIONS_TRANSITION_PAGE_CLOSE: {
        unsigned int elapsed = TRANSITION_STEPS - transition->remaining;
        transition->fade = TRANSITION_FRACTION(elapsed);
        transition->fade_other = 1.0F - TRANSITION_FRACTION(elapsed);
        transition->progress = TRANSITION_FRACTION(elapsed);
        transition->offset =
            -float_to_int(transition->fade * options_slide_distance);
        options_caption_message.id = 0;
        result = 1;
        options_page_still = 0;
        break;
    }
    case OPTIONS_TRANSITION_INNER_CLOSE: {
        unsigned int elapsed = TRANSITION_STEPS - transition->remaining;
        transition->fade = 1.0F - TRANSITION_FRACTION(elapsed);
        transition->progress = TRANSITION_FRACTION(elapsed);
        transition->fade_other = 1.0F - transition->fade;
        transition->offset = -float_to_int(transition->fade * PAGE_INNER_SLIDE);
        result = 1;
        options_page_still = 0;
        break;
    }
    case OPTIONS_TRANSITION_INNER_OPEN: {
        unsigned int elapsed = TRANSITION_STEPS - transition->remaining;
        transition->fade = TRANSITION_FRACTION(elapsed);
        transition->fade_other = 1.0F - TRANSITION_FRACTION(elapsed);
        transition->progress = TRANSITION_FRACTION(elapsed);
        transition->offset = -float_to_int(transition->fade * PAGE_INNER_SLIDE);
        result = 1;
        options_page_still = 0;
        break;
    }
    }
    if (transition->kind != 0) {
        if (transition->remaining != 0) {
            transition->remaining--;
        } else if (transition->kind == TRANSITION_LEAVE ||
                   transition->kind == OPTIONS_TRANSITION_PAGE_CLOSE ||
                   transition->kind == OPTIONS_TRANSITION_INNER_CLOSE) {
            transition->kind = 0;
            transition->steps = 0;
            result = 0;
            options_page_still = 1;
        } else {
            transition_stop(transition);
            result = 0;
            options_page_still = 1;
        }
    }
    return result;
}
