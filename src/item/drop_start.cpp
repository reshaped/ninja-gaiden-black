#include "character/decision_block.h"
#include "character/info.h"
#include "character/state.h"
#include "character/vitals.h"
#include "game/mode.h"
#include "game/requests.h"
#include "game/world.h"
#include "item/drop.h"
#include "item/level.h"
#include "item/use.h"
#include "math/float_word.h"
#include "math/random.h"
#include "math/vector.h"
#include "model/file.h"
#include "save/saved_game.h"
#include "scene/scene.h"
#include "unit/part.h"
#include "unit/unit.h"
#include "item/drop_start/values.inc"

// use the first threshold met. each table ends with a zero threshold
struct DropBand {
    float threshold;
    float value;
};
// fraction of maximum health remaining
struct HealthDropBand {
    float threshold;
    float chance; // bonus chance of health essence
    float scale; // amount multiplier
};

HealthDropBand health_drop_bands[6] = {
#include "item/drop_start/health_drop_bands.inc"
};

// points multiplier by fraction of points remaining
DropBand points_drop_bands[4] = {
#include "item/drop_start/points_drop_bands.inc"
};

// streak bonus added to struck_rate when scaling money
DropBand money_drop_bands[16] = {
#include "item/drop_start/money_drop_bands.inc"
};

// fraction of money kept when charging
float charge_money_scale = CHARGE_MONEY_SCALE_INITIAL;

// default to no bonus and a multiplier of 1 if maximum health is zero or
// current health exceeds it
void player_health_band(float *chance, float *scale)
{
    CharacterInfo *player = &character_infos[units[0].record];
    HealthDropBand *band = health_drop_bands;
    if (player->health_max_total &&
        player->health_total <= player->health_max_total) {
        float share =
            (float)player->health_total / (float)player->health_max_total;
        for (; 0.0F != band->threshold; band++) {
            if (share >= band->threshold) {
                break;
            }
        }
        *chance = band->chance;
        *scale = band->scale;
        return;
    }
    *chance = 0.0F;
    *scale = 1.0F;
}

// points multiplier, or 1 when points exceed points_max
void player_points_band(float *value)
{
    CharacterInfo *player = &character_infos[units[0].record];
    DropBand *band = points_drop_bands;
    // @bug logic: the guard checks health_max_total but the divisor is
    // points_max. at 0/0, NaN fails every threshold and selects the last band
    if (player->health_max_total && player->points <= player->points_max) {
        float share = (float)player->points / (float)player->points_max;
        for (; 0.0F != band->threshold; band++) {
            if (share >= band->threshold) {
                break;
            }
        }
        *value = band->value;
        return;
    }
    *value = 1.0F;
}

// multiply the reward by the character's struck_rate plus its streak bonus
void unit_money_scale(Unit *unit, unsigned short *money)
{
    DropBand *band = money_drop_bands;
    float rate;
    unsigned short streak;
    if (unit && unit->family == UNIT_CHARACTER && unit->record < CHARACTERS) {
        CharacterState *state = &character_states[unit->record];
        rate = state->decision.struck_rate;
        streak = state->decision.struck_streak;
    }
    float unscaled = *money;
    for (; 0.0F != band->threshold; band++) {
        if (streak >= band->threshold) {
            break;
        }
    }
    *money = (unsigned short)FLOAT_WORD(((rate + band->value) * unscaled));
}

// unit's drops start at its position if it is an object, else at its focus part
// (default part 0)
void unit_drop_point(Unit *unit, float *to)
{
    unsigned char part = 0;
    PartTreeEntry *entry = unit_focus_entry(unit);
    if (entry) {
        part = entry->first_child;
    }
    if (unit->family == UNIT_OBJECT) {
        floats3_copy(to, unit->position);
        return;
    }
    floats3_copy(to, &unit->points[part].x);
}

void unit_drop_money(Unit *unit, unsigned short amount)
{
    Vector point;
    unit_drop_point(unit, &point.x);
    drop_scatter_wrapped(&point, amount, DROP_MONEY, 0);
}

void unit_drop_health(Unit *unit, unsigned short amount)
{
    Vector point;
    unit_drop_point(unit, &point.x);
    drop_scatter_wrapped(&point, amount, DROP_HEALTH, 0);
}

void unit_drop_points(Unit *unit, unsigned short amount)
{
    Vector point;
    unit_drop_point(unit, &point.x);
    drop_scatter_wrapped(&point, amount, DROP_POINTS, 0);
}

