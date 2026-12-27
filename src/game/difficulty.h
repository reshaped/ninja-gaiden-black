#ifndef GAME_DIFFICULTY_H
#define GAME_DIFFICULTY_H

// saved difficulty ranges from 0 to DIFFICULTY_TOP
#define DIFFICULTIES 5
#define DIFFICULTY_TOP (DIFFICULTIES - 1)

// a row with difficulty == DIFFICULTIES terminates difficulty_scales
struct DifficultyScales {
    unsigned char difficulty;
    char pad_1[3];
    float health_scale; // enemy health
    float hit_scale; // damage from non-player strikes
    float hold_scale; // damage from non-player holds
};

extern struct DifficultyScales difficulty_scales[DIFFICULTIES + 1];

// file row for the saved difficulty. missions use DIFFICULTIES, except the
// MAP_LIVE_STORY_01 chapter in PLAY_MODE_CHAPTER_ROW or PLAY_MODE_MISSION,
// which uses DIFFICULTIES + 1
int difficulty_for_loads(void);
// damage multipliers for the saved difficulty. each defaults to 1
float difficulty_hit_scale(void);
float difficulty_hold_scale(void);

#endif
