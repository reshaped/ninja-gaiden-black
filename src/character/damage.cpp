#include "character/info.h"
#include "character/vitals.h"
#include "game/requests.h"
#include "save/watched_totals.h"
#include "unit/unit.h"

void unit_health_set_all(Unit *unit, int mode)
{
    CharacterInfo *info = &character_infos[unit->record];
    switch (mode) {
    case HEALTH_SET_EMPTY:
        for (int i = 0; i < HEALTH_WORDS; i++) {
            if (info->health[i] != HEALTH_UNUSED) {
                info->health[i] = 0;
            }
        }
        break;
    case HEALTH_SET_ONE:
        for (int i = 0; i < HEALTH_WORDS; i++) {
            if (info->health[i] != HEALTH_UNUSED) {
                info->health[i] = 1;
            }
        }
        break;
    case HEALTH_SET_FULL:
        for (int i = 0; i < HEALTH_WORDS; i++) {
            if (info->health[i] != HEALTH_UNUSED) {
                info->health[i] = info->health_max[i];
            }
        }
        break;
    }
    watched_changed[WATCHED_PLAYER_HEALTH] = 1;
    // @hack redundant: adding zero updates the total but always returns 0
    if (unit_health_add(unit, 0, 0)) {
        unit_down_unless_revived(unit);
    }
}

void unit_health_add_unguarded(Unit *unit, int word, int amount)
{
    if (word >= HEALTH_WORDS) {
        return;
    }
    CharacterInfo *info = &character_infos[unit->record];
    unsigned short health = info->health[word];
    if (health <= -amount) {
        info->health[word] = 0;
    } else if (info->health_max[word] - health <= amount) {
        info->health[word] = info->health_max[word];
    } else {
        info->health[word] += amount;
    }
    watched_changed[WATCHED_PLAYER_HEALTH] = 1;
    // @hack redundant: adding zero updates the total but always returns 0
    if (unit_health_add(unit, 0, 0)) {
        unit_down_unless_revived(unit);
    }
}
