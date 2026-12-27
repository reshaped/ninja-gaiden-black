// the title's choice screen

#include "game/boot.h"
#include "game/frame.h"
#include "hud/corner_icons.h"
#include "hud/hud.h"
#include "math/float.h"
#include "math/float_quotient.h"
#include "math/vector.h"
#include "menu/banner.h"
#include "menu/choice.h"
#include "menu/code_menu.h"
#include "menu/transition.h"
#include "menu/tween.h"
#include "movie/movie.h"
#include "render/color.h"
#include "render/graphics.h"
#include "render/quad.h"
#include "screen/tint.h"
#include "system/main.h"
#include "text/font.h"
#include "ui/bank_slots.h"
#include "ui/draw_list.h"
#include "ui/screen.h"
#include "ui/sprite.h"
#include "menu/choice_screen/values.inc"

#define SECOND_ROWS 3

static void choice_screen_prompt_skip(ChoiceFadeRequest *request)
{
}

unsigned char choice_screen_choices[MENU_CHOICES] = {
#include "menu/choice_screen/choice_screen_choices.inc"
};

unsigned char choice_screen_second_rows[SECOND_ROWS] = {
#include "menu/choice_screen/choice_screen_second_rows.inc"
};

short choice_backdrop_upper_mark_y = CHOICE_BACKDROP_UPPER_MARK_Y_INITIAL;

short choice_backdrop_lower_mark_y = CHOICE_BACKDROP_LOWER_MARK_Y_INITIAL;

float choice_backdrop_marks_scale = CHOICE_BACKDROP_MARKS_SCALE_INITIAL;

float choice_backdrop_centre_alpha = CHOICE_BACKDROP_CENTRE_ALPHA_INITIAL;

unsigned short choice_prompt_y = CHOICE_PROMPT_Y_INITIAL;

int unread_4389bc = CHOICE_UNREAD_INITIAL;

int screen_font;

int choice_screen_fade_state;

// set as the screen enters and leaves. nothing reads it
ChoiceFadeRequest choice_screen_request;

int choice_backdrop_scroll;

void choice_screen_fade_state_step(void)
{
    switch (choice_screen_fade_state) {
    case CHOICE_FADE_IN:
        screen_level = 1.0F - FLOAT_QUOTIENT((float)screen_steps_left,
                                             CHOICE_FADE_IN_STEPS);
        if (--screen_steps_left == 0) {
            choice_screen_fade_state = CHOICE_FADE_HELD;
            screen_steps_left = 0;
            screen_steps = 0;
            screen_level = 1.0F;
        }
        break;
    case CHOICE_FADE_HELD:
        screen_steps++;
        break;
    case CHOICE_FADE_OUT:
        screen_level = TRANSITION_FRACTION(screen_steps_left);
        // @hack spelling: screen_steps_left is unsigned, so == 0 states the
        // whole <= 0 test
        screen_steps_left--;
        screen_steps++;
        if (screen_steps_left <= 0) {
            choice_screen_fade_state = CHOICE_FADE_REST;
            choice_backdrop_scroll = 0;
            screen_steps_left = CHOICE_FADE_IN_STEPS;
            screen_steps = 0;
            screen_level = 0.0F;
        }
        break;
    }
}

// the moves' lengths
#define ENTER_SIXTIETHS 30
#define TAKEN_SIXTIETHS 20
#define SECOND_SIXTIETHS 10
// CHOICE_MOVE_TAKEN holds the level at 1, then lets it fall
#define TAKEN_HELD_STEPS 10
#define TAKEN_FALL_SIXTIETHS 10
#define ENTER_TINT_STEPS 30
#define TAKEN_TINT_STEPS 10

