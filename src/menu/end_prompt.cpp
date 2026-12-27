// the end question and the offer, and the logo, shade and answers they share

#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "game/boot.h"
#include "game/frame.h"
#include "input/pad.h"
#include "math/vector.h"
#include "menu/end_prompt.h"
#include "menu/level.h"
#include "menu/style.h"
#include "menu/tween.h"
#include "render/color.h"
#include "render/graphics.h"
#include "render/quad.h"
#include "save/system_save.h"
#include "screen/freeze.h"
#include "screen/screen.h"
#include "screen/tint.h"
#include "sound/play.h"
#include "sound/stream.h"
#include "system/main.h"
#include "text/texts.h"
#include "ui/draw_list.h"
#include "ui/label.h"
#include "ui/sprite.h"
#include "menu/end_prompt/values.inc"

void end_logo_draw(float alpha, unsigned int color);
void end_shade_queue(unsigned int color);
void question_answers_draw(Question *question, float alpha);
void end_text_draw(unsigned int id);
void question_answer_toggle(Question *question, unsigned char port);

#define TAKE_BUTTONS (PAD_A | PAD_START | PAD_X)
// an answer's sound. the first answer to the question, and to the offer's
// last round, plays MENU_CONFIRM_SOUND instead
#define ANSWER_SOUND 6

#define SHOWING_STEPS 100
// the shade fades with every frame since the game began. it lies on an
// opaque black panel, so the fade never shows
#define SHADE_LEAST 0.4F
#define SHADE_FALL 0.002F
#define OFFER_ROUNDS 3

// the bounds of the pulses, in 256ths. the highlight falls to 0
#define GLOW_PULSE_LOW 25
#define GLOW_PULSE_HIGH 77
#define HIGHLIGHT_PULSE_HIGH 128

// the draw orders, from the back
#define BLACK_ORDER 0x1b8
#define SHADE_ORDER 0x1b9
#define GLOW_ORDER 0x1cb // the logo's mark and the lit answer
#define LOGO_ORDER 0x1cc // and the text's and the answers'

// the texts by end_offer.round, OFFER_ENDING's last
unsigned int end_offer_texts[OFFER_ROUNDS + 1] = {
#include "menu/end_prompt/end_offer_texts.inc"
};

int menu_font = MENU_FONT_INITIAL;

Question end_question;

EndOffer end_offer;

// an answer's end: the steps in all, and the step the fade to black starts
#define ENDING_STEPS 90
#define TAKEN_BLACK_STEP 32
#define DECLINED_BLACK_STEP 30
#define BLACK_FADE_STEPS 60
#define FLASH_STEPS 30

int question_step(Question *question)
{
    int result = QUESTION_STEP_NONE;
    switch (question->state) {
    case QUESTION_SHOWING:
        if (question->changed) {
            question->left = SHOWING_STEPS;
            question->changed = 0;
            screen_tint_stop(0);
        }
        result = QUESTION_STEP_RUNNING;
        break;
    case QUESTION_DECLINED:
        if (question->changed) {
            question->left = ENDING_STEPS;
            // @hack redundant: the state stored again
            question->state = QUESTION_DECLINED;
            question->changed = 0;
            clear_color_set(&vector_zero.x);
        }
        if (ENDING_STEPS - question->left == DECLINED_BLACK_STEP) {
            screen_tint_start(0, SCREEN_TINT_BLACK, SCREEN_TINT_HELD, 0, 0, 0);
            screen_tint_fade_to(0, BLACK_FADE_STEPS, 0xff);
            screen_tints_blend_mode = BLEND_MODE_ALPHA;
        }
        result = QUESTION_STEP_RUNNING;
        break;
    case QUESTION_TAKEN:
        if (question->changed) {
            question->left = ENDING_STEPS;
            // @hack redundant: the state stored again
            question->state = QUESTION_TAKEN;
            screen_tint_start(1, SCREEN_TINT_WHITE, FLASH_STEPS, 0x80, 0, 0);
            screen_tint_fade_to(1, FLASH_STEPS, 0);
            screen_tints_blend_mode = BLEND_MODE_ADD_ALPHA;
            question->changed = 0;
            clear_color_set(&vector_zero.x);
        }
        if (ENDING_STEPS - question->left == TAKEN_BLACK_STEP) {
            screen_tint_start(0, SCREEN_TINT_BLACK, SCREEN_TINT_HELD, 0, 0, 0);
            screen_tint_fade_to(0, BLACK_FADE_STEPS, 0xff);
            screen_tints_blend_mode = BLEND_MODE_ALPHA;
        }
        result = QUESTION_STEP_RUNNING;
        break;
    case QUESTION_ASKING:
        question_answer_toggle(question, player_pads[0]);
        if (pads[player_pads[0]].pressed & TAKE_BUTTONS) {
            if (question->choice) {
                bank_sound_start(ANSWER_SOUND, SOUND_NO_UNIT);
                question->state = QUESTION_DECLINED;
            } else {
                bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
                question->state = QUESTION_TAKEN;
            }
            // the countdown below takes this step, and the new state must
            // start before it can end
            question->left = 1;
            question->changed = 1;
        }
        result = QUESTION_STEP_RUNNING;
        break;
    case QUESTION_WAITING:
        if (pads[player_pads[0]].pressed & TAKE_BUTTONS) {
            question->state = QUESTION_DECLINED;
            question->left = 1;
            question->changed = 1;
        }
        result = QUESTION_STEP_RUNNING;
        break;
    }
    if (question->state != QUESTION_NONE &&
        question->state != QUESTION_ASKING &&
        question->state != QUESTION_WAITING) {
        if (question->left != 0) {
            question->left--;
        } else {
            switch (question->state) {
            case QUESTION_SHOWING:
                if (screen_freeze_steps < 0) {
                    // @hack redundant: result holds this already
                    result = QUESTION_STEP_RUNNING;
                    question->state = QUESTION_ASKING;
                    question->changed = 1;
                }
                break;
            case QUESTION_TAKEN:
                question->state = QUESTION_NONE;
                question->changed = 1;
                result = QUESTION_STEP_TAKEN;
                break;
            case QUESTION_DECLINED:
                question->state = QUESTION_NONE;
                question->changed = 1;
                result = QUESTION_STEP_DECLINED;
                break;
            // @hack redundant: the outer test excludes every other state
            default:
                result = QUESTION_STEP_NONE;
                break;
            }
        }
    }
    if (question->state != QUESTION_NONE &&
        question->state != QUESTION_SHOWING) {
        question->asked_steps++;
        question->turned_steps++;
    }
    return result;
}

