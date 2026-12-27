#include <math.h>
#include "character/info.h"
#include "character/vitals.h"
#include "game/chapter.h"
#include "game/data_file.h"
#include "game/difficulty.h"
#include "game/level.h"
#include "game/mode.h"
#include "game/saved_game.h"
#include "game/score.h"
#include "game/world.h"
#include "hud/life_meter.h"
#include "hud/score_panel.h"
#include "map/ids.h"
#include "map/map.h"
#include "math/float_word.h"
#include "save/saved_game.h"
#include "save/watched_totals.h"
#include "unit/unit.h"

// results award the _whole amount at 100% or more. below that threshold they
// award a fraction of _scaled
struct ScoreAmounts {
    unsigned int level_time;
    unsigned int defeat_each;
    unsigned int defeats_scale; // multiplier for counted levels
    // defeat percentages at the start and time limit of a level
    unsigned int defeats_percent_first;
    unsigned int defeats_percent_limit;
    unsigned int streak_each;
    unsigned int time_whole;
    unsigned int time_scaled;
    unsigned int money_most;
    unsigned int money_each;
    unsigned int count_whole;
    unsigned int count_scaled;
    unsigned int gauge_whole;
    unsigned int gauge_scaled;
};

// terminator for the defeat_values table
#define SCORE_VALUE_END 0xffff

#define MISSION_SECOND_LEFT_BONUS 100
#define MISSION_DEFEAT_BONUS 3000

int tally_defeats_value(unsigned int count, unsigned int each, float scale);
unsigned int tally_amount_for_repeats(unsigned int amount);

// @hack spelling: inline the offset calculation from data_header
inline ScoreAmounts *score_amounts(void)
{
    DataFile *data = DATA_FILE;
    DataHeader *header = (DataHeader *)((char *)data + data->header);
    return (ScoreAmounts *)((char *)data + header->score_amounts);
}

unsigned short level_index;

unsigned int score_add(unsigned int amount)
{
    saved_game.score += amount;
    if (saved_game.score > SCORE_MOST) {
        saved_game.score = SCORE_MOST;
    }
    watched_changed[WATCHED_SCORE] = 1;
    return saved_game.score;
}

void score_scale_by_difficulty(void)
{
    float scales[DIFFICULTIES] = {1.0F, 1.0F, 1.5F, 2.0F, 2.5F};
    FLOAT_WORD_SCALE(saved_game.score, scales[saved_game.difficulty]);
    watched_changed[WATCHED_SCORE] = 1;
}

// @hack spelling: repeat the halving logic from tally_amount_for_repeats
unsigned int tally_time_bonus(void)
{
    unsigned int bonus = 0;
    if (mission_play_outside_live_story()) {
        unsigned int steps = saved_game.level_steps;
        if (steps >= LEVEL_STEPS_MOST) {
            steps = LEVEL_STEPS_MOST;
        }
        return (LEVEL_STEPS_MOST - steps) * MISSION_SECOND_LEFT_BONUS /
               SECOND_STEPS;
    }
    if (saved_game.level_steps < saved_game.level_step_limit) {
        unsigned int amount = score_amounts()->level_time;
        if (level_index < LEVEL_NONE && amount > 0) {
            unsigned char halvings = saved_game.level_tries[level_index];
            if (halvings > 0) {
                halvings--;
                float scale = pow(2.0F, (float)halvings);
                float total = (float)amount;
                if (scale >= 1.0F) {
                    total /= scale;
                }
                if (total >= 1.0F) {
                    bonus = (unsigned int)FLOAT_WORD(total);
                } else {
                    bonus = 0;
                }
            } else {
                bonus = amount;
            }
        } else {
            bonus = amount;
        }
    }
    return bonus;
}

unsigned int tally_defeats_bonus(unsigned int count)
{
    unsigned int amount = 0;
    if (mission_play_outside_live_story()) {
        amount = count * MISSION_DEFEAT_BONUS;
    } else {
        ScoreAmounts *amounts = score_amounts();
        unsigned int each = amounts->defeat_each;
        float high = (float)amounts->defeats_percent_first * 0.01F;
        float low = (float)amounts->defeats_percent_limit * 0.01F;
        unsigned int limit = saved_game.level_step_limit;
        if (limit > 0) {
            float ratio =
                ((float)limit - (float)saved_game.level_steps) / (float)limit;
            float scale = low + (high - low) * ratio;
            if (low > scale) {
                scale = low;
            } else if (scale > high) {
                scale = high;
            }
            amount = tally_defeats_value(count, each, scale);
        }
        amount = tally_amount_for_repeats(amount);
    }
    watched_changed[WATCHED_LEVEL] = 1;
    return amount;
}