int choice_screen_fader_step(ChoiceScreenFade *fader,
                             ChoiceFadeRequest *request)
{
    int result = 0;
    switch (request->move) {
    case TRANSITION_ENTER:
        // @hack redundant: the steps, the move and the level cleared before
        // the enter sets them
        fader->steps = 0;
        fader->move = 0;
        fader->unk_a = 0;
        screen_steps = 0;
        screen_steps_left = 0;
        choice_screen_fade_state = CHOICE_FADE_HELD;
        screen_level = 1.0F;
        fader->level = 0.0F;
        screen_tint_start(0, SCREEN_TINT_BLACK, ENTER_TINT_STEPS, 0xff, 0, 1);
        screen_tint_fade_to(0, ENTER_TINT_STEPS, 0);
        screen_tints_blend_mode = BLEND_MODE_ALPHA;
        fader->move = TRANSITION_ENTER;
        fader->steps = SIXTIETHS_IN_STEPS(ENTER_SIXTIETHS);
        break;
    case CHOICE_MOVE_TAKEN:
        fader->move = CHOICE_MOVE_TAKEN;
        fader->steps = SIXTIETHS_IN_STEPS(TAKEN_SIXTIETHS);
        screen_tint_start(1, SCREEN_TINT_WHITE, TAKEN_TINT_STEPS, 0xa0, 0, 0);
        screen_tint_fade_to(1, TAKEN_TINT_STEPS, 0);
        screen_tints_blend_mode = BLEND_MODE_ADD_ALPHA;
        break;
    case CHOICE_MOVE_SECOND:
        fader->move = CHOICE_MOVE_SECOND;
        fader->steps = SIXTIETHS_IN_STEPS(SECOND_SIXTIETHS);
        break;
    }
    switch (fader->move) {
    case TRANSITION_ENTER:
        fader->level =
            (float)(SIXTIETHS_IN_STEPS(ENTER_SIXTIETHS) - fader->steps) /
            SIXTIETHS_IN_STEPS(ENTER_SIXTIETHS);
        result = 1;
        break;
    case CHOICE_MOVE_TAKEN: {
        unsigned int gone = SIXTIETHS_IN_STEPS(TAKEN_SIXTIETHS) - fader->steps;
        if (gone >= TAKEN_HELD_STEPS) {
            fader->level = 1.0F - (float)(gone - TAKEN_HELD_STEPS) /
                                      SIXTIETHS_IN_STEPS(TAKEN_FALL_SIXTIETHS);
        } else {
            fader->level = 1.0F;
        }
        result = 1;
        break;
    }
    case CHOICE_MOVE_SECOND:
        fader->level =
            (float)(SIXTIETHS_IN_STEPS(SECOND_SIXTIETHS) - fader->steps) /
            SIXTIETHS_IN_STEPS(SECOND_SIXTIETHS);
        result = 1;
        break;
    }
    if (fader->move != 0) {
        if (fader->steps != 0) {
            fader->steps--;
        } else {
            if (fader->move == CHOICE_MOVE_TAKEN) {
                fader->move = 0;
                return 0;
            }
            // @hack redundant: steps cleared where it is 0 already
            fader->steps = 0;
            fader->level = 0.0F;
            fader->move = 0;
            fader->unk_a = 0;
            return 0;
        }
    }
    return result;
}

void choice_screen_enter(void)
{
    unsigned short keys[2] = {SUBTITLE_KEY, OPTIONS_KEY};
    if (language == LANGUAGE_JAPANESE) {
        key_slots_take(2, keys, KEY_SLOT_UNNAMED);
    }
    if (choice_screen_fade_state == CHOICE_FADE_REST) {
        screen_font = FONT_OTHER;
        if (language == LANGUAGE_JAPANESE) {
            screen_font = FONT_FULL_WIDTH;
        }
        choice_screen_request.choices = choice_screen_choices;
        choice_screen_request.second_rows = choice_screen_second_rows;
        choice_screen_request.row = 0;
        choice_screen_request.row_moved_from = 0;
        choice_screen_request.count = MENU_CHOICES;
        choice_screen_request.second_count = SECOND_ROWS;
        choice_screen_request.rows_shown = MENU_CHOICES;
        choice_screen_request.first = 0;
        choice_screen_request.drawn = CHOICE_DRAWN_NONE;
        choice_screen_request.turn = 0;
        choice_screen_request.move = TRANSITION_ENTER;
        code_menu_drawn = 0;
        hud_shown = 0;
        corner_icons_reset();
    }
}

void choice_screen_leave(void)
{
    choice_screen_request.choices = choice_screen_choices;
    choice_screen_request.second_rows = choice_screen_second_rows;
    choice_screen_request.row = 0;
    choice_screen_request.row_moved_from = 0;
    choice_screen_request.count = MENU_CHOICES;
    choice_screen_request.second_count = SECOND_ROWS;
    choice_screen_request.move = 0;
    choice_screen_request.rows_shown = MENU_CHOICES;
    choice_screen_request.first = 0;
    choice_screen_request.drawn = CHOICE_DRAWN_NONE;
    choice_screen_request.turn = 0;
    hud_shown = 1;
    screen_tint_stop(0);
}

#define CHOICE_PANEL_ORDER 0x1b8
#define CHOICE_MIDDLE_ORDER 0x1b9
#define CHOICE_SIDES_ORDER 0x1ba
#define CHOICE_PROMPT_ORDER 0x1ca
#define CHOICE_FOOTER_ORDER 0x1cb
#define CHOICE_MARKS_ORDER 0x1cc

#define CHOICE_LEFT_IMAGE 0xc1
#define CHOICE_RIGHT_IMAGE 0xc2
#define CHOICE_RIGHT_X 512

