#include <limits.h>
#include "ai/members.h"
#include "character/info.h"
#include "character/state.h"
#include "game/difficulty.h"
#include "game/level.h"
#include "game/pads.h"
#include "game/play.h"
#include "game/saved_game.h"
#include "game/score.h"
#include "game/world.h"
#include "hud/score_panel.h"
#include "input/pad.h"
#include "map/map.h"
#include "map/play.h"
#include "save/saved_game.h"
#include "save/watched_totals.h"
#include "unit/unit.h"

void level_count_step(void);
unsigned char foe_level_ready_any(void);

static void level_end(unsigned char request)
{
    saved_game.level_state = request;
    level_request = LEVEL_REQUEST_NONE;
    if (level_current < LEVEL_NONE) {
        saved_game.level_states[level_current] = request;
        level_current = LEVEL_NONE;
    }
}

DifficultyScales difficulty_scales[DIFFICULTIES + 1] = {
#include "game/level/difficulty_scales.inc"
};

void level_step(void)
{
    if (play_hold == PLAY_TASKS_HELD || play_hold == PLAY_TASKS_3) {
        return;
    }
    if (play_menu_out == 1) {
        return;
    }
    unsigned int stats_buttons = action_buttons(PAD_ACTION_LEVEL_STATS);
    if (level_stats_shown == LEVEL_STATS_ASKED) {
        level_stats_shown = 1;
        score_panel_show();
    } else if (pads[player_pads[0]].pressed & stats_buttons) {
        level_stats_shown ^= 1;
        if (level_stats_shown) {
            score_panel_show();
        } else {
            score_panel_hide();
        }
    }
    switch (saved_game.level_state) {
    case LEVEL_STATE_NONE:
        if (!foe_level_ready_any()) {
            return;
        }
        if (level_request == LEVEL_REQUEST_START &&
            (level_current >= LEVEL_NONE ||
             saved_game.level_tries[level_current] <= 0)) {
            saved_game.level_steps = 0;
            saved_game.level_step_limit = level_step_limit;
            saved_game.level_defeats = 0;
            saved_game.level_streak_hits = 0;
            for (int i = 0; i < LEVEL_DEFEAT_KINDS; i++) {
                saved_game.level_defeat_kinds[i] = LEVEL_DEFEAT_KIND_FREE;
            }
            saved_game.level_state = LEVEL_STATE_STARTED;
            reaction_tally_bonus_total = 0;
            blow_tally_bonus_count = 0;
            unread_d69f58 = 0;
            defeats_at_level_start = saved_game.chapter_counts.defeats;
            level_step_limit = 0;
            level_request = LEVEL_REQUEST_NONE;
            if (level_current < LEVEL_NONE) {
                saved_game.level_states[level_current] = LEVEL_STATE_RUNNING;
                if (saved_game.level_tries[level_current] < UCHAR_MAX) {
                    saved_game.level_tries[level_current]++;
                }
            }
            watched_changed[WATCHED_LEVEL] = 1;
        } else if (level_request != LEVEL_REQUEST_NONE) {
            level_request = LEVEL_REQUEST_NONE;
            level_step_limit = 0;
            unread_d69f58 = 0;
            defeats_at_level_start = 0;
            level_start_data = 0;
            level_operand = 0;
        }
        break;
    case LEVEL_STATE_STARTED:
        saved_game.level_state = LEVEL_STATE_RUNNING;
        watched_changed[WATCHED_LEVEL] = 1;
        level_count_step();
        break;
    case LEVEL_STATE_RUNNING:
        level_count_step();
        break;
    case LEVEL_REQUEST_END:
    case LEVEL_REQUEST_END_COUNTED:
        saved_game.level_state = LEVEL_STATE_NONE;
        watched_changed[WATCHED_LEVEL] = 1;
        break;
    }
}

void level_count_step(void)
{
    // @hack spelling: both end cases could share level_end(level_request)
    if (level_request == LEVEL_REQUEST_END) {
        level_end(LEVEL_REQUEST_END);
    } else if (level_request == LEVEL_REQUEST_END_COUNTED) {
        level_end(LEVEL_REQUEST_END_COUNTED);
    } else if (units[0].family == UNIT_CHARACTER &&
               units[0].record < CHARACTERS &&
               // @hack spelling: explicit == true on enabled
               character_states[units[0].record].enabled == true &&
               player_control == 1) {
        saved_game.level_steps++;
    }
    saved_game.level_defeats =
        saved_game.chapter_counts.defeats - defeats_at_level_start;
    watched_changed[WATCHED_LEVEL] = 1;
    if (saved_game.streak_on) {
        saved_game.level_streak_hits = saved_game.combo_hits;
    }
}

// a level cannot start until an enemy AI sets level_ready
unsigned char foe_level_ready_any(void)
{
    int found = 0;
    for (int i = 0; i < UNITS; i++) {
        if (units[i].family == UNIT_CHARACTER) {
            CharacterInfo *info = &character_infos[units[i].record];
            if (info->in_use && info->side == SIDE_FOE) {
                found = decision_level_ready_of(i);
            }
        }
        if (found == 1) {
            break;
        }
    }
    return found;
}

void level_count_raise(void)
{
    if (level_current < LEVEL_NONE &&
        saved_game.level_counts[level_current] < UCHAR_MAX) {
        saved_game.level_counts[level_current]++;
    }
    if (level_request != LEVEL_REQUEST_END &&
        saved_game.level_state <= LEVEL_STATE_RUNNING) {
        level_request = LEVEL_REQUEST_END_COUNTED;
    }
}

float difficulty_hit_scale(void)
{
    // @hack spelling: load the scale before testing each difficulty
    float scale = 1.0F;
    int i = 0;
    unsigned char difficulty = difficulty_scales[i].difficulty;
    float row_scale = difficulty_scales[i].hit_scale;
    while (difficulty < DIFFICULTIES) {
        if (difficulty == saved_game.difficulty) {
            scale = row_scale;
            break;
        }
        i++;
        difficulty = difficulty_scales[i].difficulty;
        row_scale = difficulty_scales[i].hit_scale;
    }
    return scale;
}

float difficulty_hold_scale(void)
{
    // @hack spelling: load the scale before testing each difficulty
    float scale = 1.0F;
    int i = 0;
    unsigned char difficulty = difficulty_scales[i].difficulty;
    float row_scale = difficulty_scales[i].hold_scale;
    while (difficulty < DIFFICULTIES) {
        if (difficulty == saved_game.difficulty) {
            scale = row_scale;
            break;
        }
        i++;
        difficulty = difficulty_scales[i].difficulty;
        row_scale = difficulty_scales[i].hold_scale;
    }
    return scale;
}
