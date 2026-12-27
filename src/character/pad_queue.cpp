#include "character/input.h"
#include "character/state.h"
#include "game/pads.h"
#include "input/pad.h"

#include "unit/unit.h"

void unit_pad_queue_restart(Unit *unit)
{
    CharacterState *state = &character_states[unit->record];
    if (state->pad < PAD_PORTS) {
        play_pads[state->pad].queue_restart = 1;
    }
}
