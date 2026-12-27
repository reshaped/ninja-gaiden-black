// the watched totals: the groups' sums, and their check

#include <stdlib.h>
#ifdef NGB_ARM64
#include "archive_device.h"
#endif
#include "character/info.h"
#include "game/chapter.h"
#include "game/world.h"
#include "item/inventory.h"
#include "map/link.h"
#include "map/map.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "save/watched_totals.h"
#include "text/texts.h"

int watched_total(int group);

unsigned char watched_changed[WATCHED_GROUPS];

// word offset from the first string in program_texts_7 to the first group's
// salt. the remaining salts follow in group order
unsigned char watched_salt_index;

int watched_sums[WATCHED_GROUPS];

inline int *watched_salt_first(unsigned char index)
{
#ifdef NGB_ARM64
    // the words continue past the first string in the Xbox image. a host
    // compiler may pool these literals or put them in a different order
    return ngb::watched_salts() + index;
#else
    return (int *)((unsigned int)program_texts_7[0].texts[TEXT_OTHER] & ~3) +
           index;
#endif
}

void watched_totals_take(void)
{
    watched_salt_index = (unsigned char)rand();
    int *salt = watched_salt_first(watched_salt_index);
    for (int i = 0; i < WATCHED_GROUPS; i++) {
        watched_changed[i] = 0;
        watched_sums[i] = watched_total(i) + *salt++ + watched_totals_key;
    }
}

int watched_totals_check(void)
{
    int mismatched = WATCHED_NONE;
    int high = rand();
    int low = rand();
    int key = (high << 16) ^ (low & 0xffff);
    key += watched_totals_key;
    int *old_salt = watched_salt_first(watched_salt_index);
    watched_salt_index = (unsigned char)rand();
    int *salt = watched_salt_first(watched_salt_index);
    for (int i = 0; i < WATCHED_GROUPS; i++) {
        int total = watched_total(i);
        if (!watched_changed[i] &&
            *old_salt + watched_totals_key + total != watched_sums[i]) {
            mismatched = i;
        }
        watched_sums[i] = *salt + total + key;
        watched_changed[i] = 0;
        salt++;
        old_salt++;
    }
    watched_totals_key = key;
    return mismatched;
}

int watched_total(int group)
{
    int total = 0;
    int i;
    switch (group) {
    case WATCHED_INVENTORY:
        i = 0;
        do {
            InventoryEntry *entry = &saved_game.inventory[i];
            total += entry->item;
            total += entry->count;
            i++;
        } while (i < INVENTORY_ENTRIES);
        break;
    case WATCHED_LEVEL:
        total = saved_game.level_steps + saved_game.level_step_limit +
                saved_game.level_defeats + saved_game.level_streak_hits;
        i = 0;
        do {
            total += saved_game.level_defeat_kinds[i];
            i++;
        } while (i < LEVEL_DEFEAT_KINDS);
        total += saved_game.level_state;
        break;
    case WATCHED_CHAPTER_COUNTS:
        total = saved_game.chapter_counts.defeats +
                saved_game.chapter_counts.taken +
                saved_game.chapter_counts.continues +
                saved_game.chapter_counts.streak_best;
        break;
    case WATCHED_GAME_COUNTS:
        total = saved_game.game_counts.time + saved_game.game_counts.defeats +
                saved_game.game_counts.pad_drops +
                saved_game.game_counts.taken +
                saved_game.game_counts.continues +
                saved_game.game_counts.streak_best;
        break;
    case WATCHED_SCORE:
        total = saved_game.score;
        break;
    case WATCHED_STAGE_START_SCORE:
        total = saved_game.score_at_stage_start;
        break;
    case WATCHED_MONEY:
        total = saved_game.money;
        break;
    case WATCHED_REWARD_TOKENS:
        total = saved_game.reward_tokens;
        break;
    case WATCHED_PLAYER_SLOT_ITEMS:
        i = 0;
        do {
            total += character_infos[0].slot_items[i];
            i++;
        } while (i < CHARACTER_SLOTS);
        break;
    case WATCHED_CHAPTER:
        total = chapter;
        break;
    case WATCHED_CHAPTER_CURRENT:
        total = chapter_current;
        break;
    case WATCHED_MAP:
        total = map_current;
        break;
    case WATCHED_RESET_FOR_PLAY:
        total = saved_game.reset_for_play;
        break;
    case WATCHED_WHOLE_GAME_SCORE:
        total = saved_game.whole_game_score;
        break;
    case WATCHED_PLAYER_HEALTH_MAX_TOTAL:
        total = character_infos[0].health_max_total;
        break;
    case WATCHED_PLAYER_HEALTH_TOTAL:
        total = character_infos[0].health_total;
        break;
    case WATCHED_PLAYER_HEALTH_MAX:
        i = 0;
        do {
            total += character_infos[0].health_max[i];
            i++;
        } while (i < HEALTH_WORDS);
        break;
    case WATCHED_PLAYER_HEALTH:
        i = 0;
        do {
            total += character_infos[0].health[i];
            i++;
        } while (i < HEALTH_WORDS);
        break;
    case WATCHED_PLAYER_POINTS_MAX:
        total = character_infos[0].points_max;
        break;
    case WATCHED_PLAYER_POINTS:
        total = character_infos[0].points;
        break;
    case WATCHED_PIECES:
        total = saved_game.pieces;
        break;
    case WATCHED_SYSTEM_UNK_1F8:
        i = 0;
        do {
            total += system_save.unk_1f8[i];
            i++;
        } while (i < UNK_1EB_ENTRIES);
        break;
    case WATCHED_MISSION_BEST_SCORES:
        i = 0;
        do {
            total += system_save.mission_best_scores[i];
            i++;
        } while (i < MISSIONS);
        break;
    case WATCHED_BOARD_SCORES:
        i = 0;
        do {
            total += system_save.board_scores[i];
            i++;
        } while (i < RANKING_BOARDS);
        break;
    }
    return total;
}
