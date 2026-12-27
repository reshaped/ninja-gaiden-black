#include "character/player.h"
#include "character/state.h"
#include "map/play.h"
#include "map/request.h"
#include "unit/unit.h"

// @hack type: unsigned short instead of bool
unsigned short puzzle_or_player_enabled(void)
{
    if (puzzle_request != PUZZLE_NONE) {
        return 1;
    }
    if (units[0].family != UNIT_CHARACTER) {
        return 0;
    }
    if (units[0].record >= CHARACTERS) {
        return 0;
    }
    if (!character_states[units[0].record].enabled) {
        return 0;
    }
    return player_control != 0;
}
