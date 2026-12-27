// the score panel's resets, the states the level asks of it, and the step that
// moves it through them and advances its two tallies

#include <math.h>
#include "contact/mark.h"
#include "game/level.h"
#include "game/score.h"
#include "hud/hud.h"
#include "hud/score_panel.h"
#include "map/map.h"
#include "math/float.h"
#include "math/float_word.h"
#include "save/saved_game.h"

struct TallyTimeline tally_counting_timeline = {
#include "hud/score_panel_step/tally_counting_timeline.inc"
};

struct TallyTimeline tally_scoring_timeline = {
#include "hud/score_panel_step/tally_scoring_timeline.inc"
};

// stop tally's phases and drop its pending counts. its score stays
inline void tally_stop(Tally *tally)
{
    tally->counting.running = 0;
    tally->counting.steps = 0;
    tally->scoring.running = 0;
    tally->scoring.steps = 0;
    tally->pending = 0;
}

void score_panel_clear(void)
{
    // @hack spelling: each reset keeps its own order of stores. it differs from
    // the layout of ScorePanel
    score_panel.queued = 0;
    score_panel.x = 0;
    score_panel.request = SCORE_PANEL_HIDDEN;
    score_panel.state = SCORE_PANEL_HIDDEN;
    score_panel.time_row_request = 0;
    score_panel.time_row_state = 0;
    score_panel.unk_6 = 0;
    score_panel.steps_left = 0;
    score_panel.time_row_steps_left = 0;
    score_panel.progress = 0.0F;
    score_panel.level = 0.0F;
    score_panel.count_fade[SCORE_ROW_TOTAL] =
        score_panel.count_fade[SCORE_ROW_STREAK] =
            score_panel.count_fade[SCORE_ROW_DEFEATS] =
                score_panel.count_fade[SCORE_ROW_TIME] = 0.0F;
    score_panel.row_fade[SCORE_ROW_TOTAL] =
        score_panel.row_fade[SCORE_ROW_STREAK] =
            score_panel.row_fade[SCORE_ROW_DEFEATS] =
                score_panel.row_fade[SCORE_ROW_TIME] = 0.0F;
    score_panel.amounts[SCORE_ROW_TOTAL] =
        score_panel.amounts[SCORE_ROW_STREAK] =
            score_panel.amounts[SCORE_ROW_DEFEATS] =
                score_panel.amounts[SCORE_ROW_TIME] = 0;
    unread_8db730 = 0;
    unread_8db744 = 0;
    blow_tally_scale = 0;
    tally_stop(&reaction_tally);
    tally_stop(&blow_tally);
}

void score_panel_clear_showing_time_row(void)
{
    score_panel.queued = 0;
    score_panel.x = 0;
    score_panel.request = SCORE_PANEL_HIDDEN;
    score_panel.state = SCORE_PANEL_HIDDEN;
    score_panel.unk_6 = 0;
    score_panel.steps_left = 0;
    score_panel.time_row_steps_left = 0;
    score_panel.progress = 0.0F;
    score_panel.level = 0.0F;
    score_panel.count_fade[SCORE_ROW_TOTAL] =
        score_panel.count_fade[SCORE_ROW_STREAK] =
            score_panel.count_fade[SCORE_ROW_DEFEATS] =
                score_panel.count_fade[SCORE_ROW_TIME] = 0.0F;
    score_panel.row_fade[SCORE_ROW_TOTAL] =
        score_panel.row_fade[SCORE_ROW_STREAK] =
            score_panel.row_fade[SCORE_ROW_DEFEATS] =
                score_panel.row_fade[SCORE_ROW_TIME] = 0.0F;
    score_panel.amounts[SCORE_ROW_TOTAL] =
        score_panel.amounts[SCORE_ROW_STREAK] =
            score_panel.amounts[SCORE_ROW_DEFEATS] =
                score_panel.amounts[SCORE_ROW_TIME] = 0;
    unread_8db730 = 0;
    unread_8db744 = 0;
    blow_tally_scale = 0;
    tally_stop(&reaction_tally);
    tally_stop(&blow_tally);
    score_panel.time_row_state = SCORE_PANEL_AT_REST;
}

