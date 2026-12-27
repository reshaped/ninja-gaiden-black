// the end of a mission, and the title a mission starts with on the chapter
// screen. both open with a show of an emblem that comes in and lands

#include <stdio.h>
#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "game/boot.h"
#include "game/frame.h"
#include "game/mode.h"
#include "game/score.h"
#include "game/world.h"
#include "hud/hud.h"
#include "hud/score_panel.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "map/ids.h"
#include "map/map.h"
#include "math/float.h"
#include "math/scalar.h"
#include "math/vector.h"
#include "menu/mission_end.h"
#include "menu/mission_select.h"
#include "menu/wheel_cursor.h"
#include "render/graphics.h"
#include "render/quad.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "screen/screen.h"
#include "screen/tint.h"
#include "sound/play.h"
#include "sound/stream.h"
#include "text/font.h"
#include "text/texts.h"
#include "ui/label.h"
#include "ui/message_window.h"
#include "ui/number.h"
#include "ui/pulse.h"
#include "ui/results.h"
#include "ui/sprite.h"
#include "ui/text_box.h"
#include "menu/mission_end/text.inc"
#include "menu/mission_end/values.inc"

// at EMBLEM_LANDS_STEP (ui/results.h), the emblem grows and fades while
// two copies slide apart at the landing scale. the lettering stays put
#define LETTERING_STEP 80 // the lettering and its glow appear
#define BURST_STEP 81 // a copy of the glow stretches as it fades
#define BURST_STEPS 30
#define EMBLEM_HALFWAY_STEP 120
#define SETTLED_STEP 200 // the emblem is still but for its glow, which pulses
#define EMBLEM_HALFWAY_SOUND 0xa0
// how far out an echo would be at EMBLEM_GONE_STEP, in pixels
#define ECHOES_SPREAD 80.0F
#define GLOW_PULSE_PEAK 204 // of 255. a pulse takes two seconds
#define RED_EMBLEM_ORDER 0x1cf
#define RED_LETTERING_ORDER 0x1d0
#define EMBLEM_ORDER 0x1d1
#define GLOW_ORDER 0x1d2
#define BURST_ORDER 0x1d3
#define LINE_ORDER 0x1cd
#define SCORE_ORDER 0x1ce

void mission_title_row_line_draw(void);
void mission_title_number_line_draw(void);
void mission_title_name_line_draw(void);
void __stdcall mission_end_emblem_draw(const MissionEndPhase *phase);
void __stdcall mission_end_score_draw(float alpha);
void __stdcall mission_end_score_heading_queue(float alpha);

// fraction of the fade complete at step now, clamped to [0, 1]. start is the
// first step and steps is the duration
static inline float fade_at(int now, int start, int steps)
{
    float fade = (float)(now - start) / (float)steps;
    if (fade < 0.0F) {
        fade = 0.0F;
    }
    return fade > 1.0F ? 1.0F : fade;
}

// the text id of each mission's name
extern const unsigned int mission_name_texts[MISSIONS] = {
#include "menu/mission_end/mission_name_texts.inc"
};

// the steps of the end's fade to black
int mission_end_leave_steps = MISSION_END_LEAVE_STEPS_INITIAL;

// the steps before a press can leave the end
int mission_end_ready_steps = MISSION_END_READY_STEPS_INITIAL;

int mission_end_score_fade_start = MISSION_END_SCORE_FADE_START_INITIAL;

int mission_end_score_fade_steps = MISSION_END_SCORE_FADE_STEPS_INITIAL;

// vertical coordinates below give the center of each image in pixels
short mission_end_score_heading_y = MISSION_END_SCORE_HEADING_Y_INITIAL;

float mission_end_score_heading_scale = MISSION_END_SCORE_HEADING_SCALE_INITIAL;

float mission_end_score_scale = MISSION_END_SCORE_SCALE_INITIAL;

short mission_end_score_y = MISSION_END_SCORE_Y_INITIAL;

// starting step of the mission end emblem animation
int emblem_start_step = EMBLEM_START_STEP_INITIAL;

float emblem_landed_scale = EMBLEM_LANDED_SCALE_INITIAL;

float emblem_start_scale = EMBLEM_START_SCALE_INITIAL;

short emblem_y = EMBLEM_Y_INITIAL;

