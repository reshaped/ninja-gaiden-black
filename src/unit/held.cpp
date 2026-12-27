#include <string.h>
#include "character/hold.h"
#include "character/links.h"
#include "character/move.h"
#include "character/state.h"
#include "unit/kinds.h"
#include "unit/place.h"
#include "unit/unit.h"

// in these moves CHAR_RYU and CHAR_E_RYU attach their victim to the hammer
#define RYU_HAMMER_MOVE_SLOT 0x4f
#define E_RYU_HAMMER_MOVE_SLOT 0x19

void unit_place_held(unsigned short index, int mode);

// at most one partner in a valid hold can depend on the other's position. this
// prevents a cycle in unit_place_held
static inline bool hold_places_on_other(const Hold *hold)
{
    return hold->state != HOLD_NONE &&
           !HOLD_KIND_MAKES_NO_CARRIER(hold->kind) &&
           hold->kind != HOLD_FOLLOW_FACING;
}

// indexed by unit, reset on each call to units_place_held
unsigned char units_placed[UNITS];

void units_place_held(int mode)
{
    memset(units_placed, 0, sizeof(units_placed));
    for (int i = 0; i < UNITS; i++) {
        // @hack redundant: character_at(i) would skip the range check already
        // enforced by the loop
        if (character_in_range_signed(i)) {
            unit_place_held(i, mode);
        }
    }
}

void unit_place_held(unsigned short index, int mode)
{
    if (units_placed[index]) {
        return;
    }
    Unit *unit = character_in_range(index);
    if (!unit) {
        return;
    }
    CharacterState *state = &character_states[unit->record];
    Hang *hang = &state->hang;
    Hold *hold = &state->hold;
    if (hang->hung) {
        unit_place_held(hang->index, mode);
    }
    if (hold_places_on_other(hold)) {
        unit_place_held(hold->partner, mode);
    }
    if (hang->hung) {
        unit_place_on(mode, hang->unit, unit, hang->part, &hang->matrix);
        units_placed[index] = 1;
    }
    if (hold_places_on_other(hold)) {
        if (hold->unit->family == UNIT_CHARACTER &&
            (hold->unit->kind == CHAR_RYU &&
                 unit_move_for_slot(hold->unit, RYU_HAMMER_MOVE_SLOT) ==
                     hold->unit->move ||
             hold->unit->kind == CHAR_E_RYU &&
                 unit_move_for_slot(hold->unit, E_RYU_HAMMER_MOVE_SLOT) ==
                     hold->unit->move)) {
            for (int i = 0; i < UNITS; i++) {
                Unit *hammer = &units[i];
                // @hack redundant: the held character can't also be a hammer
                if (index != i && hammer->family == UNIT_ITEM &&
                    (hammer->kind == ITEM_HAMMER ||
                     hammer->kind == ITEM_E_HAMMER ||
                     hammer->kind == ITEM_E_HAMMER2)) {
                    unit_place_on(mode, hammer, unit, hold->part,
                                  &hold->matrix);
                    break;
                }
            }
        } else {
            unit_place_on(mode, hold->unit, unit, hold->part, &hold->matrix);
        }
        units_placed[index] = 1;
    }
}