void score_panel_rest(void)
{
    score_panel.queued = 0;
    score_panel.request = SCORE_PANEL_HIDDEN;
    score_panel.state = SCORE_PANEL_AT_REST;
    score_panel.x = 0;
    score_panel.unk_6 = 0;
    score_panel.steps_left = 0;
    score_panel.time_row_steps_left = 0;
    score_panel.progress = 0.0F;
    score_panel.level = 1.0F;
    score_panel.count_fade[SCORE_ROW_TOTAL] = 1.0F;
    score_panel.row_fade[SCORE_ROW_TOTAL] = 1.0F;
    score_panel.count_fade[SCORE_ROW_STREAK] =
        score_panel.count_fade[SCORE_ROW_DEFEATS] =
            score_panel.count_fade[SCORE_ROW_TIME] = 0.0F;
    score_panel.row_fade[SCORE_ROW_STREAK] =
        score_panel.row_fade[SCORE_ROW_DEFEATS] =
            score_panel.row_fade[SCORE_ROW_TIME] = 0.0F;
    score_panel.amounts[SCORE_ROW_TOTAL] =
        score_panel.amounts[SCORE_ROW_STREAK] =
            score_panel.amounts[SCORE_ROW_DEFEATS] =
                score_panel.amounts[SCORE_ROW_TIME] = 0;
    tally_stop(&reaction_tally);
    tally_stop(&blow_tally);
}

// the fade past which the streak's row counts as shown
#define ROW_SHOWN_FADE 0.1F

