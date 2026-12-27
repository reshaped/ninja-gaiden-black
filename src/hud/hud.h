// the HUD over play: whether it shows, the levels it is drawn at, and the
// call that draws its parts
#ifndef HUD_HUD_H
#define HUD_HUD_H

// the most steps a screen waits for the image bank of its Japanese texts, which
// a key slot loads (ui/bank_slots.h)
#define KEY_WAIT_MOST 300
// the order at which the item-get screen and the title card draw the last
// frame over the screen (screen_fill_queue, screen/screen.h)
#define LAST_FRAME_ORDER 0x1ea
// the bank sound the title card and the item-get screen open with. a run of
// item_get_start_script opens without it
#define SCREEN_OPEN_SOUND 0x6e
// the steps in which hud_level rises once a screen over play is gone
#define HUD_RISE_STEPS 10

// FadeTimer.state. each timer moves its level only in its own two states
enum FadeTimerState {
    FADE_TIMER_REST,
    HUD_LEVEL_RISE,
    HUD_LEVEL_FALL,
    COMBO_LEVEL_RISE,
    COMBO_LEVEL_FALL
};

// a rise of hud_level or combo_level from 0 to 1, or a fall from 1 to 0
struct FadeTimer {
    unsigned short length; // in 60ths of a second, each a step
    unsigned short left; // counts down from length
    unsigned short state; // a FadeTimerState
};

// 1 to draw the HUD. any other value hides it. a screen over play clears it,
// and a script may set any value
extern int hud_shown;

#ifdef __cplusplus
extern "C" {
#endif
// the HUD's alpha, 0 to 1. every part scales its own by it, except the combo
// counters' glows and the loading mark
extern float hud_level;
// the combo counters' alpha, 0 to 1. score_panel_show lowers it to 0, and
// score_panel_hide raises it to 1
extern float combo_level;
extern struct FadeTimer hud_level_timer;
extern struct FadeTimer combo_level_timer;
#ifdef __cplusplus
}
#endif

// reset the HUD for the start of play. it is shown at full level, and its life
// meter is full at saved_game's player_health_max_total. the end question and
// the loading mark are reset too, but not the title card. it returns 1
int hud_reset(void);
// advance both levels by a step, and draw the HUD. call it at each step of
// play, paused or not. while hud_shown is not 1, a movie plays or a scene runs,
// it draws the loading mark alone and returns 0. else it returns 1.
//
// it also runs score_panel_track, which can add to the score. in the step that
// makes the player's unit, it resets the life meter, the air gauge and the air
// icon. the caller runs the parts' own steps, such as combo_counters_step,
// while the world isn't paused
int hud_step_draw(void);
// start hud_level from 0 to 1, or from 1 to 0, over length 60ths of a second
void hud_level_rise(unsigned short length);
void hud_level_fall(unsigned short length);

#ifdef __cplusplus
// set hud_level to level, and stop its rise or its fall
inline void hud_level_rest(float level)
{
    hud_level_timer.state = FADE_TIMER_REST;
    hud_level = level;
    hud_level_timer.length = 0;
    hud_level_timer.left = 0;
}
#endif

#endif