// use a special value for each recorded defeat kind, then the standard rate for
// the remaining defeats. scale the sum
// @hack spelling: iterate over ints instead of pairs
int tally_defeats_value(unsigned int count, unsigned int each, float scale)
{
    int result = 0;
    unsigned int total = 0;
    if (count > 0) {
        for (int i = 0; i < LEVEL_DEFEAT_KINDS; i++) {
            unsigned short kind = saved_game.level_defeat_kinds[i];
            if (kind != LEVEL_DEFEAT_KIND_FREE && count > 0) {
                count--;
                int *entry =
                    (int *)((char *)DATA_FILE + data_header()->defeat_values);
                unsigned short id = *entry++;
                int value = *entry++;
                while (id < SCORE_VALUE_END) {
                    if (kind == id) {
                        total += value;
                        break;
                    }
                    id = *entry++;
                    value = *entry++;
                }
            }
        }
        result = (int)((count * each + total) * scale);
    }
    return result;
}

// @hack spelling: iterate over ints instead of pairs
void tally_defeat_kind_keep(unsigned short kind)
{
    int *entry = (int *)((char *)DATA_FILE + data_header()->defeat_values);
    unsigned short id = *entry++;
    entry++;
    while (id < SCORE_VALUE_END) {
        if (kind == id) {
            for (int i = 0; i < LEVEL_DEFEAT_KINDS; i++) {
                if (saved_game.level_defeat_kinds[i] ==
                    LEVEL_DEFEAT_KIND_FREE) {
                    saved_game.level_defeat_kinds[i] = kind;
                    break;
                }
            }
            watched_changed[WATCHED_LEVEL] = 1;
            return;
        }
        id = *entry++;
        entry++;
    }
}

float tally_bonus_scale(void)
{
    if (mission_play_outside_live_story()) {
        return 1.0F;
    }
    return (float)score_amounts()->defeats_scale;
}

unsigned int streak_bonus_take(unsigned int hits)
{
    unsigned int amount = 0;
    if (hits > 1) {
        amount = score_amounts()->streak_each * hits;
    }
    saved_game.level_streak_hits = 0;
    amount = tally_amount_for_repeats(amount);
    watched_changed[WATCHED_LEVEL] = 1;
    return amount;
}

void reaction_tally_bonus(void)
{
    if (saved_game.tournament > 1 &&
        saved_game.level_state == LEVEL_STATE_RUNNING &&
        saved_game.level_steps < saved_game.level_step_limit &&
        reaction_tally_bonus_total < REACTION_TALLY_BONUS_MOST) {
        reaction_tally_bonus_total += REACTION_TALLY_BONUS;
        reaction_tally_count();
    }
}

static inline void blow_tally_bonus(unsigned int scale)
{
    unsigned int limit = game_mode_running == MODE_MISSION_PLAY
                             ? LEVEL_STEPS_MOST
                             : saved_game.level_step_limit;
    if (saved_game.level_state == LEVEL_STATE_RUNNING &&
        saved_game.level_steps < limit &&
        blow_tally_bonus_count < BLOW_TALLY_BONUS_COUNT_MOST) {
        blow_tally_bonus_count++;
        blow_tally_count(scale);
    }
}

void blow_tally_bonus_2000(void)
{
    blow_tally_bonus(2000);
}

void blow_tally_bonus_5000(void)
{
    blow_tally_bonus(5000);
}

// each retry would halve the bonus, but level_step refuses a second attempt
unsigned int tally_amount_for_repeats(unsigned int amount)
{
    // @hack spelling: <= 0 and == 0 are equivalent for unsigned amount
    if (level_index >= LEVEL_NONE || amount <= 0) {
        return amount;
    }
    // @hack link: alias saved_game.level_tries through a pointer. direct
    // indexing moves the watched_changed store in streak_bonus_take and its
    // inlined copy in score_panel_track
    unsigned char *tries = saved_game.level_tries;
    float level = (float)tries[level_index] - 1.0F;
    // @hack spelling: negated >= for level < 1.0F
    if (!(level >= 1.0F)) {
        return amount;
    }
    float total = (float)amount;
    float scale = pow(2.0, (double)level);
    // @hack redundant: both scale and total are always at least 1 here
    if (scale >= 1.0F && total >= 1.0F) {
        return (unsigned int)FLOAT_WORD((total / scale));
    }
    return 0;
}

