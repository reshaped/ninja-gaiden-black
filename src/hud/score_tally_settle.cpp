// pricing a tally's unpaid counts as a level ends with the score panel hidden
// or sliding out

#include "hud/score_panel.h"

void tally_settle(Tally *tally, unsigned int scale)
{
    tally_close(tally);
    // @bug logic: pending is kept, where tally_score clears it. until one of
    // the panel's resets clears it, each later call prices the kept counts
    // again, and so does tally_score. after the tally's next count, each kept
    // count also starts a counting phase that pays it again
    unsigned int score = tally->pending * scale;
    tally_phase_set(&tally->scoring, 0, TALLY_SCORING_STEPS);
    tally->score = score;
}
