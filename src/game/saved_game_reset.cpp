#include "game/world.h"
#include "save/saved_game.h"
#include "save/watched_totals.h"
#include "unit/saved.h"
#include "unit/unit.h"

SavedGame saved_game_copy;

// marks an unused list
#define SAVED_UNIT_LIST_NO_KIND 0xffff

void saved_game_reset_for_play(void)
{
    for (int i = 0; i < SAVED_UNIT_LISTS; i++) {
        saved_game.saved_units[i].family = UNIT_NO_FAMILY;
        saved_game.saved_units[i].kind = SAVED_UNIT_LIST_NO_KIND;
        for (int j = 0; j < SAVED_UNITS; j++) {
            saved_game.saved_units[i].units[j].used = 0;
        }
    }
    for (int i = 0; i < SAVED_UNIT_PLACE_LISTS; i++) {
        saved_game.saved_unit_places[i].family = UNIT_NO_FAMILY;
        saved_game.saved_unit_places[i].kind = SAVED_UNIT_LIST_NO_KIND;
        for (int j = 0; j < SAVED_UNIT_PLACES; j++) {
            saved_game.saved_unit_places[i].units[j].used = 0;
        }
    }
    saved_game_copy = saved_game;
    saved_game_reset(&saved_game);
    saved_game.story_chapter = saved_game_copy.story_chapter;
    saved_game.difficulty = saved_game_copy.difficulty;
    saved_game.player_set_chosen = saved_game_copy.player_set_chosen;
    saved_game.play_time = saved_game_copy.play_time;
    saved_game.whole_game_ranked = saved_game_copy.whole_game_ranked;
    saved_game.whole_game_score = saved_game_copy.whole_game_score;
    saved_game.unk_1744f = saved_game_copy.unk_1744f;
    saved_game.unk_16600[0] = saved_game_copy.unk_16600[0];
    saved_game.unk_16600[1] = saved_game_copy.unk_16600[1];
    watched_changed[WATCHED_REWARD_TOKENS] = 1;
    watched_changed[WATCHED_INVENTORY] = 1;
    watched_changed[WATCHED_WHOLE_GAME_SCORE] = 1;
}
