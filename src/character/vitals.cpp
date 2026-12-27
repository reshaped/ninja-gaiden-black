#include "character/info.h"
#include "character/vitals.h"
#include "item/table.h"
#include "item/unit.h"
#include "save/watched_totals.h"
#include "unit/unit.h"

void unit_vitals_refill(Unit *unit)
{
    if (unit->family == UNIT_CHARACTER && unit->record < CHARACTERS) {
        CharacterInfo *info = &character_infos[unit->record];
        if (info->in_use) {
            info->health_total = info->health_max_total;
            for (int i = 0; i < HEALTH_WORDS; i++) {
                if (info->health[i] != HEALTH_UNUSED) {
                    info->health[i] = info->health_max[i];
                }
            }
            info->points = info->points_max;
            // @hack spelling: test for index zero instead of comparing info
            // with character_infos
            if (info - character_infos == 0) {
                watched_changed[WATCHED_PLAYER_HEALTH_TOTAL] = 1;
            }
            // @hack redundant: repeat the player test for the other flags
            if (info - character_infos == 0) {
                watched_changed[WATCHED_PLAYER_HEALTH] = 1;
                watched_changed[WATCHED_PLAYER_POINTS] = 1;
            }
        }
    }
}

bool unit_can_spend_item(Unit *unit, int item)
{
    if (unit->family != UNIT_CHARACTER) {
        return false;
    }
    CharacterInfo *info = &character_infos[unit->record];
    if (!info->in_use) {
        return false;
    }
    if (item_cost(item) > info->points) {
        return false;
    }
    if (item_units_at_limit(unit, item)) {
        return false;
    }
    return true;
}

bool unit_item_spend(unsigned short item, Unit *unit)
{
    if (unit->family != UNIT_CHARACTER) {
        return false;
    }
    CharacterInfo *info = &character_infos[unit->record];
    if (!info->in_use) {
        return false;
    }
    unsigned short cost = item_cost(item);
    if (cost > info->points) {
        return false;
    }
    info->points -= cost;
    if (info - character_infos == 0) {
        watched_changed[WATCHED_PLAYER_POINTS] = 1;
    }
    return true;
}

void unit_health_total_update(Unit *unit)
{
    CharacterInfo *info = &character_infos[unit->record];
    unsigned short total = 0;
    for (int i = 0; i < HEALTH_WORDS; i++) {
        if (info->health[i] != HEALTH_UNUSED) {
            total += info->health[i];
        }
    }
    info->health_total = total;
    if (info - character_infos == 0) {
        watched_changed[WATCHED_PLAYER_HEALTH_TOTAL] = 1;
    }
}