#define LOGO_FADE_STEPS 20
#define END_QUESTION_TEXT_ID 0x5a

int end_question_step_draw(void)
{
    int result = question_step(&end_question);
    // @hack type: copy frame_count to an unsigned int instead of keeping
    // its int type
    unsigned int frames = system_state.frame_count;
    if (end_question.state == QUESTION_NONE) {
        return result;
    }
    float glow = pulse_between(frames, steps_per_second, GLOW_PULSE_LOW,
                               GLOW_PULSE_HIGH);
    float darkness;
    float highlight_alpha;
    if (end_question.state == QUESTION_ASKING) {
        darkness = 1.0F - frames * SHADE_FALL;
        if (darkness > 1.0F) {
            darkness = 1.0F;
        } else if (darkness < SHADE_LEAST) {
            darkness = SHADE_LEAST;
        }
        highlight_alpha =
            pulse_between(end_question.turned_steps, steps_per_second / 2, 0,
                          HIGHLIGHT_PULSE_HIGH);
    } else {
        darkness = SHADE_LEAST;
        // @hack redundant: highlight computed when no answers are drawn
        highlight_alpha = (short)(end_question.left - 60) * (1.0F / 30.0F);
        if (highlight_alpha > 1.0F) {
            highlight_alpha = 1.0F;
        } else if (highlight_alpha < 0.0F) {
            highlight_alpha = 0.0F;
        }
    }
    float alpha;
    if (end_question.state == QUESTION_SHOWING) {
        // @hack type: declare shown as short instead of int
        short shown = SHOWING_STEPS - end_question.left;
        if (shown <= LOGO_FADE_STEPS) {
            alpha = shown * (1.0F / LOGO_FADE_STEPS);
        } else {
            alpha = 1.0F;
        }
    } else {
        alpha = 1.0F;
    }
    // @hack type: store red and shade as Vectors instead of FloatColors
    Vector red = {255.0F, 0.0F, 0.0F, glow * 255.0F};
    Vector shade = {0.0F, 0.0F, 0.0F, darkness * 255.0F};
    end_logo_draw(alpha, color_pack(&red.x));
    switch (end_question.state) {
    case QUESTION_ASKING:
    case QUESTION_WAITING:
    case QUESTION_TAKEN:
    case QUESTION_DECLINED:
        end_shade_queue(color_pack(&shade.x));
        // the step that ended QUESTION_SHOWING counts in asked_steps. the
        // answers show from the next, the first to read the pad
        if (end_question.state == QUESTION_ASKING &&
            end_question.asked_steps > 1) {
            question_answers_draw(&end_question, highlight_alpha);
            end_text_draw(END_QUESTION_TEXT_ID);
        }
        break;
    }
    return result;
}

#define LOGO_RIGHT_IMAGE 0x145

