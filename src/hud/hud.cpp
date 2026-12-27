// the HUD as a whole: its reset, its levels, and the call that draws its parts.
// the globals of most of its parts are defined here

#include <stdlib.h>
#include "character/info.h"
#include "game/frame.h"
#include "game/mode_files.h"
#include "game/world.h"
#include "hud/air_gauge.h"
#include "hud/combo.h"
#include "hud/corner_icons.h"
#include "hud/hud.h"
#include "hud/item_display.h"
#include "hud/item_get.h"
#include "hud/life_meter.h"
#include "hud/score_panel.h"
#include "hud/unit_bars.h"
#include "menu/end_prompt.h"
#include "save/saved_game.h"
#include "scene/scene.h"
#include "text/font.h"
#include "ui/loading_mark.h"
#include "unit/unit.h"
#include "hud/hud/values.inc"

// stop the timer without changing its fade level
static inline void fade_timer_end(FadeTimer *timer)
{
    timer->left = 0;
    timer->length = 0;
    timer->state = FADE_TIMER_REST;
}

static inline void fade_level_reset(FadeTimer *timer, float *level)
{
    timer->left = 0;
    timer->length = 0;
    *level = 1.0F;
    timer->state = FADE_TIMER_REST;
}

int life_trail_state = LIFE_TRAIL_STATE_INITIAL;

struct MeterSegment meter_segments[METER_SEGMENTS];

int loading_mark_slide;

int meter_flame_draws[METER_SEGMENTS];

int item_get_image;

const char *item_get_name;

int item_get_font;

unsigned short item_get_timer;

float item_get_level;

unsigned short item_get_id;

struct HudFader air_icon;

struct UnitBar unit_bars[UNIT_BARS];

struct AirGauge air_gauge;

unsigned short item_get_state;

unsigned short item_get_steps;

int life_meter_restart = 0;

int unread_bcdf74 = 0;

unsigned char life_meter_layout = 0;

int life_meter_max = 0;

int life_meter_length = 0;

int life_trail_left = 0;

int life_missing = 0;

int life_missing_shown = 0;

unsigned int life_trail_delay = 0;

int life_trail_total = 0;

int life_bar_pulse_steps = 0;

int unread_bcdfa4 = 0;

int loading_mark_steps = 0;

unsigned short unread_d6af1a;

unsigned short unread_d6af1c;

int combo_current;

struct ComboCounter combo_counters[COMBO_COUNTERS];

int hud_reset(void)
{
    hud_shown = 1;
    fade_level_reset(&hud_level_timer, &hud_level);
    fade_level_reset(&combo_level_timer, &combo_level);
    unread_d6af1a = 0;
    unread_d6af1c = 0;
    life_meter_restart = 0;
    unread_bcdf74 = 0;
    life_bar_pulse_steps = 0;
    unread_bcdfa4 = 0;
    life_meter_layout = LIFE_METER_PLAY;
    for (int i = 0; i < METER_SEGMENTS; i++) {
        meter_flame_draws[i] = rand();
    }
    life_meter_max = saved_game.player_health_max_total;
    life_meter_length = saved_game.player_health_max_total;
    life_trail_state = LIFE_TRAIL_IDLE;
    life_trail_left = 0;
    life_missing = 0;
    life_missing_shown = 0;
    life_trail_total = 0;
    life_trail_delay = 0;
    for (int i = 0; i < UNIT_BARS; i++) {
        unit_bar_clear(&unit_bars[i]);
    }
    combo_current = 0;
    ComboCounter *counter = combo_counters;
    for (int i = 0; i < COMBO_COUNTERS; i++, counter++) {
        combo_counter_reset(counter);
    }
    score_panel_clear();
    MeterSegment *segment = meter_segments;
    for (int i = 0; i < METER_SEGMENTS; i++, segment++) {
        segment->steps_left = 0;
        segment->random = rand();
        segment->state = METER_SEGMENT_FULL;
    }
    air_gauge_reset();
    air_icon_reset();
    item_display_reset();
    item_get_font = FONT_OTHER;
    item_get_name = 0;
    item_get_image = -1;
    item_get_id = 0;
    item_get_timer = 0;
    item_get_steps = 0;
    item_get_state = ITEM_GET_OFF;
    item_get_level = 0.0F;
    corner_icons_reset();
    end_question.asked_steps = 0;
    end_question.turned_steps = 0;
    end_question.left = 0;
    end_question.state = QUESTION_NONE;
    end_question.choice = 0;
    loading_mark_steps = 0;
    loading_mark_slide = 0;
    loading_mark_state = LOADING_MARK_OFF;
    end_question.changed = 1;
    return 1;
}

void hud_levels_step(void)
{
    FadeTimer *timer = &hud_level_timer;
    switch (timer->state) {
    case HUD_LEVEL_RISE: {
        float scale = 1.0F / (float)SIXTIETHS_IN_STEPS(timer->length);
        hud_level = 1.0F - scale * (float)timer->left;
        break;
    }
    case HUD_LEVEL_FALL: {
        float scale = 1.0F / (float)SIXTIETHS_IN_STEPS(timer->length);
        hud_level = scale * (float)timer->left;
        break;
    }
    }
    if (timer->left <= 0) {
        fade_timer_end(timer);
    }
    if (timer->left > 0) {
        timer->left--;
    }
    // @hack type: read length and left as signed shorts and check left after
    // decrementing
    switch (combo_level_timer.state) {
    case COMBO_LEVEL_RISE: {
        float scale =
            1.0F / (float)SIXTIETHS_IN_STEPS((short)combo_level_timer.length);
        combo_level = 1.0F - scale * (float)(short)combo_level_timer.left;
        break;
    }
    case COMBO_LEVEL_FALL: {
        float scale =
            1.0F / (float)SIXTIETHS_IN_STEPS((short)combo_level_timer.length);
        combo_level = scale * (float)(short)combo_level_timer.left;
        break;
    }
    }
    if ((short)combo_level_timer.left >= 0) {
        combo_level_timer.left--;
        if ((short)combo_level_timer.left < 0) {
            fade_timer_end(&combo_level_timer);
        }
    }
}

// the player's slot whose item the life meter marks
#define MARKED_SLOT 2

int hud_step_draw(void)
{
    hud_levels_step();
    if (units[0].fresh) {
        life_meter_reset();
        air_gauge_start();
        air_icon_start();
    }
    score_panel_track();
    loading_mark_draw();
    if (hud_shown != 1) {
        return 0;
    }
    if (movie_playing < MOVIE_NONE) {
        return 0;
    }
    if (scene_current != SCENE_NONE) {
        return 0;
    }
    life_meter_draw(character_infos[0].slot_items[MARKED_SLOT],
                    character_infos[0].health_total,
                    character_infos[0].health_max_total,
                    character_infos[0].points, character_infos[0].points_max);
    air_gauge_draw();
    air_icon_draw();
    unit_bars_draw();
    combo_counters_draw();
    combo_milestones_draw();
    score_panel_draw();
    item_display_draw();
    return 1;
}

void hud_level_rise(unsigned short length)
{
    hud_level_timer.state = HUD_LEVEL_RISE;
    hud_level = 0.0F;
    hud_level_timer.length = length;
    hud_level_timer.left = length;
}

void hud_level_fall(unsigned short length)
{
    hud_level_timer.state = HUD_LEVEL_FALL;
    hud_level = 1.0F;
    hud_level_timer.length = length;
    hud_level_timer.left = length;
}
