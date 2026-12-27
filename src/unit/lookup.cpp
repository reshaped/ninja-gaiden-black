#include "character/links.h"
#include "character/state.h"
#include "unit/lookup.h"
#include "unit/unit.h"

int unit_hang_root_index(int index)
{
    Unit *unit = character_in_range_signed(index);
    if (!unit) {
        return index;
    }
    CharacterState *state = &character_states[unit->record];
    while (state->hang.hung && unit->move_subclass == MOVE_SUBCLASS_HUNG) {
        unit = state->hang.unit;
        index = state->hang.index;
        // @bug logic: item and object carriers use their own record to index
        // character_states. in MOVE_SUBCLASS_HUNG this can follow an unrelated
        // character's attachment
        state = &character_states[unit->record];
    }
    return index;
}

Unit *unit_hang_root(int index)
{
    Unit *unit = character_in_range_signed(index);
    if (!unit) {
        return 0;
    }
    CharacterState *state = &character_states[unit->record];
    while (state->hang.hung && unit->move_subclass == MOVE_SUBCLASS_HUNG) {
        unit = state->hang.unit;
        // @bug logic: items and objects index character_states here too, as in
        // unit_hang_root_index
        state = &character_states[unit->record];
    }
    return unit;
}

int unit_index(Unit *unit)
{
    int index = UNITS;
    if (unit >= &units[0] && unit < &units[UNITS]) {
        // @hack type: divide unsigned byte offsets instead of using unit -
        // units
        index = (unsigned int)((char *)unit - (char *)units) / sizeof(Unit);
    }
    return index;
}

unsigned short unit_index_of_kind(int kind)
{
    unsigned short result = UNITS;
    if (kind < 0 || kind >= KIND_ANY) {
        return UNITS;
    }
    for (int i = 0; i < UNITS; i++) {
        // @hack redundant: character_at(i) would skip the range check already
        // enforced by the loop
        Unit *unit = character_in_range_signed(i);
        if (unit && kind == unit->kind) {
            result = i;
            break;
        }
    }
    return result;
}

unsigned short unit_index_of_kind_number(int kind, int number)
{
    unsigned short result = UNITS;
    if (kind < 0 || kind >= KIND_ANY) {
        return UNITS;
    }
    for (int i = 0; i < UNITS; i++) {
        // @hack redundant: the loop already bounds i
        Unit *unit = character_in_range_signed(i);
        if (unit && kind == unit->kind &&
            (number < 0 || number == unit->number)) {
            result = i;
            break;
        }
    }
    return result;
}

Unit *unit_of_kind_number(int kind, int number)
{
    Unit *result = 0;
    if (kind < 0 || kind >= KIND_ANY) {
        return 0;
    }
    for (int i = 0; i < UNITS; i++) {
        // @hack redundant: the loop already bounds i
        Unit *unit = character_in_range_signed(i);
        if (unit && kind == unit->kind &&
            (number < 0 || number == unit->number)) {
            result = unit;
            break;
        }
    }
    return result;
}
