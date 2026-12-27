#include "character/actions.h"
#include "character/file.h"
#include "character/move.h"
#include "character/state.h"
#include "unit/unit.h"

int unit_move_listed(Unit *unit, unsigned short move, int list)
{
    int found = 0;
    if (move == MOVE_NONE) {
        return 0;
    }
    unsigned short **lists =
        (unsigned short **)unit_section(unit, UNIT_MOVE_LISTS);
    if (!lists) {
        return 0;
    }
    unsigned short *entry = lists[list];
    if (!entry) {
        return 0;
    }
    for (; *entry != MOVE_NONE; entry++) {
        if (move == *entry) {
            found = 1;
            break;
        }
    }
    return found;
}

int unit_action_listed(Unit *unit, int list, unsigned char action)
{
    int found = 0;
    ListedAction **lists =
        (ListedAction **)unit_section(unit, UNIT_ACTION_LISTS);
    if (!lists) {
        return 0;
    }
    ListedAction *entry = lists[list];
    if (!entry) {
        return 0;
    }
    CharacterState *state = &character_states[unit->record];
    if (action != ACTION_NONE) {
        for (; entry->action != ACTION_NONE; entry++) {
            if (action == entry->action && entry->steps <= state->class_steps) {
                found = 1;
                break;
            }
        }
    }
    return found;
}