void score_panel_track(void)
{
    if (score_panel.state == SCORE_PANEL_HIDDEN ||
        score_panel.state == SCORE_PANEL_SLIDING_OUT) {
        switch (saved_game.level_state) {
        case LEVEL_REQUEST_END:
            score_panel.amounts[SCORE_ROW_TIME] = 0;
            score_panel.amounts[SCORE_ROW_DEFEATS] =
                tally_defeats_bonus(saved_game.level_defeats);
            score_panel.amounts[SCORE_ROW_STREAK] =
                streak_bonus_take(saved_game.level_streak_hits);
            tally_settle(&reaction_tally, REACTION_TALLY_SCALE);
            score_panel.reaction_score = reaction_tally.score;
            tally_settle(&blow_tally, blow_tally_scale);
            break;
        case LEVEL_REQUEST_END_COUNTED:
            score_panel.amounts[SCORE_ROW_TIME] = tally_time_bonus();
            score_panel.amounts[SCORE_ROW_DEFEATS] =
                FLOAT_WORD(tally_defeats_bonus(saved_game.level_defeats) *
                           tally_bonus_scale());
            score_panel.amounts[SCORE_ROW_STREAK] =
                streak_bonus_take(saved_game.level_streak_hits);
            tally_settle(&reaction_tally, REACTION_TALLY_SCALE);
            score_panel.reaction_score = reaction_tally.score;
            tally_settle(&blow_tally, blow_tally_scale);
            break;
        default:
            goto streak;
        }
        score_add(score_panel.amounts[SCORE_ROW_TIME]);
        score_add(score_panel.amounts[SCORE_ROW_STREAK]);
        score_add(score_panel.amounts[SCORE_ROW_DEFEATS]);
        score_add(score_panel.reaction_score);
        score_add(blow_tally.score);
        score_panel.amounts[SCORE_ROW_DEFEATS] = 0;
        score_panel.amounts[SCORE_ROW_STREAK] = 0;
        score_panel.amounts[SCORE_ROW_TIME] = 0;
        score_panel.reaction_score = 0;
        score_panel.unk_28 = 0;
        return;
    streak:
        if (saved_game.streak_on_before[0] == 1 && saved_game.streak_on == 0 &&
            saved_game.combo_hits > 0) {
            score_add(streak_bonus_take(saved_game.level_streak_hits));
            score_panel.amounts[SCORE_ROW_STREAK] = 0;
        }
    }
    if (score_panel.state == SCORE_PANEL_HIDDEN) {
        return;
    }
    // streaks below two hits earn no bonus and skip the count
    if (saved_game.streak_on_before[0] == 1 && saved_game.streak_on == 0 &&
        saved_game.combo_hits > 1 &&
        score_panel.request != SCORE_PANEL_COUNTING &&
        score_panel.request != SCORE_PANEL_COUNTING_TIMED) {
        if ((score_panel.state == SCORE_PANEL_ROWS_IN ||
             score_panel.state == SCORE_PANEL_AT_REST) &&
            score_panel.row_fade[SCORE_ROW_STREAK] > ROW_SHOWN_FADE) {
            score_panel.request = SCORE_PANEL_COUNTING_STREAK;
        } else if (score_panel.state != SCORE_PANEL_COUNTING &&
                   score_panel.state != SCORE_PANEL_COUNTING_TIMED) {
            score_add(streak_bonus_take(saved_game.level_streak_hits));
            score_panel.amounts[SCORE_ROW_STREAK] = 0;
        }
    }
    switch (saved_game.level_state) {
    case LEVEL_STATE_STARTED:
        score_panel.foe_seen = foe_next_is_seen();
        if (score_panel.foe_seen == 1) {
            switch (score_panel.state) {
            case SCORE_PANEL_COUNTING_STREAK:
            case SCORE_PANEL_COUNTING_TIMED:
            case SCORE_PANEL_COUNTING:
                if (score_panel.queued) {
                    score_panel_flush();
                }
                score_panel.queued = SCORE_PANEL_ROWS_IN;
                break;
            case SCORE_PANEL_AT_REST:
                score_panel.request = SCORE_PANEL_ROWS_IN;
                break;
            case SCORE_PANEL_ROWS_IN:
                if (score_panel.queued) {
                    score_panel_flush();
                }
                break;
            }
        }
        break;
    case LEVEL_STATE_RUNNING:
        if (!score_panel.foe_seen) {
            score_panel.foe_seen = foe_next_is_seen();
            if (score_panel.foe_seen == 1) {
                switch (score_panel.state) {
                case SCORE_PANEL_COUNTING_STREAK:
                case SCORE_PANEL_COUNTING_TIMED:
                case SCORE_PANEL_COUNTING:
                    if (score_panel.queued) {
                        score_panel_flush();
                    }
                    score_panel.queued = SCORE_PANEL_ROWS_IN;
                    break;
                case SCORE_PANEL_AT_REST:
                    score_panel.request = SCORE_PANEL_ROWS_IN;
                    break;
                case SCORE_PANEL_ROWS_IN:
                    if (score_panel.queued) {
                        score_panel_flush();
                    }
                    break;
                }
            }
        }
        break;
    case LEVEL_REQUEST_END:
        switch (score_panel.state) {
        case SCORE_PANEL_COUNTING_STREAK:
            score_add(score_panel.amounts[SCORE_ROW_STREAK]);
            score_panel.amounts[SCORE_ROW_STREAK] = 0;
            score_panel.request = SCORE_PANEL_COUNTING;
            score_panel.steps_left = 0;
            break;
        case SCORE_PANEL_SLIDING_IN:
        case SCORE_PANEL_ROWS_IN:
            if (score_panel.queued) {
                score_panel_flush();
            }
            score_panel.queued = SCORE_PANEL_COUNTING;
            break;
        case SCORE_PANEL_AT_REST:
            score_panel.request = SCORE_PANEL_COUNTING;
            break;
        case SCORE_PANEL_COUNTING_TIMED:
        case SCORE_PANEL_COUNTING:
            if (score_panel.queued == SCORE_PANEL_ROWS_IN) {
                score_panel.queued = 0;
            }
            break;
        }
        break;
    case LEVEL_REQUEST_END_COUNTED:
        switch (score_panel.state) {
        case SCORE_PANEL_COUNTING_STREAK:
            score_add(score_panel.amounts[SCORE_ROW_STREAK]);
            score_panel.amounts[SCORE_ROW_STREAK] = 0;
            score_panel.request = SCORE_PANEL_COUNTING_TIMED;
            score_panel.steps_left = 0;
            break;
        case SCORE_PANEL_SLIDING_IN:
        case SCORE_PANEL_ROWS_IN:
            if (score_panel.queued) {
                score_panel_flush();
            }
            score_panel.queued = SCORE_PANEL_COUNTING_TIMED;
            break;
        case SCORE_PANEL_AT_REST:
            score_panel.request = SCORE_PANEL_COUNTING_TIMED;
            break;
        case SCORE_PANEL_COUNTING_TIMED:
        case SCORE_PANEL_COUNTING:
            if (score_panel.queued == SCORE_PANEL_ROWS_IN) {
                score_panel.queued = 0;
            }
            break;
        }
        break;
    }
}