void unit_drop_money_steep(Unit *unit, unsigned short amount)
{
    Vector point;
    unit_drop_point(unit, &point.x);
    drop_scatter_wrapped(&point, amount, DROP_MONEY, 1);
}

void unit_drop_health_steep(Unit *unit, unsigned short amount)
{
    Vector point;
    unit_drop_point(unit, &point.x);
    drop_scatter_wrapped(&point, amount, DROP_HEALTH, 1);
}

void unit_drop_points_steep(Unit *unit, unsigned short amount)
{
    Vector point;
    unit_drop_point(unit, &point.x);
    drop_scatter_wrapped(&point, amount, DROP_POINTS, 1);
}

// roll for health using the player's chance bonus and amount multiplier. a zero
// amount uses a fraction of maximum health
unsigned short health_amount_draw(unsigned short amount, float scale,
                                  float chance)
{
    CharacterInfo *player = &character_infos[units[0].record];
    float chance_raise;
    float amount_scale;
    unsigned short result = 0;
    player_health_band(&chance_raise, &amount_scale);
    float capped = chance + chance_raise;
    if (capped > 1.0F) {
        capped = 1.0F;
    }
    if (capped >= random_fraction()) {
        if (amount > 0) {
            result = (unsigned short)FLOAT_WORD((amount * amount_scale));
        } else if (scale > 0.0F) {
            result =
                (unsigned short)FLOAT_WORD((player->health_max_total * scale));
        }
    }
    return result;
}

// roll for points using the player's amount multiplier. a zero amount uses a
// fraction of maximum points
unsigned short points_amount_draw(unsigned short amount, float scale,
                                  float chance)
{
    CharacterInfo *player = &character_infos[units[0].record];
    float amount_scale;
    unsigned short result = 0;
    player_points_band(&amount_scale);
    float capped = chance;
    if (capped > 1.0F) {
        capped = 1.0F;
    }
    if (capped >= random_fraction()) {
        if (amount > 0) {
            result = (unsigned short)FLOAT_WORD((amount * amount_scale));
        } else if (scale > 0.0F) {
            result = (unsigned short)FLOAT_WORD((player->points_max * scale));
        }
    }
    return result;
}

void unit_drop(Unit *unit)
{
    CharacterInfo *player = &character_infos[units[0].record];
    unsigned char index = unit - units;
    if (unit->family != UNIT_CHARACTER) {
        return;
    }
    if (game_mode_running == MODE_MISSION_PLAY &&
        character_infos[unit->record].defeat_uncounted == 1) {
        return;
    }
    unsigned short health = unit_health_drop(index);
    unsigned short points = unit_points_drop(index);
    float health_scale = unit_health_drop_scale(index);
    float points_scale = unit_points_drop_scale(index);
    float health_chance = unit_health_drop_chance(index);
    float points_chance = unit_points_drop_chance(index);
    unsigned short money = character_infos[unit->record].money;
    float money_chance = unit_money_drop_chance(index);
    unsigned short unscaled = money;
    if (scene_state != SCENE_STARTING && scene_state != SCENE_RUNNING &&
        scene_state != SCENE_WAITING) {
        if (money) {
            unit_money_scale(unit, &money);
        }
        if (unscaled < money) {
            money_chance = 1.0F;
            health_chance = 0.0F;
            points_chance = 0.0F;
        } else if (health) {
            float chance_raise;
            float amount_scale;
            player_health_band(&chance_raise, &amount_scale);
            chance_raise += health_chance;
            health = (unsigned short)FLOAT_WORD((health * amount_scale));
            if (chance_raise >= 1.0F) {
                health_chance = 1.0F;
                points_chance = 0.0F;
                money_chance = 0.0F;
            } else {
                // preserve the ratio of the other two chances
                float rest = (1.0F - chance_raise) / (1.0F - health_chance);
                health_chance = chance_raise;
                points_chance *= rest;
                money_chance *= rest;
            }
        }
    }
    float roll = random_fraction();
    unsigned char kind; // DROP_KINDS for none
    float sum = health_chance;
    if (sum > roll || sum >= 1.0F) {
        kind = DROP_HEALTH;
    } else {
        sum += points_chance;
        if (sum > roll || sum >= 1.0F) {
            kind = DROP_POINTS;
        } else {
            sum += money_chance;
            if (sum > roll || sum >= 1.0F) {
                kind = DROP_MONEY;
            } else {
                kind = DROP_KINDS;
            }
        }
    }
    switch (kind) {
    case DROP_HEALTH:
        if (!health) {
            if (health_scale > 0.0F) {
                health = (unsigned short)FLOAT_WORD(
                    (player->health_max_total * health_scale));
            }
            if (!health) {
                return;
            }
        }
        unit_drop_health(unit, health);
        break;
    case DROP_POINTS: {
        float amount_scale;
        player_points_band(&amount_scale);
        unsigned short amount;
        if (points) {
            amount = (unsigned short)FLOAT_WORD((points * amount_scale));
        } else if (points_scale > 0.0F) {
            amount =
                (unsigned short)FLOAT_WORD((player->points_max * points_scale));
        } else {
            return;
        }
        if (amount) {
            unit_drop_points(unit, amount);
        }
        break;
    }
    case DROP_MONEY:
        if (money) {
            unit_drop_money(unit, money);
        }
        break;
    }
}

