#ifndef GAME_SCORE_H
#define GAME_SCORE_H

#define SCORE_MOST 999999999 // cap before difficulty scaling
#define SECOND_STEPS 60
#define LEVEL_STEPS_MOST (999 * SECOND_STEPS)

#define REACTION_TALLY_BONUS 1000 // per qualifying player parry
#define REACTION_TALLY_BONUS_MOST 50000 // per level
// shared cap for both blow bonuses
#define BLOW_TALLY_BONUS_COUNT_MOST 50

extern unsigned int reaction_tally_bonus_total;
extern unsigned int blow_tally_bonus_count;

// return the updated score, capped at SCORE_MOST
unsigned int score_add(unsigned int amount);
// apply the difficulty multiplier, which can raise the score above SCORE_MOST
void score_scale_by_difficulty(void);
// award bonuses for remaining health, points, money and recovery items before
// scaling by difficulty. at 999 seconds or more, zero the score instead
void score_add_mission_bonuses(void);
// rank this chapter's gain from 0 (best) to 4 and advance score_at_stage_start.
// call once per chapter. from DATA_WHOLE_GAME_ROW onward, rank the total and
// save the first such score in whole_game_score. difficulty 0 remaps ranks 0
// through 4 to 2, 3, 3, 4 and 4
unsigned char score_rank(void);

// live story maps use the regular rates even during missions

// full bonus below the time limit, zero at or beyond it. missions pay 100 per
// second remaining out of 999
unsigned int tally_time_bonus(void);
// points per defeat fall as the time limit approaches. no limit means no bonus.
// missions pay a flat 3000 per defeat
unsigned int tally_defeats_bonus(unsigned int count);
// record up to four defeats with special point values from the data file.
// ignore kinds without a special value
void tally_defeat_kind_keep(unsigned short kind);
// defeat bonus multiplier for LEVEL_REQUEST_END_COUNTED. missions use 1
float tally_bonus_scale(void);
// return the streak bonus and clear saved_game.level_streak_hits. fewer than
// two hits earn nothing
unsigned int streak_bonus_take(unsigned int hits);

// only reactions and blows before the current level's time limit count

// award REACTION_TALLY_BONUS if saved_game.tournament exceeds 1
void reaction_tally_bonus(void);
// the last blow sets the value of every blow in the tally. MODE_MISSION_PLAY
// uses the 999-second limit
void blow_tally_bonus_2000(void);
void blow_tally_bonus_5000(void);

// call once per chapter. time and defeat bonuses transfer the corresponding
// counters from chapter_counts to game_counts

// time is in steps. zero earns nothing. otherwise award the full bonus through
// the first threshold, then reduce it to zero at the second threshold
unsigned int results_time_bonus(unsigned int time);
// bonus rises with the defeat count up to the threshold in the data file
unsigned int results_defeats_bonus(unsigned int count);
// cap the bonus for money gained and record the current balance in
// chapter_counts.taken
unsigned int results_money_bonus(unsigned int money);
// award a bonus proportional to points / points_max, then refill the player's
// vitals and reset the life meter
unsigned int results_gauge_bonus(unsigned int points);

#endif