void end_logo_draw(float alpha, unsigned int color)
{
#ifdef NGB_ARM64
    const ngb::KeptShape shape(ngb::KeptShape::middle);
#endif
    // text_language reaches only the first two of each table, which agree
    short xs[LANGUAGES] = {215, 215, 105, 234, 215, 105};
    short ys[LANGUAGES] = {218, 218, 202, 208, 218, 207};
    int logos[LANGUAGES] = {0x144, 0x144, 0x14b, 0x14c, 0x144, 0x14d};
    int marks[LANGUAGES] = {0x146, 0x146, 0x14e, 0x14f, 0x146, 0x150};
    Sprite sprite;
    sprite_init(&sprite, logos[text_language], xs[text_language],
                ys[text_language], LOGO_ORDER);
    sprite.alpha = alpha;
    sprite_queue(&sprite);
    // always so: text_language is one or the other
    if (text_language == TEXT_OTHER || text_language == TEXT_JAPANESE) {
        sprite_init(&sprite, LOGO_RIGHT_IMAGE, 471, 219, LOGO_ORDER);
        sprite.alpha = alpha;
        sprite_queue(&sprite);
    }
    sprite_init(&sprite, marks[text_language], SCREEN_MIDDLE_X, 238,
                GLOW_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.color = color;
    sprite.blend = QUAD_BLEND_ADD_ALPHA;
    sprite_queue(&sprite);
}

static inline void panel_set_full_screen(Panel *panel, unsigned int color,
                                         unsigned short order)
{
    panel->color_top_right = panel->color_bottom_left =
        panel->color_bottom_right = OPAQUE_BLACK;
    panel->x = 0;
    panel->y = 0;
    panel->width = present_parameters.BackBufferWidth;
    // @bug logic: the width taken for the height too. the panel reaches past
    // the bottom of the screen
    panel->height = present_parameters.BackBufferWidth;
    panel->blend = QUAD_BLEND_ALPHA;
    panel->blended = 0;
    panel->outline = 0;
    panel->color = color;
    panel->order = order;
    panel->anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
}

void end_shade_queue(unsigned int color)
{
    Panel panel;
    panel_set_full_screen(&panel, OPAQUE_BLACK, BLACK_ORDER);
    panel_queue(&panel);
    panel_set_full_screen(&panel, color, SHADE_ORDER);
    panel_queue(&panel);
}

#define ANSWER_COLOR 0xffff0000
#define FIRST_X 261
#define SECOND_X 463
#define CHOSEN_SCALE 1.2F

void question_answers_draw(Question *question, float alpha)
{
#ifdef NGB_ARM64
    const ngb::KeptShape shape(ngb::KeptShape::middle);
#endif
    // as for the logo, only the first two of each table are reached
    int firsts[LANGUAGES] = {0x147, 0x147, 0x151, 0x155, 0x159, 0x15d};
    int seconds[LANGUAGES] = {0x148, 0x148, 0x152, 0x156, 0x15a, 0x15e};
    int firsts_lit[LANGUAGES] = {0x149, 0x149, 0x153, 0x157, 0x15b, 0x15f};
    int seconds_lit[LANGUAGES] = {0x14a, 0x14a, 0x154, 0x158, 0x15c, 0x160};
    short ys[LANGUAGES] = {410, 410, 402, 402, 402, 402};
    Sprite sprite;
    sprite_init(&sprite, firsts[text_language], FIRST_X, ys[text_language],
                LOGO_ORDER);
    sprite.color = ANSWER_COLOR;
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.blend = QUAD_BLEND_ADD_ALPHA;
    if (question->choice == 0) {
        sprite.scale_x = sprite.scale_y = CHOSEN_SCALE;
    }
    sprite_queue(&sprite);
    sprite_init(&sprite, seconds[text_language], SECOND_X, ys[text_language],
                LOGO_ORDER);
    sprite.color = ANSWER_COLOR;
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.blend = QUAD_BLEND_ADD_ALPHA;
    if (question->choice != 0) {
        sprite.scale_x = sprite.scale_y = CHOSEN_SCALE;
    }
    sprite_queue(&sprite);
    // @hack spelling: queue the highlight in each branch instead of drawing it
    // once after choosing its image and position
    if (question->choice != 0) {
        sprite_init(&sprite, seconds_lit[text_language], SECOND_X,
                    ys[text_language], GLOW_ORDER);
        sprite.alpha = alpha;
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.blend = QUAD_BLEND_ADD_ALPHA;
        sprite.scale_x = sprite.scale_y = CHOSEN_SCALE;
        sprite_queue(&sprite);
    } else {
        sprite_init(&sprite, firsts_lit[text_language], FIRST_X,
                    ys[text_language], GLOW_ORDER);
        sprite.alpha = alpha;
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.blend = QUAD_BLEND_ADD_ALPHA;
        sprite.scale_x = sprite.scale_y = CHOSEN_SCALE;
        sprite_queue(&sprite);
    }
}

void end_text_draw(unsigned int id)
{
#ifdef NGB_ARM64
    const ngb::KeptShape shape(ngb::KeptShape::middle);
#endif
    const char *text = text_for(id, text_language);
    if (!text) {
        return;
    }
    Label label;
    label_init(&label, text, SCREEN_MIDDLE_X, 342, LOGO_ORDER, menu_font);
    label.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    label_draw(&label);
}

#define TURN_BUTTONS (PAD_WAY_LEFT | PAD_WAY_RIGHT)

void question_answer_toggle(Question *question, unsigned char port)
{
    if (pads[port].repeated & TURN_BUTTONS) {
        question->choice ^= 1;
        bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
        question->turned_steps = 0;
    }
}

#define OFFER_WAIT_STEPS 60
#define ENDING_LEAST_STEPS 60 // and until its voice ends
#define LAST_ROUND_VOICE 0x10c // only for a LANGUAGE_JAPANESE voice
#define ENDING_VOICE 0x13b // only for a LANGUAGE_ENGLISH voice

int end_offer_step_draw(void)
{
    int result = OFFER_STEP_RUNNING;
    // @hack type: copy frame_count to an unsigned int instead of keeping
    // its int type
    unsigned int frames = system_state.frame_count;
    float glow = pulse_between(frames, steps_per_second, GLOW_PULSE_LOW,
                               GLOW_PULSE_HIGH);
    float highlight_alpha =
        pulse_between(end_offer.prompt.turned_steps, steps_per_second / 2, 0,
                      HIGHLIGHT_PULSE_HIGH);
    float darkness = 1.0F - frames * SHADE_FALL;
    if (darkness > 1.0F) {
        darkness = 1.0F;
    } else if (darkness < SHADE_LEAST) {
        darkness = SHADE_LEAST;
    }
    // @hack type: store red and shade as Vectors instead of FloatColors
    Vector red = {255.0F, 0.0F, 0.0F, glow * 255.0F};
    Vector shade = {0.0F, 0.0F, 0.0F, darkness * 255.0F};
    end_logo_draw(1.0F, color_pack(&red.x));
    end_shade_queue(color_pack(&shade.x));
    switch (end_offer.state) {
    case OFFER_ASKING:
        if (end_offer.round == OFFER_ROUNDS - 1 &&
            end_offer.prompt.asked_steps == 1 &&
            system_save.voice_language == LANGUAGE_JAPANESE) {
            sound_start_unplaced(SOUND_STREAM | LAST_ROUND_VOICE);
        }
        question_answers_draw(&end_offer.prompt, highlight_alpha);
        end_text_draw(end_offer_texts[end_offer.round]);
        question_answer_toggle(&end_offer.prompt, player_pads[0]);
        if (pads[player_pads[0]].pressed & TAKE_BUTTONS) {
            if (end_offer.prompt.choice) {
                bank_sound_start(ANSWER_SOUND, SOUND_NO_UNIT);
                result = OFFER_STEP_DECLINED;
            } else {
                end_offer.round++;
                if (end_offer.round == OFFER_ROUNDS) {
                    bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
                    if (system_save.voice_language == LANGUAGE_JAPANESE &&
                        language == LANGUAGE_JAPANESE) {
                        result = OFFER_STEP_TAKEN;
                    } else {
                        end_offer.state = OFFER_WAITING;
                        end_offer.wait = OFFER_WAIT_STEPS;
                    }
                } else {
                    bank_sound_start(ANSWER_SOUND, SOUND_NO_UNIT);
                    end_offer.state = OFFER_WAITING;
                    end_offer.wait = OFFER_WAIT_STEPS;
                }
            }
            end_offer.prompt.asked_steps = 0;
        }
        break;
    case OFFER_WAITING:
        if (end_offer.wait > 0) {
            end_offer.wait--;
        } else if (end_offer.round == OFFER_ROUNDS) {
            end_offer.prompt.asked_steps = 0;
            end_offer.state = OFFER_ENDING;
        } else {
            end_offer.prompt.asked_steps = 0;
            end_offer.state = OFFER_ASKING;
        }
        break;
    case OFFER_ENDING:
        if (language != LANGUAGE_JAPANESE) {
            end_text_draw(end_offer_texts[end_offer.round]);
        }
        if (end_offer.prompt.asked_steps == 1 &&
            system_save.voice_language == LANGUAGE_ENGLISH) {
            sound_start_unplaced(SOUND_STREAM | ENDING_VOICE);
        }
        if (end_offer.prompt.asked_steps >= ENDING_LEAST_STEPS &&
            !stream_sound_is_playing(ENDING_VOICE)) {
            result = OFFER_STEP_TAKEN;
        }
        break;
    }
    end_offer.prompt.asked_steps++;
    end_offer.prompt.turned_steps++;
    return result;
}
