#include "character/info.h"
#include "unit/unit.h"

CharacterDrops character_drops[CHARACTERS];

// @bug memory: the accessors check record against UNITS but the two tables have
// only CHARACTERS entries
// @hack spelling: repeat the unit checks in each accessor instead of sharing
// one helper
unsigned short unit_points_drop(unsigned char index)
{
    if (index >= UNITS) {
        return 0;
    }
    if (units[index].family != UNIT_CHARACTER) {
        return 0;
    }
    unsigned char record = units[index].record;
    if (record >= UNITS) {
        return 0;
    }
    if (!character_infos[record].in_use) {
        return 0;
    }
    return character_drops[record].points;
}

unsigned short unit_health_drop(unsigned char index)
{
    if (index >= UNITS) {
        return 0;
    }
    if (units[index].family != UNIT_CHARACTER) {
        return 0;
    }
    unsigned char record = units[index].record;
    if (record >= UNITS) {
        return 0;
    }
    if (!character_infos[record].in_use) {
        return 0;
    }
    return character_drops[record].health;
}

float unit_points_drop_scale(unsigned char index)
{
    if (index >= UNITS) {
        return 0.0F;
    }
    if (units[index].family != UNIT_CHARACTER) {
        return 0.0F;
    }
    unsigned char record = units[index].record;
    if (record >= UNITS) {
        return 0.0F;
    }
    if (!character_infos[record].in_use) {
        return 0.0F;
    }
    return character_drops[record].points_scale;
}

float unit_health_drop_scale(unsigned char index)
{
    if (index >= UNITS) {
        return 0.0F;
    }
    if (units[index].family != UNIT_CHARACTER) {
        return 0.0F;
    }
    unsigned char record = units[index].record;
    if (record >= UNITS) {
        return 0.0F;
    }
    if (!character_infos[record].in_use) {
        return 0.0F;
    }
    return character_drops[record].health_scale;
}

float unit_health_drop_chance(unsigned char index)
{
    if (index >= UNITS) {
        return 0.0F;
    }
    if (units[index].family != UNIT_CHARACTER) {
        return 0.0F;
    }
    unsigned char record = units[index].record;
    if (record >= UNITS) {
        return 0.0F;
    }
    if (!character_infos[record].in_use) {
        return 0.0F;
    }
    return character_drops[record].health_chance;
}

float unit_points_drop_chance(unsigned char index)
{
    if (index >= UNITS) {
        return 0.0F;
    }
    if (units[index].family != UNIT_CHARACTER) {
        return 0.0F;
    }
    unsigned char record = units[index].record;
    if (record >= UNITS) {
        return 0.0F;
    }
    if (!character_infos[record].in_use) {
        return 0.0F;
    }
    return character_drops[record].points_chance;
}

float unit_money_drop_chance(unsigned char index)
{
    if (index >= UNITS) {
        return 0.0F;
    }
    if (units[index].family != UNIT_CHARACTER) {
        return 0.0F;
    }
    unsigned char record = units[index].record;
    if (record >= UNITS) {
        return 0.0F;
    }
    if (!character_infos[record].in_use) {
        return 0.0F;
    }
    return character_drops[record].money_chance;
}

unsigned char unit_drop_removed_at_once(unsigned char index)
{
    if (index >= UNITS) {
        return 0;
    }
    if (units[index].family != UNIT_CHARACTER) {
        return 0;
    }
    unsigned char record = units[index].record;
    if (record >= UNITS) {
        return 0;
    }
    if (!character_infos[record].in_use) {
        return 0;
    }
    return character_drops[record].removed_at_once;
}

unsigned char unit_drop_fade_mode(unsigned char index)
{
    if (index >= UNITS) {
        return 0;
    }
    if (units[index].family != UNIT_CHARACTER) {
        return 0;
    }
    unsigned char record = units[index].record;
    if (record >= UNITS) {
        return 0;
    }
    if (!character_infos[record].in_use) {
        return 0;
    }
    return character_drops[record].fade_mode;
}

bool unit_health_drop_chance_set(unsigned char index, float chance)
{
    if (index >= UNITS) {
        return false;
    }
    if (units[index].family != UNIT_CHARACTER) {
        return false;
    }
    unsigned char record = units[index].record;
    if (record >= UNITS) {
        return false;
    }
    if (!character_infos[record].in_use) {
        return false;
    }
    character_drops[record].health_chance = chance;
    return true;
}

bool unit_points_drop_chance_set(unsigned char index, float chance)
{
    if (index >= UNITS) {
        return false;
    }
    if (units[index].family != UNIT_CHARACTER) {
        return false;
    }
    unsigned char record = units[index].record;
    if (record >= UNITS) {
        return false;
    }
    if (!character_infos[record].in_use) {
        return false;
    }
    character_drops[record].points_chance = chance;
    return true;
}

bool unit_money_drop_chance_set(unsigned char index, float chance)
{
    if (index >= UNITS) {
        return false;
    }
    if (units[index].family != UNIT_CHARACTER) {
        return false;
    }
    unsigned char record = units[index].record;
    if (record >= UNITS) {
        return false;
    }
    if (!character_infos[record].in_use) {
        return false;
    }
    character_drops[record].money_chance = chance;
    return true;
}
