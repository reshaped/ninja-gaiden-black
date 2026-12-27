#include "character/info.h"
#include "character/vitals.h"
#include "game/world.h"
#include "map/ids.h"
#include "map/map.h"
#include "map/play.h"
#include "save/saved_game.h"
#include "save/watched_totals.h"
#include "unit/unit.h"

void unit_points_add(Unit *unit, int amount)
{
    if (!amount) {
        return;
    }
    if (unit->family != UNIT_CHARACTER) {
        return;
    }
    CharacterInfo *info = &character_infos[unit->record];
    if (!info->in_use) {
        return;
    }
    // @hack spelling: add in both branches and cast a nonnegative result
    // instead of adding once and comparing with zero
    int points = info->points;
    if (amount > 0) {
        points += amount;
        if (points > info->points_max) {
            info->points = info->points_max;
        } else {
            info->points = points;
        }
    } else {
        points += amount;
        points = points < 0 ? 0 : (unsigned short)points;
        info->points = points;
    }
    // @hack spelling: test for index zero here and in both upgrades instead of
    // comparing info with character_infos
    if (info - character_infos == 0) {
        watched_changed[WATCHED_PLAYER_POINTS] = 1;
    }
}

void money_add(int amount)
{
    if (!amount) {
        return;
    }
    // @hack spelling: add in each branch instead of once before the test
    if (amount > 0) {
        int money = saved_game.money + amount;
        saved_game.money = money > MONEY_MOST ? MONEY_MOST : money;
    } else {
        int money = saved_game.money + amount;
        saved_game.money = money < 0 ? 0 : money;
    }
    watched_changed[WATCHED_MONEY] = 1;
}

bool pieces_add(unsigned char amount)
{
    bool reached = false;
    unsigned char pieces = saved_game.pieces;
    if (pieces < PIECES_MOST) {
        pieces += amount;
        if (pieces < PIECES_MOST) {
            saved_game.pieces = pieces;
            unsigned char past = pieces % PIECES_SET;
            if (past == 0) {
                reached = true;
            }
        } else {
            saved_game.pieces = PIECES_MOST;
            reached = true;
        }
        watched_changed[WATCHED_PIECES] = 1;
    }
    return reached;
}

int player_health_max_raise(unsigned short amount)
{
    CharacterInfo *info = &character_infos[units[0].record];
    unsigned short most = vitals_limit(LIMIT_HEALTH_MAX);
    if (most <= info->health_max[0]) {
        return 0;
    }
    unsigned short raised = info->health_max[0] + amount;
    if (most < raised) {
        info->health_max[0] = most;
    } else {
        info->health_max[0] = raised;
    }
    unit_health_max_total_update(&units[0]);
    if (info - character_infos == 0) {
        watched_changed[WATCHED_PLAYER_HEALTH_MAX] = 1;
    }
    return 1;
}

int player_points_max_raise(void)
{
    CharacterInfo *info = &character_infos[units[0].record];
    unsigned short most = vitals_limit(LIMIT_POINTS_MAX);
    if (most <= info->points_max) {
        return 0;
    }
    unsigned short raised = info->points_max + vitals_limit(LIMIT_POINTS_STEP);
    if (most < raised) {
        info->points_max = most;
    } else {
        info->points_max = raised;
    }
    if (info - character_infos == 0) {
        watched_changed[WATCHED_PLAYER_POINTS_MAX] = 1;
    }
    return 1;
}

bool unit_is_invulnerable(int index)
{
    bool result = false;
    if (index >= UNITS || index < 0) {
        return false;
    }
    Unit *unit = &units[index];
    if (unit->family != UNIT_CHARACTER) {
        return false;
    }
    CharacterInfo *info = &character_infos[unit->record];
    if (!info->in_use) {
        return false;
    }
    if (info->invulnerable_steps) {
        result = true;
    }
    if (info->invulnerable) {
        result = true;
    }
    if (index == 0 && !player_control) {
        result = true;
    }
    return result;
}

short vitals_limit(unsigned char kind)
{
    int limit = 0;
    switch (kind) {
    case LIMIT_HEALTH_MAX:
        limit = 3600;
        if (map_current >= MAP_LIVE_STORY_00 &&
            map_current <= MAP_LIVE_STORY_03) {
            limit = 3000;
        }
        break;
    case LIMIT_HEALTH_STEP:
        limit = 200;
        if (map_current >= MAP_LIVE_STORY_00 &&
            map_current <= MAP_LIVE_STORY_03) {
            limit = 300;
        }
        break;
    case LIMIT_POINTS_MAX:
        limit = 2000;
        break;
    case LIMIT_POINTS_STEP:
        limit = 200;
        break;
    }
    return limit;
}
