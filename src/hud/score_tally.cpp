// calculate the remaining tally bonuses and pay the amounts due for the queued
// score panel state

#include "game/score.h"
#include "game/world.h"
#include "hud/score_panel.h"
#include "math/float_word.h"
#include "save/saved_game.h"

void tally_score(Tally *tally)
{
    if (tally->scoring.running) {
        return;
    }
    tally_close(tally);
    tally->score = tally->pending * REACTION_TALLY_SCALE;
    tally->pending = 0;
    if (tally->score > 0) {
        tally_phase_set(&tally->scoring, 1, 0);
    }
}

void score_panel_flush(void)
{
    if (!score_panel.queued) {
        return;
    }
    switch (score_panel.queued) {
    case SCORE_PANEL_COUNTING_STREAK:
        score_panel.queued = 0;
        score_add(streak_bonus_take(saved_game.level_streak_hits));
        score_panel.amounts[SCORE_ROW_STREAK] = 0;
        break;
    case SCORE_PANEL_COUNTING:
        score_panel.queued = 0;
        score_panel.amounts[SCORE_ROW_TIME] = 0;
        score_panel.amounts[SCORE_ROW_DEFEATS] =
            tally_defeats_bonus(saved_game.level_defeats);
        score_add(streak_bonus_take(saved_game.level_streak_hits));
        score_add(score_panel.amounts[SCORE_ROW_DEFEATS]);
        score_add(score_panel.amounts[SCORE_ROW_TIME]);
        // @bug logic: this code and the SCORE_PANEL_COUNTING_TIMED case pay
        // both tally scores as they stand. after score_panel_track pays a score
        // that tally_settle set, the score stays in its tally, so a later flush
        // pays it again. only a tally_score call on reaction_tally before that
        // flush replaces the score in reaction_tally
        score_add(reaction_tally.score);
        score_add(blow_tally.score);
        score_panel.amounts[SCORE_ROW_TIME] = 0;
        score_panel.amounts[SCORE_ROW_DEFEATS] = 0;
        score_panel.amounts[SCORE_ROW_STREAK] = 0;
        score_panel.reaction_score = 0;
        score_panel.unk_28 = 0;
        break;
    case SCORE_PANEL_COUNTING_TIMED:
        score_panel.queued = 0;
        score_panel.amounts[SCORE_ROW_TIME] = tally_time_bonus();
        score_panel.amounts[SCORE_ROW_DEFEATS] =
            FLOAT_WORD(tally_defeats_bonus(saved_game.level_defeats) *
                       tally_bonus_scale());
        score_add(streak_bonus_take(saved_game.level_streak_hits));
        score_add(score_panel.amounts[SCORE_ROW_DEFEATS]);
        score_add(score_panel.amounts[SCORE_ROW_TIME]);
        score_add(reaction_tally.score);
        score_add(blow_tally.score);
        score_panel.amounts[SCORE_ROW_TIME] = 0;
        score_panel.amounts[SCORE_ROW_DEFEATS] = 0;
        score_panel.amounts[SCORE_ROW_STREAK] = 0;
        score_panel.reaction_score = 0;
        score_panel.unk_28 = 0;
        break;
    case SCORE_PANEL_SLIDING_IN:
    case SCORE_PANEL_ROWS_IN:
    case SCORE_PANEL_AT_REST:
    case SCORE_PANEL_SLIDING_OUT:
        score_panel.queued = 0;
        break;
    }
}