void unit_rewards_give(Unit *unit)
{
    unsigned char index = unit - units;
    if (unit->family != UNIT_CHARACTER) {
        return;
    }
    unsigned short health = unit_health_drop(index);
    unsigned short points = unit_points_drop(index);
    float health_scale = unit_health_drop_scale(index);
    float points_scale = unit_points_drop_scale(index);
    float health_chance = unit_health_drop_chance(index);
    float points_chance = unit_points_drop_chance(index);
    unsigned short amount =
        health_amount_draw(health, health_scale, health_chance);
    if (amount > 0) {
        player_pickup_add(amount, DROP_HEALTH);
    }
    amount = points_amount_draw(points, points_scale, points_chance);
    if (amount > 0) {
        player_pickup_add(amount, DROP_POINTS);
    }
    amount = character_infos[unit->record].money;
    if (amount > 0) {
        unit_money_scale(unit, &amount);
        if (amount > 0) {
            player_pickup_add(amount, DROP_MONEY);
        }
    }
}

void player_pickup_add(unsigned short amount, unsigned char kind)
{
    float rate;
    switch (kind) {
    case DROP_HEALTH:
        rate = player_items_rate(ITEM_USE_HEALTH_PICKUP);
        if (unit_health_add(&units[0], 0,
                            (unsigned short)FLOAT_WORD((amount * rate)))) {
            unit_down_unless_revived(&units[0]);
        }
        break;
    case DROP_POINTS:
        rate = player_items_rate(ITEM_USE_POINTS_PICKUP);
        unit_points_add(&units[0], (unsigned short)FLOAT_WORD((amount * rate)));
        break;
    default:
        rate = player_items_rate(ITEM_USE_MONEY_PICKUP);
        money_add((unsigned short)FLOAT_WORD((amount * rate)));
        break;
    }
}

// charge levels per drop, independent of the amount
#define CHARGE_STEP 2.0F
#define CHARGE_STEP_MONEY 1.0F
// set charge_steps one past the natural thresholds of 100 for a partial charge
// and 220 for a full charge (character/passes.cpp)
#define CHARGE_STEPS_RAISED 101
#define CHARGE_STEPS_FILLED 221

int player_charge_raise(unsigned short amount, unsigned char kind)
{
    CharacterInfo *player = &character_infos[units[0].record];
    int result = 0;
    if (kind == DROP_MONEY) {
        money_add((int)(amount * charge_money_scale));
    }
    unsigned short target = item_level_word(player->slot_items[0]);
    if (target <= saved_game.charge) {
        return 0;
    }
    // @hack redundant: unused volatile pointer
    DropLevels *volatile row = &drop_levels[kind];
    float step;
    // @hack redundant: tournament mode never changes the charge gain
    switch (kind) {
    case DROP_HEALTH:
        if (saved_game.tournament <= 1) {
            step = CHARGE_STEP;
        } else if (saved_game.tournament == 2) {
            step = CHARGE_STEP;
        } else {
            step = CHARGE_STEP;
        }
        break;
    case DROP_POINTS:
        if (saved_game.tournament <= 1) {
            step = CHARGE_STEP;
        } else if (saved_game.tournament == 2) {
            step = CHARGE_STEP;
        } else {
            step = CHARGE_STEP;
        }
        break;
    default:
        if (saved_game.tournament <= 1) {
            step = CHARGE_STEP_MONEY;
        } else if (saved_game.tournament == 2) {
            step = CHARGE_STEP_MONEY;
        } else {
            step = CHARGE_STEP_MONEY;
        }
        break;
    }
    unsigned short add = (unsigned short)FLOAT_WORD(step);
    if (target <= saved_game.charge + add) {
        result = 1;
        saved_game.charge = target;
        saved_game.charge_steps = CHARGE_STEPS_FILLED;
    } else {
        saved_game.charge += add;
        saved_game.charge_steps = CHARGE_STEPS_RAISED;
    }
    return result;
}