unsigned int results_time_bonus(unsigned int time)
{
    unsigned int bonus = 0;
    if (time != 0) {
        DataFile *data = DATA_FILE;
        ScoreAmounts *amounts = score_amounts();
        unsigned int whole = amounts->time_whole;
        unsigned int scaled = amounts->time_scaled;
        unsigned char row = chapter_current;
        float share = 0.0F;
        unsigned char difficulty = saved_game.difficulty;
        if (row > DATA_WHOLE_GAME_ROW) {
            row = DATA_WHOLE_GAME_ROW;
        }
        if (difficulty >= DIFFICULTIES) {
            difficulty = DIFFICULTY_TOP;
        }
        int *nones = (int *)((char *)data + data_header()->result_bounds[0]);
        int none_from = nones[row * DIFFICULTIES + difficulty];
        int *wholes = (int *)((char *)data + data_header()->result_bounds[1]);
        int whole_to = wholes[row * DIFFICULTIES + difficulty];
        if (none_from - whole_to > 0) {
            share = ((float)none_from - (float)time) /
                    ((float)none_from - (float)whole_to);
        }
        if (0.0F > share) {
            bonus = 0;
        } else if (share >= 1.0F) {
            bonus = whole;
        } else {
            bonus = (unsigned int)FLOAT_WORD(((float)scaled * share));
        }
    }
    if (!chapter_current) {
        saved_game.game_counts.time = 0;
    }
    saved_game.game_counts.time += saved_game.chapter_counts.time;
    saved_game.chapter_counts.time = 0;
    watched_changed[WATCHED_GAME_COUNTS] = 1;
    return bonus;
}

unsigned int results_defeats_bonus(unsigned int count)
{
    unsigned int bonus = 0;
    if (count != 0) {
        DataFile *data = DATA_FILE;
        ScoreAmounts *amounts = score_amounts();
        unsigned int whole = amounts->count_whole;
        unsigned int scaled = amounts->count_scaled;
        unsigned char row = chapter_current;
        float share = 0.0F;
        unsigned char difficulty = saved_game.difficulty;
        if (row > DATA_WHOLE_GAME_ROW) {
            row = DATA_WHOLE_GAME_ROW;
        }
        if (difficulty >= DIFFICULTIES) {
            difficulty = DIFFICULTY_TOP;
        }
        int *wholes = (int *)((char *)data + data_header()->result_bounds[2]);
        int whole_from = wholes[row * DIFFICULTIES + difficulty];
        if (whole_from > 0) {
            share = (float)count / whole_from;
        }
        // @hack redundant: an unsigned count divided by a positive bound cannot
        // produce a negative share
        if (0.0F > share) {
            bonus = 0;
        } else if (share >= 1.0F) {
            bonus = whole;
        } else {
            bonus = (unsigned int)FLOAT_WORD(((float)scaled * share));
        }
    }
    if (!chapter_current) {
        saved_game.game_counts.defeats = 0;
    }
    saved_game.game_counts.defeats += saved_game.chapter_counts.defeats;
    saved_game.chapter_counts.defeats = 0;
    watched_changed[WATCHED_CHAPTER_COUNTS] = 1;
    watched_changed[WATCHED_GAME_COUNTS] = 1;
    return bonus;
}

unsigned int results_money_bonus(unsigned int money)
{
    unsigned int amount = 0;
    if (money != 0) {
        ScoreAmounts *amounts = score_amounts();
        unsigned int most = amounts->money_most;
        amount = money * amounts->money_each;
        if (amount > most) {
            amount = most;
        }
    }
    saved_game.chapter_counts.taken = saved_game.money;
    watched_changed[WATCHED_CHAPTER_COUNTS] = 1;
    return amount;
}

unsigned int results_gauge_bonus(unsigned int points)
{
    unsigned int bonus = 0;
    if (character_infos[0].points_max > 0) {
        ScoreAmounts *amounts = score_amounts();
        float share = (float)points / character_infos[0].points_max;
        if (share >= 1.0F) {
            bonus = amounts->gauge_whole;
        } else {
            bonus = (unsigned int)FLOAT_WORD((amounts->gauge_scaled * share));
        }
    }
    unit_vitals_refill(&units[0]);
    life_meter_reset();
    return bonus;
}