// the mark of a new best score
float mission_end_best_mark_scale = MISSION_END_BEST_MARK_SCALE_INITIAL;

unsigned short mission_end_best_mark_y = MISSION_END_BEST_MARK_Y_INITIAL;

// the title's lines. each fades in from step _fade_start over _fade_steps
int mission_title_name_fade_steps = MISSION_TITLE_NAME_FADE_STEPS_INITIAL;

int mission_title_name_fade_start = MISSION_TITLE_NAME_FADE_START_INITIAL;

short mission_title_name_y = MISSION_TITLE_NAME_Y_INITIAL;

int mission_title_number_fade_steps = MISSION_TITLE_NUMBER_FADE_STEPS_INITIAL;

int mission_title_number_fade_start = MISSION_TITLE_NUMBER_FADE_START_INITIAL;

short mission_title_number_y = MISSION_TITLE_NUMBER_Y_INITIAL;

int mission_title_row_fade_steps = MISSION_TITLE_ROW_FADE_STEPS_INITIAL;

int mission_title_row_fade_start = MISSION_TITLE_ROW_FADE_START_INITIAL;

short mission_title_row_y = MISSION_TITLE_ROW_Y_INITIAL;

// starting step of the title's emblem animation. the lines' fades ignore it
int mission_title_first_step = MISSION_TITLE_FIRST_STEP_INITIAL;

float mission_title_emblem_landed_scale =
    MISSION_TITLE_EMBLEM_LANDED_SCALE_INITIAL;

float mission_title_emblem_start_scale =
    MISSION_TITLE_EMBLEM_START_SCALE_INITIAL;

int mission_title_steps = 0;

// pixels added to the digit spacing after it is scaled. nothing sets it
short mission_end_score_spacing_extra;

#define TITLE_EMBLEM_IMAGE 0x808
#define TITLE_LETTERING_IMAGE 0x806
#define TITLE_GLOW_IMAGE 0x807

