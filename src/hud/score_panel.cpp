// the score panel's slides in and out, and the counts into its two tallies

#include "game/mode_files.h"
#include "hud/hud.h"
#include "hud/score_panel.h"
#include "scene/scene.h"

#define COMBO_LEVEL_FADE_STEPS 20

ScorePanel score_panel;

unsigned short unread_8db730;

Tally reaction_tally;

unsigned short unread_8db744;

Tally blow_tally;

unsigned int blow_tally_scale;

void score_panel_show(void)
{
    if (hud_shown == 1 && movie_playing >= MOVIE_NONE &&
        scene_current == SCENE_NONE &&
        score_panel.state == SCORE_PANEL_HIDDEN) {
        score_panel_clear_showing_time_row();
        score_panel.request = SCORE_PANEL_SLIDING_IN;
        combo_level_timer.state = COMBO_LEVEL_FALL;
        combo_level = 1.0F;
        combo_level_timer.length = COMBO_LEVEL_FADE_STEPS;
        combo_level_timer.left = COMBO_LEVEL_FADE_STEPS;
    }
}

void score_panel_hide(void)
{
    if (hud_shown == 1 && movie_playing >= MOVIE_NONE &&
        scene_current == SCENE_NONE &&
        score_panel.state != SCORE_PANEL_HIDDEN &&
        score_panel.state != SCORE_PANEL_SLIDING_IN &&
        score_panel.state != SCORE_PANEL_SLIDING_OUT) {
        score_panel.request = SCORE_PANEL_SLIDING_OUT;
        combo_level_timer.state = COMBO_LEVEL_RISE;
        combo_level = 0.0F;
        combo_level_timer.length = COMBO_LEVEL_FADE_STEPS;
        combo_level_timer.left = COMBO_LEVEL_FADE_STEPS;
    }
}

void reaction_tally_count(void)
{
    unread_8db730 = 2;
    tally_count(&reaction_tally);
}

void blow_tally_count(unsigned int scale)
{
    unread_8db744 = 2;
    blow_tally_scale = scale;
    tally_count(&blow_tally);
}

void tally_count(Tally *tally)
{
    if (!tally->counting.running) {
        tally->counting.running = 1;
        tally->counting.steps = 0;
        tally->count = 1;
    } else if (tally->counting.steps < tally_counting_timeline.add_at) {
        tally->count++;
    } else {
        tally->pending++;
    }
}
