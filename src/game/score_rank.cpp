#include "game/chapter.h"
#include "game/data_file.h"
#include "game/score.h"
#include "game/world.h"
#include "save/saved_game.h"
#include "save/watched_totals.h"
#include "ui/results.h"

// DataHeader.score_spans has one entry per chapter plus a whole-game entry
struct ScoreSpan {
    unsigned int upper;
    unsigned int lower;
};

unsigned char score_rank(void)
{
    ScoreSpan *spans =
        (ScoreSpan *)((char *)DATA_FILE + data_header()->score_spans);
    ScoreSpan *span;
    unsigned int score;
    if (chapter_current < DATA_WHOLE_GAME_ROW) {
        score = saved_game.score - saved_game.score_at_stage_start;
        span = &spans[chapter_current];
        saved_game.score_at_stage_start = saved_game.score;
        watched_changed[WATCHED_STAGE_START_SCORE] = 1;
    } else {
        score = saved_game.score;
        span = &spans[DATA_WHOLE_GAME_ROW];
        if (!saved_game.whole_game_ranked) {
            saved_game.whole_game_ranked = 1;
            saved_game.whole_game_score = score;
            saved_game.unk_1744f = 0;
            watched_changed[WATCHED_WHOLE_GAME_SCORE] = 1;
        }
    }
    // each third of the span improves the rank by one
    unsigned int lower = span->lower;
    unsigned int third = (span->upper - lower) / 3;
    unsigned char rank;
    if (lower > score) {
        rank = RANK_LOWEST;
    } else if (lower + third > score) {
        rank = 3;
    } else if (lower + third * 2 > score) {
        rank = 2;
    } else if (lower + third * 3 > score) {
        rank = 1;
    } else {
        rank = 0;
    }
    if (!saved_game.difficulty) {
        unsigned char ranks[] = {2, 3, 3, 4, 4};
        rank = ranks[rank];
    }
    return rank;
}