void tally_step(Tally *tally, unsigned int scale)
{
    if (tally->counting.running == 1) {
        tally->counting.steps++;
        if (tally->counting.steps == tally_counting_timeline.add_at) {
            score_add(tally->count * scale);
        }
        if (tally->counting.steps == TALLY_COUNTING_STEPS) {
            tally->counting.running = 0;
            if (tally->pending > 0) {
                tally_count(tally);
                tally->pending--;
            }
        }
    }
    if (tally->scoring.running == 1) {
        tally->scoring.steps++;
        if (tally->scoring.steps == TALLY_SCORING_STEPS) {
            tally->scoring.running = 0;
            tally->score = 0;
        }
    }
}

void score_panel_step(void)
{
    if (!hud_shown) {
        return;
    }
    switch (score_panel.request) {
    case SCORE_PANEL_SLIDING_IN:
        score_panel.request = SCORE_PANEL_HIDDEN;
        score_panel.state = SCORE_PANEL_SLIDING_IN;
        score_panel.steps_left = SCORE_FADE_STEPS;
        score_panel.x = -SCORE_SLIDE_DISTANCE;
        break;
    case SCORE_PANEL_ROWS_IN:
        score_panel.request = SCORE_PANEL_HIDDEN;
        score_panel.state = SCORE_PANEL_ROWS_IN;
        score_panel.steps_left = SCORE_FADE_STEPS;
        unread_8db730 = 0;
        unread_8db744 = 0;
        break;
    case SCORE_PANEL_AT_REST:
        score_panel.request = SCORE_PANEL_HIDDEN;
        score_panel.state = SCORE_PANEL_AT_REST;
        break;
    case SCORE_PANEL_COUNTING_STREAK:
        score_panel.request = SCORE_PANEL_HIDDEN;
        score_panel.state = SCORE_PANEL_COUNTING_STREAK;
        score_panel.steps_left = SCORE_STREAK_STEPS;
        score_panel.amounts[SCORE_ROW_STREAK] =
            streak_bonus_take(saved_game.level_streak_hits);
        break;
    case SCORE_PANEL_COUNTING:
        score_panel.request = SCORE_PANEL_HIDDEN;
        score_panel.state = SCORE_PANEL_COUNTING;
        score_panel.steps_left = SCORE_COUNTING_STEPS;
        score_panel.amounts[SCORE_ROW_TIME] = 0;
        score_panel.amounts[SCORE_ROW_DEFEATS] =
            tally_defeats_bonus(saved_game.level_defeats);
        score_panel.amounts[SCORE_ROW_STREAK] =
            streak_bonus_take(saved_game.level_streak_hits);
        tally_score(&reaction_tally);
        score_panel.reaction_score = reaction_tally.score;
        break;
    case SCORE_PANEL_COUNTING_TIMED:
        score_panel.request = SCORE_PANEL_HIDDEN;
        score_panel.state = SCORE_PANEL_COUNTING_TIMED;
        score_panel.steps_left = SCORE_COUNTING_STEPS;
        score_panel.amounts[SCORE_ROW_TIME] = tally_time_bonus();
        score_panel.amounts[SCORE_ROW_DEFEATS] =
            FLOAT_WORD(tally_defeats_bonus(saved_game.level_defeats) *
                       tally_bonus_scale());
        score_panel.amounts[SCORE_ROW_STREAK] =
            streak_bonus_take(saved_game.level_streak_hits);
        tally_score(&reaction_tally);
        score_panel.reaction_score = reaction_tally.score;
        break;
    case SCORE_PANEL_SLIDING_OUT:
        score_panel.request = SCORE_PANEL_HIDDEN;
        score_panel.state = SCORE_PANEL_SLIDING_OUT;
        score_panel.steps_left = SCORE_FADE_STEPS;
        score_add(score_panel.amounts[SCORE_ROW_STREAK]);
        score_add(score_panel.amounts[SCORE_ROW_DEFEATS]);
        score_add(score_panel.amounts[SCORE_ROW_TIME]);
        score_add(score_panel.reaction_score);
        score_panel.amounts[SCORE_ROW_DEFEATS] = 0;
        score_panel.amounts[SCORE_ROW_STREAK] = 0;
        score_panel.amounts[SCORE_ROW_TIME] = 0;
        score_panel.reaction_score = 0;
        if (score_panel.queued) {
            score_panel_flush();
        }
        break;
    }
    switch (score_panel.state) {
    case SCORE_PANEL_SLIDING_IN:
        score_panel.progress = (SCORE_FADE_STEPS - score_panel.steps_left) *
                               (1.0F / SCORE_FADE_STEPS);
        score_panel.level = score_panel.progress;
        score_panel.count_fade[SCORE_ROW_TOTAL] = score_panel.progress;
        score_panel.progress = sqrtf(score_panel.progress);
        score_panel.x =
            -float_to_int((1.0F - score_panel.progress) * SCORE_SLIDE_DISTANCE);
        if (saved_game.level_state != LEVEL_STATE_NONE) {
            score_panel.count_fade[SCORE_ROW_DEFEATS] = score_panel.progress;
            score_panel.count_fade[SCORE_ROW_STREAK] = score_panel.progress;
            score_panel.row_fade[SCORE_ROW_DEFEATS] = score_panel.progress;
            score_panel.row_fade[SCORE_ROW_STREAK] = score_panel.progress;
            if (score_panel.time_row_state != 0) {
                if (score_panel.time_row_state == SCORE_PANEL_AT_REST) {
                    score_panel.count_fade[SCORE_ROW_TIME] =
                        score_panel.progress;
                    score_panel.row_fade[SCORE_ROW_TIME] = score_panel.progress;
                }
            } else if (score_panel.amounts[SCORE_ROW_TIME] > 0 ||
                       saved_game.online_map < MAP_NONE) {
                score_panel.count_fade[SCORE_ROW_TIME] = score_panel.progress;
                score_panel.row_fade[SCORE_ROW_TIME] = score_panel.progress;
            }
        }
        break;
    case SCORE_PANEL_ROWS_IN:
        score_panel.progress = (SCORE_FADE_STEPS - score_panel.steps_left) *
                               (1.0F / SCORE_FADE_STEPS);
        score_panel.count_fade[SCORE_ROW_DEFEATS] = score_panel.progress;
        score_panel.count_fade[SCORE_ROW_STREAK] = score_panel.progress;
        score_panel.row_fade[SCORE_ROW_DEFEATS] = score_panel.progress;
        score_panel.row_fade[SCORE_ROW_STREAK] = score_panel.progress;
        if (score_panel.time_row_state != 0) {
            if (score_panel.time_row_state == SCORE_PANEL_AT_REST) {
                score_panel.count_fade[SCORE_ROW_TIME] = score_panel.progress;
                score_panel.row_fade[SCORE_ROW_TIME] = score_panel.progress;
            }
        } else if (saved_game.online_map < MAP_NONE) {
            score_panel.count_fade[SCORE_ROW_TIME] = score_panel.progress;
            score_panel.row_fade[SCORE_ROW_TIME] = score_panel.progress;
        }
        break;
    case SCORE_PANEL_AT_REST:
        if (saved_game.tournament > 2 && score_panel.foe_seen &&
            saved_game.level_state == LEVEL_STATE_RUNNING) {
            for (int row = SCORE_ROW_STREAK; row < SCORE_ROWS; row++) {
                score_panel.count_fade[row] = 1.0F;
                score_panel.row_fade[row] = 1.0F;
            }
        }
        break;
    case SCORE_PANEL_COUNTING_STREAK: {
        float t = (SCORE_STREAK_STEPS - score_panel.steps_left) *
                  (1.0F / SCORE_STREAK_STEPS);
        score_panel.progress = t * t;
        // @bug logic: the streak's amount is paid and cleared at
        // SCORE_STREAK_ADD_AT, 5 steps before score_panel_draw lands it. over
        // those steps it rises as a 0, and the total's glow is 5 steps late
        if (SCORE_STREAK_STEPS - score_panel.steps_left ==
            SCORE_STREAK_ADD_AT) {
            score_add(score_panel.amounts[SCORE_ROW_STREAK]);
            score_panel.amounts[SCORE_ROW_STREAK] = 0;
        }
        break;
    }
    case SCORE_PANEL_COUNTING_TIMED:
    case SCORE_PANEL_COUNTING: {
        float t = (SCORE_COUNTING_STEPS - score_panel.steps_left) *
                  (1.0F / SCORE_COUNTING_STEPS);
        score_panel.progress = t * t;
        if (SCORE_COUNTING_STEPS - score_panel.steps_left ==
            SCORE_STREAK_ADD_AT) {
            score_add(score_panel.amounts[SCORE_ROW_STREAK]);
            score_panel.amounts[SCORE_ROW_STREAK] = 0;
        }
        if (SCORE_COUNTING_STEPS - score_panel.steps_left ==
            SCORE_DEFEATS_ADD_AT) {
            score_add(score_panel.amounts[SCORE_ROW_DEFEATS]);
            score_panel.amounts[SCORE_ROW_DEFEATS] = 0;
        }
        if (SCORE_COUNTING_STEPS - score_panel.steps_left ==
            SCORE_TIME_ADD_AT) {
            score_add(score_panel.amounts[SCORE_ROW_TIME]);
            score_panel.amounts[SCORE_ROW_TIME] = 0;
        }
        if (SCORE_COUNTING_STEPS - score_panel.steps_left ==
            tally_scoring_timeline.add_at) {
            score_add(score_panel.reaction_score);
            score_panel.reaction_score = 0;
        }
        break;
    }
    case SCORE_PANEL_SLIDING_OUT: {
        float t = (SCORE_FADE_STEPS - score_panel.steps_left) *
                  (1.0F / SCORE_FADE_STEPS);
        float level = 1.0F - t;
        score_panel.progress = t * t;
        score_panel.level = level;
        score_panel.count_fade[SCORE_ROW_TOTAL] = level;
        score_panel.x =
            -float_to_int(score_panel.progress * SCORE_SLIDE_DISTANCE);
        if (saved_game.level_state != LEVEL_STATE_NONE) {
            float rows_level = 1.0F - score_panel.progress;
            score_panel.count_fade[SCORE_ROW_DEFEATS] = rows_level;
            score_panel.count_fade[SCORE_ROW_STREAK] = rows_level;
            score_panel.row_fade[SCORE_ROW_DEFEATS] = rows_level;
            score_panel.row_fade[SCORE_ROW_STREAK] = rows_level;
            if (score_panel.time_row_state != 0) {
                if (score_panel.time_row_state == SCORE_PANEL_AT_REST) {
                    score_panel.count_fade[SCORE_ROW_TIME] = rows_level;
                    score_panel.row_fade[SCORE_ROW_TIME] = rows_level;
                }
            } else if (score_panel.amounts[SCORE_ROW_TIME] > 0 ||
                       saved_game.online_map < MAP_NONE) {
                score_panel.count_fade[SCORE_ROW_TIME] = rows_level;
                score_panel.row_fade[SCORE_ROW_TIME] = rows_level;
            }
        }
        break;
    }
    }
    if (score_panel.state != SCORE_PANEL_HIDDEN) {
        if (score_panel.steps_left) {
            score_panel.steps_left--;
        } else {
            switch (score_panel.state) {
            case SCORE_PANEL_SLIDING_IN:
            case SCORE_PANEL_ROWS_IN:
            case SCORE_PANEL_COUNTING_STREAK:
                score_panel.request = SCORE_PANEL_AT_REST;
                score_panel.steps_left = 0;
                if (score_panel.queued) {
                    score_panel.request = score_panel.queued;
                    score_panel.queued = 0;
                }
                break;
            case SCORE_PANEL_AT_REST:
                if (score_panel.queued) {
                    score_panel.request = score_panel.queued;
                    score_panel.queued = 0;
                }
                break;
            case SCORE_PANEL_COUNTING_TIMED:
            case SCORE_PANEL_COUNTING:
                score_panel.state = SCORE_PANEL_AT_REST;
                score_panel.steps_left = 0;
                if (score_panel.queued) {
                    score_panel.request = score_panel.queued;
                    score_panel.queued = 0;
                }
                break;
            case SCORE_PANEL_SLIDING_OUT:
                score_panel.state = SCORE_PANEL_HIDDEN;
                score_panel.steps_left = 0;
                break;
            }
        }
    }
    switch (score_panel.time_row_request) {
    case SCORE_PANEL_SLIDING_IN:
        score_panel.time_row_request = 0;
        score_panel.time_row_state = SCORE_PANEL_SLIDING_IN;
        score_panel.time_row_steps_left = SCORE_FADE_STEPS;
        break;
    case SCORE_PANEL_AT_REST:
        score_panel.time_row_request = 0;
        score_panel.time_row_state = SCORE_PANEL_AT_REST;
        break;
    case SCORE_PANEL_SLIDING_OUT:
        score_panel.time_row_request = 0;
        score_panel.time_row_state = SCORE_PANEL_SLIDING_OUT;
        score_panel.time_row_steps_left = SCORE_FADE_STEPS;
        break;
    }
    switch (score_panel.time_row_state) {
    case SCORE_PANEL_SLIDING_IN:
        score_panel.progress =
            (SCORE_FADE_STEPS - score_panel.time_row_steps_left) *
            (1.0F / SCORE_FADE_STEPS);
        score_panel.count_fade[SCORE_ROW_TIME] = score_panel.progress;
        score_panel.row_fade[SCORE_ROW_TIME] = score_panel.progress;
        break;
    case SCORE_PANEL_SLIDING_OUT:
        score_panel.progress =
            (SCORE_FADE_STEPS - score_panel.time_row_steps_left) *
            (1.0F / SCORE_FADE_STEPS);
        score_panel.count_fade[SCORE_ROW_TIME] = 1.0F - score_panel.progress;
        score_panel.row_fade[SCORE_ROW_TIME] = 1.0F - score_panel.progress;
        break;
    }
    if (score_panel.time_row_state != 0) {
        if (score_panel.time_row_steps_left) {
            score_panel.time_row_steps_left--;
        } else {
            switch (score_panel.time_row_state) {
            case SCORE_PANEL_SLIDING_IN:
                score_panel.time_row_request = SCORE_PANEL_AT_REST;
                score_panel.time_row_steps_left = 0;
                break;
            case SCORE_PANEL_SLIDING_OUT:
                score_panel.time_row_state = 0;
                score_panel.time_row_steps_left = 0;
                break;
            }
        }
    }
    tally_step(&reaction_tally, REACTION_TALLY_SCALE);
    // @bug logic: blow_tally pays every count at the scale of the last. a count
    // of blow_tally_bonus_5000 is paid at 2000 if one of blow_tally_bonus_2000
    // follows it before add_at. the reverse pays both at 5000
    tally_step(&blow_tally, blow_tally_scale);
}
