#include "character/info.h"
#include "character/player.h"
#include "map/play.h"
#include "unit/unit.h"

bool player_down(void)
{
    if (units[0].family != UNIT_CHARACTER) {
        return false;
    } else {
        if (units[0].record >= CHARACTERS) {
            return false;
        }
        CharacterInfo *info = &character_infos[units[0].record];
        if (!info->in_use) {
            return false;
        }
        if (info->health_total <= 0) {
            return true;
        }
        bool reviving = player_revive_steps != 0;
        return reviving;
    }
}
