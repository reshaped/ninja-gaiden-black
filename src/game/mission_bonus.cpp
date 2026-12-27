#include "character/info.h"
#include "game/score.h"
#include "game/world.h"
#include "item/inventory.h"
#include "save/saved_game.h"
#include "save/watched_totals.h"
#include "unit/kinds.h"

#define HEALTH_BONUS 3
#define MONEY_BONUS 2
#define RE_MAX_BONUS 30000
#define RE_HP_S_BONUS 10000
#define RE_HP_L_BONUS 40000

void score_add_mission_bonuses(void)
{
    if (saved_game.level_steps >= LEVEL_STEPS_MOST) {
        saved_game.score = 0;
        watched_changed[WATCHED_SCORE] = 1;
        return;
    }
    score_add(character_infos[0].health_total * HEALTH_BONUS);
    // @hack spelling: multiply by 10000 and divide by 100 instead of
    // multiplying by 100
    score_add(character_infos[0].points * 10000 / 100);
    score_add(saved_game.money * MONEY_BONUS);
    score_add(inventory_count(ITEM_RE_MAX) * RE_MAX_BONUS);
    score_add(inventory_count(ITEM_RE_HP_S) * RE_HP_S_BONUS);
    score_add(inventory_count(ITEM_RE_HP_L) * RE_HP_L_BONUS);
    score_scale_by_difficulty();
}
