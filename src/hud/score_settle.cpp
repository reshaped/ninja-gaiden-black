// settling the score panel at once, for the screens that end play

#include "game/score.h"
#include "hud/score_panel.h"

void score_panel_settle(void)
{
    if (score_panel.state == SCORE_PANEL_HIDDEN) {
        return;
    }
    switch (score_panel.state) {
    case SCORE_PANEL_SLIDING_IN:
        score_panel.request = SCORE_PANEL_AT_REST;
        score_panel.steps_left = 0;
        if (!score_panel.queued) {
            score_panel_rest();
            return;
        }
        score_panel.request = score_panel.queued;
        score_panel.queued = 0;
        score_panel_settle();
        return;
    case SCORE_PANEL_ROWS_IN:
        score_panel.request = SCORE_PANEL_AT_REST;
        score_panel.steps_left = 0;
        break;
    case SCORE_PANEL_AT_REST:
        score_panel_rest();
        return;
    case SCORE_PANEL_COUNTING_STREAK: {
        int step = SCORE_STREAK_STEPS - score_panel.steps_left;
        // @bug logic: here and below, the code pays an amount only before the
        // step where score_panel_step pays it. at that exact step neither
        // function pays, and score_panel_rest clears the amount
        if (step < SCORE_STREAK_ADD_AT) {
            score_add(score_panel.amounts[SCORE_ROW_STREAK]);
            score_panel.amounts[SCORE_ROW_STREAK] = 0;
        }
        score_panel.request = SCORE_PANEL_AT_REST;
        score_panel.steps_left = 0;
        if (!score_panel.queued) {
            score_panel_rest();
            return;
        }
        score_panel.request = score_panel.queued;
        score_panel.queued = 0;
        score_panel_settle();
        return;
    }
    case SCORE_PANEL_COUNTING_TIMED:
    case SCORE_PANEL_COUNTING: {
        int step = SCORE_COUNTING_STEPS - score_panel.steps_left;
        if (step < SCORE_STREAK_ADD_AT) {
            score_add(score_panel.amounts[SCORE_ROW_STREAK]);
            score_panel.amounts[SCORE_ROW_STREAK] = 0;
        }
        if (step < SCORE_DEFEATS_ADD_AT) {
            score_add(score_panel.amounts[SCORE_ROW_DEFEATS]);
            score_panel.amounts[SCORE_ROW_DEFEATS] = 0;
        }
        if (step < SCORE_TIME_ADD_AT) {
            score_add(score_panel.amounts[SCORE_ROW_TIME]);
            score_panel.amounts[SCORE_ROW_TIME] = 0;
        }
        // @bug logic: settling pays reaction_score only on
        // REACTION_SCORE_ADD_AT. settling earlier leaves the score pending
        // until the next slide out unless a level end replaces it or a flush
        // clears it first
        if (step == REACTION_SCORE_ADD_AT) {
            score_add(score_panel.reaction_score);
            score_panel.reaction_score = 0;
        }
        score_panel.state = SCORE_PANEL_AT_REST;
        score_panel.steps_left = 0;
        break;
    }
    case SCORE_PANEL_SLIDING_OUT:
        score_panel_rest();
        score_panel.state = SCORE_PANEL_HIDDEN;
        score_panel.steps_left = 0;
        return;
    default:
        return;
    }
    if (!score_panel.queued) {
        score_panel_rest();
        return;
    }
    // @bug logic: the recursive call switches on state, ignoring the queued
    // request. score_panel_rest clears the request and drops its bonuses. this
    // also affects SCORE_PANEL_SLIDING_IN and SCORE_PANEL_COUNTING_STREAK
    score_panel.request = score_panel.queued;
    score_panel.queued = 0;
    score_panel_settle();
}
