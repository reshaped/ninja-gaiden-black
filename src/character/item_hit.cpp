#include "character/info.h"
#include "character/vitals.h"
#include "game/requests.h"
#include "game/world.h"
#include "item/info.h"
#include "item/unit.h"
#include "item/use.h"
#include "math/float_word.h"
#include "save/watched_totals.h"
#include "unit/kinds.h"
#include "unit/unit.h"

unsigned char item_hit_set;

// last non-player character hit by an item and its remaining health. never read
unsigned short item_hit_kind;
unsigned short item_hit_health_max_total;
unsigned short item_hit_health_total;

int item_hit_steps;

unsigned char damage_guard;

bool unit_item_hit(Unit *unit, Unit *other, unsigned char word, float scale);

bool unit_item_hit_and_revive(Unit *unit, Unit *other, unsigned char word,
                              float scale)
{
    bool result = unit_item_hit(unit, other, word, scale);
    if (result) {
        result = unit_down_unless_revived(unit);
    }
    return result;
}

bool unit_item_hit(Unit *unit, Unit *other, unsigned char word, float scale)
{
    bool emptied = false;
    if (unit->family != UNIT_CHARACTER) {
        return false;
    }
    CharacterInfo *info = &character_infos[unit->record];
    if (!info->in_use) {
        return false;
    }
    if (unit_is_invulnerable(
            unit_find(UNIT_CHARACTER, unit->kind, unit->number))) {
        return false;
    }
    if (other->family == UNIT_ITEM) {
        ItemInfo *item = &item_infos[other->record];
        float damage = item->damage * item->damage_scale * scale;
        float dealt = 1.0F;
        float taken = 1.0F;
        // @hack spelling: test for index zero instead of unit == units
        if (unit - units == 0) {
            taken = player_items_rate(ITEM_USE_ITEM_DAMAGE_TAKEN);
        }
        if (item_unit_first_owner(other - units) == 0) {
            dealt = player_items_rate(ITEM_USE_ITEM_DAMAGE_DEALT);
        }
        float amount = taken * dealt * damage;
        if (item->damage == 0 || 0.0F == item->damage_scale || 0.0F == scale) {
            amount = 0.0F;
        } else if (amount < 1.0F) {
            amount = 1.0F;
        }
        unsigned short loss = FLOAT_WORD(amount);
        if (damage_guard == DAMAGE_GUARD_ALL ||
            damage_guard == DAMAGE_GUARD_RYU && unit->kind == CHAR_RYU &&
                info->side == SIDE_PLAYER) {
            loss = 0;
        }
        if (loss >= info->health[word]) {
            info->health[word] = 0;
        } else {
            info->health[word] -= loss;
        }
        // @hack spelling: sum health here instead of calling
        // unit_health_total_update
        info->health_total = 0;
        for (int i = 0; i < HEALTH_WORDS; i++) {
            if (info->health[i] != HEALTH_UNUSED) {
                info->health_total += info->health[i];
            }
        }
        if (info->health_total == 0) {
            emptied = true;
        }
        if (unit != units) {
            item_hit_set = 1;
            item_hit_steps = ITEM_HIT_STEPS;
            item_hit_kind = unit->kind;
            item_hit_health_max_total = info->health_max_total;
            item_hit_health_total = info->health_total;
        }
        // @hack spelling: test for index zero instead of comparing info with
        // character_infos
        if (info - character_infos == 0) {
            watched_changed[WATCHED_PLAYER_HEALTH_TOTAL] = 1;
        }
        // @hack redundant: repeat the player test for the second flag
        if (info - character_infos == 0) {
            watched_changed[WATCHED_PLAYER_HEALTH] = 1;
        }
    }
    return emptied;
}

int unit_health_lose_and_revive(Unit *unit, unsigned char word,
                                unsigned short amount)
{
    int result = unit_health_add(unit, word, -amount);
    if (result) {
        result = unit_down_unless_revived(unit);
    }
    return result;
}