void mission_title_step_draw(void)
{
#ifdef NGB_ARM64
    const ngb::KeptShape shape(ngb::KeptShape::middle);
#endif
    int middle_x = present_parameters.BackBufferWidth / 2;
    int middle_y = present_parameters.BackBufferHeight / 2;
    int step = mission_title_steps + mission_title_first_step;
    switch (step) {
    case EMBLEM_HALFWAY_STEP:
        bank_sound_start(EMBLEM_HALFWAY_SOUND, SOUND_NO_UNIT);
        break;
    case EMBLEM_LANDS_STEP:
        bank_sound_start(EMBLEM_LANDS_SOUND, SOUND_NO_UNIT);
        rumble_request_set(player_pads[0], EMBLEM_LANDS_RUMBLE,
                           RUMBLE_PRIORITY_HIGHEST, RUMBLE_NO_OWNER, 0);
        break;
    }
    float emblem_alpha;
    float emblem_scale;
    // @hack redundant: each level_clamp on t below repeats the bounds
    // already set by the step range
    if (step >= EMBLEM_IN_STEP && step < EMBLEM_LANDS_STEP) {
        float t = level_clamp((step - EMBLEM_IN_STEP) *
                              (1.0F / (EMBLEM_LANDS_STEP - EMBLEM_IN_STEP)));
        emblem_alpha = t * t;
        emblem_scale = (mission_title_emblem_landed_scale -
                        mission_title_emblem_start_scale) *
                           (t * t) +
                       mission_title_emblem_start_scale;
    } else if (step >= EMBLEM_LANDS_STEP && step < EMBLEM_GONE_STEP) {
        float t = level_clamp((step - EMBLEM_LANDS_STEP) *
                              (1.0F / (EMBLEM_GONE_STEP - EMBLEM_LANDS_STEP)));
        emblem_alpha = 1.0F - t * t;
        emblem_scale = (mission_title_emblem_start_scale -
                        mission_title_emblem_landed_scale) *
                           (t * t) +
                       mission_title_emblem_landed_scale;
    } else {
        emblem_alpha = 0.0F;
        emblem_scale = 1.0F;
    }
    float afterimage_alpha =
        step >= EMBLEM_LANDS_STEP && step < SETTLED_STEP
            ? 1.0F - (step - EMBLEM_LANDS_STEP) *
                         (1.0F / (SETTLED_STEP - EMBLEM_LANDS_STEP))
            : 0.0F;
    float echoes_alpha;
    int spread;
    if (step >= EMBLEM_LANDS_STEP && step < EMBLEM_GONE_STEP) {
        float t = level_clamp((step - EMBLEM_LANDS_STEP) *
                              (1.0F / (EMBLEM_GONE_STEP - EMBLEM_LANDS_STEP)));
        echoes_alpha = (1.0F - t * t) * 0.5F;
        spread = float_to_int(t * t * ECHOES_SPREAD);
    } else {
        echoes_alpha = 0.0F;
        spread = 0;
    }
    float red_emblem_alpha = step >= EMBLEM_LANDS_STEP ? 0.2F : 0.0F;
    float lettering_alpha = step >= LETTERING_STEP ? 1.0F : 0.0F;
    float glow_alpha;
    if (step >= LETTERING_STEP && step < EMBLEM_LANDS_STEP) {
        glow_alpha = 1.0F - (step - LETTERING_STEP) *
                                (1.0F / (EMBLEM_LANDS_STEP - LETTERING_STEP));
    } else if (step >= EMBLEM_LANDS_STEP && step < SETTLED_STEP) {
        glow_alpha = 1.0F - (step - EMBLEM_LANDS_STEP) *
                                (1.0F / (SETTLED_STEP - EMBLEM_LANDS_STEP));
    } else if (step >= SETTLED_STEP) {
        glow_alpha =
            pulse(step - SETTLED_STEP, 0, GLOW_PULSE_PEAK, steps_per_second) *
            (1.0F / 255.0F);
    } else {
        glow_alpha = 0.0F;
    }
    float burst_alpha;
    float burst_width;
    if (step >= BURST_STEP && step < BURST_STEP + BURST_STEPS + 1) {
        float t = (step - BURST_STEP) * (1.0F / BURST_STEPS);
        burst_width = t * 9.0F + 1.0F;
        burst_alpha = 1.0F - t;
    } else {
        burst_width = 0.01F;
        burst_alpha = 0.0F;
    }
    float red_lettering_alpha = step >= LETTERING_STEP ? 0.5F : 0.0F;
    Sprite sprite;
    sprite_init(&sprite, TITLE_EMBLEM_IMAGE, SCREEN_MIDDLE_X, middle_y,
                EMBLEM_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.alpha = emblem_alpha;
    sprite.scale_x = sprite.scale_y = emblem_scale;
    sprite_queue(&sprite);
    sprite.alpha = afterimage_alpha;
    sprite.scale_x = sprite.scale_y = mission_title_emblem_landed_scale;
    sprite_queue(&sprite);
    sprite.x = SCREEN_MIDDLE_X - spread;
    sprite.alpha = echoes_alpha;
    // @hack redundant: the landed scale stored again here and on the red
    // emblem. the glows also repeat sprite_init's scale of 1
    sprite.scale_x = sprite.scale_y = mission_title_emblem_landed_scale;
    sprite_queue(&sprite);
    sprite.x = SCREEN_MIDDLE_X + spread;
    sprite_queue(&sprite);
    Vector red = {255.0F, 0.0F, 0.0F, 255.0F};
    sprite.alpha = red_emblem_alpha;
    sprite.x = SCREEN_MIDDLE_X;
    sprite.color = color_pack(&red.x);
    sprite.scale_x = sprite.scale_y = mission_title_emblem_landed_scale;
    sprite.order = RED_EMBLEM_ORDER;
    sprite.blend = QUAD_BLEND_ADD_ALPHA;
    sprite_queue(&sprite);
    sprite_init(&sprite, TITLE_LETTERING_IMAGE, middle_x, middle_y,
                EMBLEM_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.alpha = lettering_alpha;
    sprite_queue(&sprite);
    sprite_init(&sprite, TITLE_GLOW_IMAGE, middle_x, middle_y, GLOW_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.alpha = glow_alpha;
    sprite.scale_x = sprite.scale_y = 1.0F;
    sprite_queue(&sprite);
    sprite_init(&sprite, TITLE_GLOW_IMAGE, middle_x, middle_y, BURST_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.alpha = burst_alpha;
    sprite.scale_x = burst_width;
    sprite.scale_y = 1.0F;
    sprite_queue(&sprite);
    sprite_init(&sprite, TITLE_GLOW_IMAGE, middle_x, middle_y,
                RED_LETTERING_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.alpha = red_lettering_alpha;
    sprite.color = color_pack(&red.x);
    sprite.scale_x = sprite.scale_y = 1.0F;
    sprite.blend = QUAD_BLEND_ADD_ALPHA;
    sprite_queue(&sprite);
    mission_title_row_line_draw();
    WheelCursor *rows = &mission_select.rows;
    if (rows->current() != MISSION_LAST_ROW) {
        mission_title_number_line_draw();
    }
    mission_title_name_line_draw();
    mission_title_steps++;
}

// draw the title of the row picked in the mission select. CHAPTER_TITLE_GROUP
// is read by language, as text/texts.h says
void mission_title_row_line_draw(void)
{
    WheelCursor *rows = &mission_select.rows;
    int row = rows->current();
    const char *text = text_for(
        TEXT_ID(CHAPTER_TITLE_GROUP, row + CHAPTER_TITLE_FIRST), language);
    int font = language != LANGUAGE_JAPANESE ? FONT_OTHER : FONT_FULL_WIDTH;
    // @hack redundant: rows->current() is called again though row
    // holds the value
    if (rows->current() == MISSION_LAST_ROW) {
        font = FONT_OTHER;
    }
    Label label;
    label_init(&label, text, present_parameters.BackBufferWidth / 2,
               mission_title_row_y, LINE_ORDER, font);
    label.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    label.alpha = fade_at(mission_title_steps, mission_title_row_fade_start,
                          mission_title_row_fade_steps);
    label_draw(&label);
}

void mission_title_number_line_draw(void)
{
    Label label;
    char text[256];
    sprintf(text, NUMBER_LINE_FORMAT_TEXT, NUMBER_LINE_WORD_TEXT,
            mission_select.column.value + 1);
    label_init(&label, text, present_parameters.BackBufferWidth / 2,
               mission_title_number_y, LINE_ORDER, FONT_OTHER);
    label.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    label.alpha = fade_at(mission_title_steps, mission_title_number_fade_start,
                          mission_title_number_fade_steps);
    label_draw(&label);
}

// the name that takes FONT_OTHER even in Japanese
#define FONT_OTHER_NAME_TEXT_ID 0x8009c
// how far right of the middle a one-line Japanese name is, in pixels
#define NAME_SHIFT 10

void mission_title_name_line_draw(void)
{
    unsigned int id = mission_name_texts[saved_game.chapter];
    const char *text = text_for(id, language);
    // @hack redundant: the language test appears here and again below. font
    // could start as FONT_FULL_WIDTH
    int font = language != LANGUAGE_JAPANESE ? FONT_OTHER : FONT_FULL_WIDTH;
    int shift = NAME_SHIFT;
    if (language != LANGUAGE_JAPANESE || id == FONT_OTHER_NAME_TEXT_ID) {
        font = FONT_OTHER;
        shift = 0;
    } else {
        for (int i = 0; text[i]; i++) {
            if (text[i] == '\n') {
                shift = 0;
                break;
            }
        }
    }
    Label label;
    label_init(&label, text, present_parameters.BackBufferWidth / 2 + shift,
               mission_title_name_y, LINE_ORDER, font);
    label.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    label.alpha = fade_at(mission_title_steps, mission_title_name_fade_start,
                          mission_title_name_fade_steps);
    label_draw(&label);
}

#define LEAVE_TINT 0 // the screen tint that fades to black
#define STOPPED_TINT 2 // the screen tint that effects flash

void mission_end_start(MissionEndPhase *phase)
{
    phase->state = MISSION_END_SHOWING;
    phase->next = MISSION_END_SHOWING;
    phase->steps = 0;
    phase->leave_elapsed = 0;
    score_panel_settle();
    if (mission_play_outside_live_story()) {
        score_add_mission_bonuses();
    } else {
        score_scale_by_difficulty();
    }
    play_texts_close();
    message_windows_reset();
    screen_tint_stop(STOPPED_TINT);
}

void mission_end_step(MissionEndPhase *phase)
{
    phase->steps++;
    if (phase->next == phase->state) {
        if (phase->state != MISSION_END_SHOWING) {
            return;
        }
        if (!(pads[player_pads[0]].pressed & (PAD_A | PAD_X)) &&
            !(pads[player_pads[0]].pressed & PAD_START)) {
            return;
        }
        if (phase->steps < mission_end_ready_steps) {
            return;
        }
        phase->next = MISSION_END_DONE;
        phase->leave_elapsed = 0;
        screen_tint_start(LEAVE_TINT, SCREEN_TINT_BLACK, SCREEN_TINT_HELD, 0, 0,
                          0);
        screen_tint_fade_to(LEAVE_TINT, mission_end_leave_steps, 0xff);
        screen_tints_blend_mode = BLEND_MODE_ALPHA;
    } else {
        if (phase->leave_elapsed == mission_end_leave_steps) {
            phase->state = phase->next;
        } else {
            phase->leave_elapsed++;
        }
    }
}

#define BEST_MARK_IMAGE 0x7ed
#define BEST_MARK_ORDER 0x1cd

void mission_end_draw(MissionEndPhase *phase)
{
    if (phase->state == MISSION_END_DONE) {
        return;
    }
    mission_end_emblem_draw(phase);
    float alpha = fade_at(phase->steps, mission_end_score_fade_start,
                          mission_end_score_fade_steps);
    if (saved_game.play_mode == PLAY_MODE_CHAPTER_ROW) {
        return;
    }
#ifdef NGB_ARM64
    const ngb::KeptShape shape(ngb::KeptShape::middle);
#endif
    mission_end_score_draw(alpha);
    mission_end_score_heading_queue(alpha);
    if (saved_game.score > mission_best_score(saved_game.chapter)) {
        Sprite sprite;
        sprite_init(&sprite, BEST_MARK_IMAGE,
                    present_parameters.BackBufferWidth / 2,
                    mission_end_best_mark_y, BEST_MARK_ORDER);
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.scale_x = mission_end_best_mark_scale;
        sprite.scale_y = mission_end_best_mark_scale;
        sprite.alpha = alpha;
        sprite_queue(&sprite);
    }
}

#define EMBLEM_IMAGE 0x7dd
#define LETTERING_IMAGE 0x7de
#define GLOW_IMAGE 0x7df
#define END_MUSIC 60
#define END_MUSIC_RISE_FRAMES 20 // to its full volume
// the prompt to leave. it fades in from PROMPT_STEP to SETTLED_STEP, and its
// button blinks. each place is a top left corner, in pixels
#define PROMPT_TEXT_ID 0x60
#define PROMPT_BUTTON_X 542
#define PROMPT_BUTTON_Y 425
#define PROMPT_TEXT_X 565
#define PROMPT_TEXT_Y 427
#define PROMPT_WIDTH_MOST 90.0F
#define PROMPT_STEP 180
#define PROMPT_ORDER 0x1d2

void __stdcall mission_end_emblem_draw(const MissionEndPhase *phase)
{
    int middle_x = present_parameters.BackBufferWidth / 2;
    // nothing sets this mode, which would keep the emblem in the middle
    if (saved_game.play_mode == PLAY_MODE_CHAPTER_ROW) {
        emblem_y = present_parameters.BackBufferHeight / 2;
    }
    int step = phase->steps + emblem_start_step;
    switch (step) {
    case EMBLEM_HALFWAY_STEP:
        bank_sound_start(EMBLEM_HALFWAY_SOUND, SOUND_NO_UNIT);
        break;
    case EMBLEM_LANDS_STEP:
        bank_sound_start(EMBLEM_LANDS_SOUND, SOUND_NO_UNIT);
        music_stop();
        music_play(END_MUSIC);
        music_fade(100, 0, END_MUSIC_RISE_FRAMES);
        rumble_request_set(player_pads[0], EMBLEM_LANDS_RUMBLE,
                           RUMBLE_PRIORITY_HIGHEST, RUMBLE_NO_OWNER, 0);
        break;
    }
    float emblem_alpha;
    float emblem_scale;
    // @hack redundant: each level_clamp on t below repeats the bounds
    // already set by the step range
    if (step >= EMBLEM_IN_STEP && step < EMBLEM_LANDS_STEP) {
        float t = level_clamp((step - EMBLEM_IN_STEP) *
                              (1.0F / (EMBLEM_LANDS_STEP - EMBLEM_IN_STEP)));
        emblem_alpha = t * t;
        emblem_scale =
            (emblem_landed_scale - emblem_start_scale) * emblem_alpha +
            emblem_start_scale;
    } else if (step >= EMBLEM_LANDS_STEP && step < EMBLEM_GONE_STEP) {
        float t = level_clamp((step - EMBLEM_LANDS_STEP) *
                              (1.0F / (EMBLEM_GONE_STEP - EMBLEM_LANDS_STEP)));
        emblem_alpha = 1.0F - t * t;
        emblem_scale = (emblem_start_scale - emblem_landed_scale) * (t * t) +
                       emblem_landed_scale;
    } else {
        emblem_alpha = 0.0F;
        emblem_scale = 1.0F;
    }
    float afterimage_alpha =
        step >= EMBLEM_LANDS_STEP && step < SETTLED_STEP
            ? 1.0F - (step - EMBLEM_LANDS_STEP) *
                         (1.0F / (SETTLED_STEP - EMBLEM_LANDS_STEP))
            : 0.0F;
    float echoes_alpha;
    int spread;
    if (step >= EMBLEM_LANDS_STEP && step < EMBLEM_GONE_STEP) {
        float t = level_clamp((step - EMBLEM_LANDS_STEP) *
                              (1.0F / (EMBLEM_GONE_STEP - EMBLEM_LANDS_STEP)));
        echoes_alpha = (1.0F - t * t) * 0.5F;
        spread = float_to_int(t * t * ECHOES_SPREAD);
    } else {
        echoes_alpha = 0.0F;
        spread = 0;
    }
    float red_emblem_alpha = step >= EMBLEM_LANDS_STEP ? 0.2F : 0.0F;
    float lettering_alpha = step >= LETTERING_STEP ? 1.0F : 0.0F;
    float glow_alpha;
    if (step >= LETTERING_STEP && step < EMBLEM_LANDS_STEP) {
        glow_alpha = 1.0F - (step - LETTERING_STEP) *
                                (1.0F / (EMBLEM_LANDS_STEP - LETTERING_STEP));
    } else if (step >= EMBLEM_LANDS_STEP && step < SETTLED_STEP) {
        glow_alpha = 1.0F - (step - EMBLEM_LANDS_STEP) *
                                (1.0F / (SETTLED_STEP - EMBLEM_LANDS_STEP));
    } else if (step >= SETTLED_STEP) {
        glow_alpha = pulse(phase->steps, 0, GLOW_PULSE_PEAK, steps_per_second) *
                     (1.0F / 255.0F);
    } else {
        glow_alpha = 0.0F;
    }
    float burst_alpha;
    float burst_width;
    if (step >= BURST_STEP && step < BURST_STEP + BURST_STEPS + 1) {
        float t = (step - BURST_STEP) * (1.0F / BURST_STEPS);
        burst_width = t * 9.0F + 1.0F;
        burst_alpha = 1.0F - t;
    } else {
        burst_width = 0.01F;
        burst_alpha = 0.0F;
    }
    float red_lettering_alpha = step >= LETTERING_STEP ? 0.5F : 0.0F;
    float prompt_alpha;
    if (step < PROMPT_STEP) {
        prompt_alpha = 0.0F;
    } else if (step < SETTLED_STEP) {
        prompt_alpha =
            (step - PROMPT_STEP) * (1.0F / (SETTLED_STEP - PROMPT_STEP));
    } else {
        prompt_alpha = 1.0F;
    }
    float blink =
        pulse(phase->steps, 255, 0, steps_per_second) * (1.0F / 255.0F);
    Sprite sprite;
#ifdef NGB_ARM64
    ngb::KeptShape shape(ngb::KeptShape::right);
#endif
    sprite_init(&sprite, BUTTON_X_IMAGE, PROMPT_BUTTON_X, PROMPT_BUTTON_Y,
                PROMPT_ORDER);
    sprite.alpha = blink * prompt_alpha;
    sprite_queue(&sprite);
    Label label;
    label_init(&label, text_for(PROMPT_TEXT_ID, text_language), PROMPT_TEXT_X,
               PROMPT_TEXT_Y, PROMPT_ORDER, FONT_OTHER);
    Vector box;
    label_measure(&box, &label);
    if (box.z > PROMPT_WIDTH_MOST) {
        label.scale_x *= (PROMPT_WIDTH_MOST / box.z);
    }
    label.alpha = prompt_alpha;
    label_draw(&label);
#ifdef NGB_ARM64
    shape.about(ngb::KeptShape::middle);
#endif
    sprite_init(&sprite, EMBLEM_IMAGE, SCREEN_MIDDLE_X, emblem_y, EMBLEM_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.alpha = emblem_alpha;
    sprite.scale_x = sprite.scale_y = emblem_scale;
    sprite_queue(&sprite);
    sprite.alpha = afterimage_alpha;
    sprite.scale_x = sprite.scale_y = emblem_landed_scale;
    sprite_queue(&sprite);
    sprite.x = SCREEN_MIDDLE_X - spread;
    sprite.alpha = echoes_alpha;
    // @hack redundant: the landed scale stored again here and on the red
    // emblem. the glows also repeat sprite_init's scale of 1
    sprite.scale_x = sprite.scale_y = emblem_landed_scale;
    sprite_queue(&sprite);
    sprite.x = SCREEN_MIDDLE_X + spread;
    sprite_queue(&sprite);
    sprite.x = SCREEN_MIDDLE_X;
    sprite.alpha = red_emblem_alpha;
    sprite.color = 0xffff0000;
    sprite.scale_x = sprite.scale_y = emblem_landed_scale;
    sprite.order = RED_EMBLEM_ORDER;
    sprite.blend = QUAD_BLEND_ADD_ALPHA;
    sprite_queue(&sprite);
    sprite_init(&sprite, LETTERING_IMAGE, middle_x, emblem_y, EMBLEM_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.alpha = lettering_alpha;
    sprite_queue(&sprite);
    sprite_init(&sprite, GLOW_IMAGE, middle_x, emblem_y, GLOW_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.alpha = glow_alpha;
    sprite.scale_x = sprite.scale_y = 1.0F;
    sprite_queue(&sprite);
    sprite_init(&sprite, GLOW_IMAGE, middle_x, emblem_y, BURST_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.alpha = burst_alpha;
    sprite.scale_x = burst_width;
    sprite.scale_y = 1.0F;
    sprite_queue(&sprite);
    sprite_init(&sprite, GLOW_IMAGE, middle_x, emblem_y, RED_LETTERING_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.alpha = red_lettering_alpha;
    sprite.color = 0xffff0000;
    sprite.scale_x = sprite.scale_y = 1.0F;
    sprite.blend = QUAD_BLEND_ADD_ALPHA;
    sprite_queue(&sprite);
}

#define DIGIT_IMAGE 0x7e2 // the digit 0's. the others follow
#define DIGIT_SPACING 50.0F // at a scale of 1, in pixels

void __stdcall mission_end_score_draw(float alpha)
{
    unsigned short digits[NUMBER_DIGITS];
    // @bug arithmetic: scores above INT_MAX read as negative and display as 0.
    // at difficulty 4 the 2.5 multiplier can push scores above about 859
    // million past INT_MAX
    int score = saved_game.score;
    if (score < 0) {
        score = 0;
    } else if (score > SCORE_MOST) {
        score = SCORE_MOST;
    }
    // @hack type: spacing and x are short, count and half are unsigned short,
    // and the half calculation casts through int. all of these could use int
    unsigned short count = number_digits_split(digits, score, NUMBER_DIGITS);
    short spacing = mission_end_score_scale * DIGIT_SPACING +
                    mission_end_score_spacing_extra;
    unsigned short half = (int)(((count - 1) * 0.5F) * spacing);
    short x = present_parameters.BackBufferWidth / 2 - half;
    for (int i = 0; i < count; i++) {
        Sprite sprite;
        sprite_init(&sprite, DIGIT_IMAGE + digits[count - 1 - i],
                    i * spacing + x, mission_end_score_y, SCORE_ORDER);
        sprite.scale_x = mission_end_score_scale;
        sprite.scale_y = mission_end_score_scale;
        sprite.alpha = alpha;
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite_queue(&sprite);
    }
}

#define SCORE_HEADING_IMAGE 0x7ec

void __stdcall mission_end_score_heading_queue(float alpha)
{
    Sprite sprite;
    sprite_init(&sprite, SCORE_HEADING_IMAGE,
                present_parameters.BackBufferWidth / 2,
                mission_end_score_heading_y, SCORE_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.scale_x = mission_end_score_heading_scale;
    sprite.scale_y = mission_end_score_heading_scale;
    sprite.alpha = alpha;
    sprite_queue(&sprite);
}
