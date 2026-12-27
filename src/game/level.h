// map events start and end levels. the score uses the time, defeats and
// attempts recorded for each level
#ifndef GAME_LEVEL_H
#define GAME_LEVEL_H
#ifdef NGB_ARM64
#include "file/address.h"
#endif

// the save records the end request as the final level state
#define LEVEL_REQUEST_NONE 0
#define LEVEL_REQUEST_START 1
#define LEVEL_REQUEST_END 3
// include the time bonus and scale the defeat bonus by tally_bonus_scale
#define LEVEL_REQUEST_END_COUNTED 4

// number of levels tracked in a save
#define LEVELS 0x200
#define LEVEL_NONE LEVELS

// request the score panel on the next level_step
#define LEVEL_STATS_ASKED 0xff

extern unsigned char level_request; // LEVEL_REQUEST_ code
// active level or LEVEL_NONE for no level or an untracked level
extern unsigned short level_current;
// last level started. bonuses still need its attempt count after the level ends
extern unsigned short level_index;
// time limit in steps, copied to saved_game.level_step_limit on start
extern int level_step_limit;
// unused event operands. level_start_data points into the map file
#ifdef NGB_ARM64
#define LEVEL_START_DATA FileAddress
#else
#define LEVEL_START_DATA int
#endif
extern LEVEL_START_DATA level_start_data;
extern "C" int level_operand;
// chapter defeat count when the level started
extern int defeats_at_level_start;
// 0 hidden, 1 visible, LEVEL_STATS_ASKED pending
extern unsigned char level_stats_shown;
extern int unread_d69f58;

// process requests, update the timer and toggle the score panel on
// PAD_ACTION_LEVEL_STATS. skip updates while the play menu is open or tasks are
// held. when idle, wait for an enemy's level_ready flag, then accept only a
// first attempt or an untracked level
void level_step(void);
// increment the level count up to 0xff. request LEVEL_REQUEST_END_COUNTED
// unless an end is already pending
void level_count_raise(void);

#endif
