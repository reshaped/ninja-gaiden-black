#include "character/file.h"
#include "character/info.h"
#include "character/input.h"
#include "character/state.h"
#include "game/pads.h"
#include "save/saved_game.h"
#include "unit/unit.h"

unsigned char unit_mash_band(Unit *unit)
{
    unsigned char band = STICK_REST;
    CharacterInfo *info = &character_infos[unit->record];
    void **tables = (void **)unit_section(&units[0], UNIT_TABLES);
    if (!tables) {
        return STICK_REST;
    }
    if (!tables[MASH_RATES_TABLE]) {
        return STICK_REST;
    }
    MashRate *rate =
        (MashRate *)tables[MASH_RATES_TABLE] + saved_game.difficulty;
    if (info->health_total != 0) {
        CharacterState *state = &character_states[unit->record];
        if (state->pad < PAD_PORTS) {
            unsigned short mash = play_pads[state->pad].mash;
            if (rate->band_pushed <= mash) {
                band = STICK_PUSHED;
            } else if (rate->band_tilted <= mash) {
                band = STICK_TILTED;
            }
        }
    }
    return band;
}