void choice_screen_backdrop_draw(float alpha)
{
    if (!screen_steps) {
        return;
    }
    // @hack type: black and half_black are Vectors rather than FloatColors
    Vector black = {0.0F, 0.0F, 0.0F, 255.0F};
    Vector half_black = {0.0F, 0.0F, 0.0F, 128.0F};
    float scale_x = system_state.video_flags & XC_VIDEO_FLAGS_WIDESCREEN
                        ? WIDE_BUFFER_WIDTH_SCALE
                        : 1.0F;
    // @hack type: the remainder is cast to short before its negation, though
    // negating it needs no cast
    choice_backdrop_scroll =
        -(short)(float_to_int(screen_steps * 0.5F) %
                 (present_parameters.BackBufferHeight * 2 - 8));
    int middle = present_parameters.BackBufferWidth / 2;
    Panel panel;
    panel.x = 0;
    panel.y = 0;
    panel.width = present_parameters.BackBufferWidth;
    panel.height = present_parameters.BackBufferHeight;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel.blend = QUAD_BLEND_ALPHA;
    panel.blended = 0;
    panel.outline = 0;
    panel.order = CHOICE_PANEL_ORDER;
    // @hack redundant: the other three corners set, though blending is off
    unsigned int color = color_pack(&black.x);
    panel.color_bottom_right = color;
    panel.color_bottom_left = color;
    panel.color_top_right = color;
    panel.color = color;
    panel_queue(&panel);
    // @hack redundant: the sprite_init call recomputes BackBufferWidth / 2
    // though middle already holds it
    Sprite sprite;
    sprite_init(&sprite, TITLE_MIDDLE_IMAGE,
                present_parameters.BackBufferWidth / 2,
                present_parameters.BackBufferHeight / 2, CHOICE_MIDDLE_ORDER);
    sprite.scale_x = scale_x;
    sprite.alpha = choice_backdrop_centre_alpha;
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite_queue(&sprite);
    sprite_init(&sprite, CHOICE_LEFT_IMAGE, 0, 0, CHOICE_SIDES_ORDER);
    sprite.color = color_pack(&half_black.x);
    sprite_queue(&sprite);
    sprite_init(&sprite, CHOICE_RIGHT_IMAGE, CHOICE_RIGHT_X, 0,
                CHOICE_SIDES_ORDER);
    sprite.color = color_pack(&half_black.x);
    sprite_queue(&sprite);
    sprite_init(&sprite, TITLE_UPPER_MARK_IMAGE, middle,
                choice_backdrop_upper_mark_y, CHOICE_MARKS_ORDER);
    sprite.scale_x = choice_backdrop_marks_scale * scale_x;
    sprite.scale_y = choice_backdrop_marks_scale;
    sprite.alpha = alpha;
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite_queue(&sprite);
    sprite_init(&sprite, TITLE_LOWER_MARK_IMAGE, middle,
                choice_backdrop_lower_mark_y, CHOICE_MARKS_ORDER);
    sprite.scale_x = choice_backdrop_marks_scale * scale_x;
    sprite.scale_y = choice_backdrop_marks_scale;
    sprite.alpha = alpha;
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite_queue(&sprite);
    sprite_init(&sprite, TITLE_FOOTER_IMAGE, TITLE_FOOTER_X, TITLE_FOOTER_Y,
                CHOICE_FOOTER_ORDER);
    sprite_queue(&sprite);
}

void choice_screen_prompt_draw(ChoiceFadeRequest *request)
{
    if (!screen_steps) {
        return;
    }
    float pulse =
        pulse_between(screen_steps, steps_per_second / 2,
                      TITLE_PROMPT_PULSE_LOW, TITLE_PROMPT_PULSE_HIGH);
    float *alpha = &pulse;
    int middle = present_parameters.BackBufferWidth / 2;
    // @hack link: calls to choice_screen_prompt_skip for both lists keep
    // sprite_init out of line where a single test of CHOICE_DRAWN_NONE would
    // let it inline
    switch (request->drawn) {
    case CHOICE_DRAWN_NONE: {
        // @hack redundant: both sprites repeat sprite_init's scales. the
        // first repeats its alpha too
        Sprite sprite;
        sprite_init(&sprite, TITLE_PROMPT_IMAGE, middle, choice_prompt_y,
                    CHOICE_PROMPT_ORDER);
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.scale_y = 1.0F;
        sprite.scale_x = 1.0F;
        sprite.alpha = 1.0F;
        sprite_queue(&sprite);
        sprite_init(&sprite, TITLE_PROMPT_OVERLAY_IMAGE, middle,
                    choice_prompt_y, CHOICE_PROMPT_ORDER + 1);
        sprite.scale_y = 1.0F;
        sprite.scale_x = 1.0F;
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.alpha = *alpha;
        sprite_queue(&sprite);
        break;
    }
    case CHOICE_DRAWN_CHOICES:
        choice_screen_prompt_skip(request);
        break;
    case CHOICE_DRAWN_SECOND:
        choice_screen_prompt_skip(request);
        break;
    }
}
