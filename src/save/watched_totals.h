// the watched totals: a sum of each group of values, kept to find a change the
// game didn't make. code that changes a group's values sets the group's flag
// in watched_changed
#ifndef SAVE_WATCHED_TOTALS_H
#define SAVE_WATCHED_TOTALS_H

// the groups. their values are saved_game's, unless a comment names another
// owner. the player's health, points and slot items are its CharacterInfo's
#define WATCHED_INVENTORY 0
#define WATCHED_LEVEL 1 // the fields from level_steps to level_state
#define WATCHED_CHAPTER_COUNTS 2 // all but its time and pad_drops
#define WATCHED_GAME_COUNTS 3
#define WATCHED_SCORE 4
#define WATCHED_STAGE_START_SCORE 5
#define WATCHED_MONEY 6
#define WATCHED_REWARD_TOKENS 7
#define WATCHED_PLAYER_SLOT_ITEMS 8
#define WATCHED_CHAPTER 9 // chapter, in map/link.h
#define WATCHED_CHAPTER_CURRENT 10 // chapter_current, in game/chapter.h
#define WATCHED_MAP 11 // map_current, in map/map.h
#define WATCHED_RESET_FOR_PLAY 12
#define WATCHED_WHOLE_GAME_SCORE 13
#define WATCHED_PLAYER_HEALTH_MAX_TOTAL 14
#define WATCHED_PLAYER_HEALTH_TOTAL 15
#define WATCHED_PLAYER_HEALTH_MAX 16
#define WATCHED_PLAYER_HEALTH 17
#define WATCHED_PLAYER_POINTS_MAX 18
#define WATCHED_PLAYER_POINTS 19
#define WATCHED_PIECES 20
#define WATCHED_SYSTEM_UNK_1F8 21 // system_save's
#define WATCHED_MISSION_BEST_SCORES 22 // system_save's
#define WATCHED_BOARD_SCORES 23 // system_save's
#define WATCHED_GROUPS 24
#define WATCHED_NONE (-1)

// 1 for a group the game has changed since the sums were last taken
extern unsigned char watched_changed[WATCHED_GROUPS];
// each stored sum includes the group total, its salt and this key
extern int watched_totals_key;

// sum every group as it stands, and clear watched_changed. call it before the
// first watched_totals_check
void watched_totals_take(void);
// compare every group with its last sum, then do as watched_totals_take does,
// under a new key. it returns the last group that changed without its flag
// set, or WATCHED_NONE
int watched_totals_check(void);

#endif
