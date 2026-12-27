// the missions' scores and difficulties, and the unlocks a clear earns

#include "game/chapter.h"
#include "game/difficulty.h"
#include "game/world.h"
#include "item/use.h"
#include "save/saved_game.h"
#include "save/system_save.h"

int mission_best_scores_sum(void)
{
    int sum = 0;
    for (int i = 0; i < MISSIONS; i++) {
        sum += mission_best_score(i);
    }
    return sum;
}

unsigned char mission_difficulty_next(int mission)
{
    unsigned char difficulty = 1;
    if (mission < MISSIONS) {
        difficulty = system_save.mission_difficulty_next[mission];
        if (difficulty < 1) {
            difficulty = 1;
        } else if (difficulty > DIFFICULTY_TOP) {
            difficulty = DIFFICULTY_TOP;
        }
    }
    return difficulty;
}

int unlock_earned(int unlock)
{
    int earned = 0;
    if (!unlock_is_on(unlock)) {
        if (saved_game.play_mode == PLAY_MODE_STORY) {
            switch (unlock) {
            case UNLOCK_PLAYER_SETS + 2:
                if (saved_game.difficulty <= 1) {
                    earned = 1;
                }
                break;
            case UNLOCK_PLAYER_SETS + 3:
                if (saved_game.difficulty == 3) {
                    earned = 1;
                }
                break;
            case UNLOCK_PLAYER_SETS + 4:
                if (saved_game.difficulty == 2) {
                    earned = 1;
                }
                break;
            case UNLOCK_DIFFICULTIES + 2:
                earned = 1;
                break;
            case UNLOCK_DIFFICULTIES + 3:
                if (saved_game.difficulty >= 2) {
                    earned = 1;
                }
                break;
            case UNLOCK_DIFFICULTIES + 4:
                if (saved_game.difficulty >= 3) {
                    earned = 1;
                }
                break;
            case UNLOCK_MISSIONS:
                earned = 1;
                break;
            case UNLOCK_TITLE_LAUNCH:
                if (saved_game.difficulty > 1 ||
                    inventory_has_use(ITEM_USE_TITLE_LAUNCH)) {
                    earned = 1;
                }
                break;
            case UNLOCK_VIEWER:
                earned = 1;
                break;
            }
        } else if (saved_game.play_mode == PLAY_MODE_MISSION) {
            switch (unlock) {
            case UNLOCK_PLAYER_SETS + 1:
                if (saved_game.chapter == CHAPTER_MAP_LIVE_STORY_01) {
                    earned = 1;
                }
                break;
            }
        }
    }
    return earned;
}
